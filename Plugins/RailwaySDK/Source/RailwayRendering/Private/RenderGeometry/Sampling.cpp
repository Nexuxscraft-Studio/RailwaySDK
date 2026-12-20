#include "RenderGeometry/Sampling.h"
#include "RenderGeometry/Extrusion.h"
#include "SamplingInternal.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Railway::Rendering
{
using namespace Track;

bool FRenderReport::HasErrors() const
{
	return std::any_of(Issues.begin(), Issues.end(),
					   [](const auto &Issue) { return Issue.Severity == ERenderIssueSeverity::Error; });
}

static bool Positive(double X)
{
	return X > 0 && std::isfinite(X);
}

static ERenderStatus Failure(FRenderReport &Report, const char *Field, double S, ETrackStatus Status = ETrackStatus::Ok)
{
	const bool Query = Status != ETrackStatus::Ok;
	Report.Issues.push_back({ERenderIssueSeverity::Error,
							 Query ? ERenderIssueCode::TrackStatus : ERenderIssueCode::InvalidSettings, S,
							 static_cast<double>(Status), 0, Field});
	return Query ? ERenderStatus::TrackQueryFailed : ERenderStatus::InvalidInput;
}

ERenderStatus DeriveGaugeParams(const FTrackAlignment &A, FGaugeParams &Out, FStation At)
{
	Out = {};
	auto Frame = A.EvaluateTrackFrame(At);
	auto L = A.EvaluateRail(At, ERailSide::Left, ERailReference::GaugePoint);
	auto R = A.EvaluateRail(At, ERailSide::Right, ERailReference::GaugePoint);
	auto Left = A.EvaluateLeftRail(At);
	auto Right = A.EvaluateRightRail(At);
	if (!Frame.IsOk() || !L.IsOk() || !R.IsOk() || !Left.IsOk() || !Right.IsOk())
		return ERenderStatus::TrackQueryFailed;
	const auto Centre = (L.Value + R.Value) * .5;
	Out = {Length(R.Value - L.Value), Dot(Frame.Value.Origin - Centre, Frame.Value.Basis.U),
		   Length(Right.Value - Left.Value)};
	return ERenderStatus::Ok;
}

ERenderStatus PartitionAlignment(const FTrackAlignment &A, const FChunkSettings &Settings,
								 std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	Out.clear();
	const double Grid = Settings.OriginGrid;
	if (!Positive(Grid) || !Positive(Settings.TargetLength) || !(Settings.SnapDistance >= 0) ||
		!std::isfinite(Settings.SnapDistance) || !Positive(A.GetHorizontalLength()) || !Settings.MaxVerticesPerChunk)
		return Failure(Report, "Chunks", 0);
	FChunkRange Chunk;
	Chunk.Index = 0;
	Chunk.S0 = FStation(0);
	Chunk.S1 = FStation(A.GetHorizontalLength());
	Chunk.bFirst = Chunk.bLast = true;
	const auto Start = A.EvaluateTrackFrame(Chunk.S0);
	const auto End = A.StationToDistance(Chunk.S1);
	if (!Start.IsOk())
		return Failure(Report, "Start", 0, Start.Status);
	if (!End.IsOk())
		return Failure(Report, "End", Chunk.S1.Value, End.Status);
	Chunk.D0 = Start.Value.Distance;
	Chunk.D1 = End.Value;
	auto Snap = [Grid](double V) { return std::round(V / Grid) * Grid; };
	const auto C = Start.Value.Origin;
	Chunk.Origin = {Snap(C.X), Snap(C.Y), Snap(C.Z)};
	if (!std::isfinite(Length(Chunk.Origin)))
		return Failure(Report, "OriginGrid", 0);
	Out.push_back(Chunk);
	return ERenderStatus::Ok;
}

static FTrackVec3 PointAt(const FTrackFrame &Frame, FCrossSectionPoint Q)
{
	if (Q.Anchor == EAnchor::Level)
	{
		const auto B = MakeTrackBasis(Frame.Heading, Frame.Pitch, 0);
		return Frame.ReferencePoint + B.R * Q.W + B.U * Q.Z;
	}
	return Frame.Origin + Frame.Basis.R * Q.W + Frame.Basis.U * Q.Z;
}

static double Rotation(FTrackVec3 A, FTrackVec3 B)
{
	return std::atan2(Length(Cross(A, B)), Dot(A, B));
}

ERenderStatus SampleRenderStations(const FTrackAlignment &A, FStation S0, FStation S1,
								   std::span<const FCrossSectionPoint> Points, const FLodTolerance &Tol,
								   std::vector<FStation> &Out, FSamplingStats &Stats, FRenderReport &Report)
{
	return SampleWithBudget(A, S0, S1, Points, Tol, Out, Stats, Report, 20000);
}

ERenderStatus SampleWithBudget(const FTrackAlignment &A, FStation S0, FStation S1,
							   std::span<const FCrossSectionPoint> Points, const FLodTolerance &Tol,
							   std::vector<FStation> &Out, FSamplingStats &Stats, FRenderReport &Report,
							   std::size_t Limit)
{
	Out.clear();
	Stats = {};
	if (!(S0.Value >= 0 && S1.Value > S0.Value && S1.Value <= A.GetHorizontalLength()) || !Positive(Tol.ChordError) ||
		!Positive(Tol.FrameAngle) || !Positive(Tol.MaxSpacing) || !Positive(Tol.MinSpacing) ||
		Tol.MinSpacing > Tol.MaxSpacing || Tol.MaxDepth < 0 || Tol.MaxDepth > 64)
		return Failure(Report, "Sampling", S0.Value);

	double Radius = 0;
	for (const auto &Q : Points)
	{
		if (!std::isfinite(std::abs(Q.W) + std::abs(Q.Z)) || (Q.Anchor != EAnchor::Level && Q.Anchor != EAnchor::Track))
			return Failure(Report, "CrossSection", S0.Value);
		Radius = std::max(Radius, std::abs(Q.W) + std::abs(Q.Z));
	}

	auto Status = A.SampleStations(S0, S1, 1e300, 1e300, Out);
	if (Status != ETrackStatus::Ok)
		return Failure(Report, "SampleStations", S0.Value, Status);
	// Keep the original boundaries at the front until all intervals have been processed.
	const std::size_t Mandatory = Out.size();

	if (Mandatory > Limit)
	{
		Out.clear();
		Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::ToleranceNotMet, S0.Value,
								 static_cast<double>(Mandatory), static_cast<double>(Limit), "MandatoryStations"});
		return ERenderStatus::BudgetExceeded;
	}
	std::size_t Extra = Limit - Mandatory;
	FTrackCursor Cursor;
	auto Evaluate = [&](double S, ETrackSide Side, FTrackFrame &F) {
		++Stats.FrameEvaluations;
		const auto Result = A.EvaluateTrackFrame(FStation(S), Side, EOutOfRangePolicy::Reject, &Cursor);
		F = Result.Value;
		Status = Result.Status;
		if (!Result.IsOk())
			Failure(Report, "Frame", S, Status);
		return Result.IsOk();
	};
	auto Warn = [&](double S) {
		if (++Stats.ToleranceNotMet == 1)
			Report.Issues.push_back(
				{ERenderIssueSeverity::Warning, ERenderIssueCode::ToleranceNotMet, S, 0, Tol.ChordError, "Sampling"});
	};
	auto Refine = [&](auto &&Self, const FTrackFrame &L, const FTrackFrame &R, int Depth) -> bool {
		const double Start = L.Station.Value, End = R.Station.Value;
		const double Mid = std::midpoint(Start, End);
		bool Split = std::max(Rotation(L.Basis.T, R.Basis.T), Rotation(L.Basis.R, R.Basis.R)) > Tol.FrameAngle;
		FTrackFrame Middle;
		for (double T : {.25, .5, .75})
		{
			FTrackFrame F;
			if (!Evaluate(T == .5 ? Mid : Start + (End - Start) * T, ETrackSide::After, F))
				return false;
			if (T == .5)
				Middle = F;
			auto Deviates = [&](FCrossSectionPoint Q) {
				return Length(PointAt(F, Q) - (PointAt(L, Q) * (1 - T) + PointAt(R, Q) * T)) > Tol.ChordError;
			};
			if (Points.empty())
				Split |= Deviates({0, 0, EAnchor::Track});
			for (auto Q : Points)
				Split |= Deviates(Q);
		}
		if (Split)
		{
			if (Extra && Mid > Start && Mid < End && (End - Start) * .5 >= Tol.MinSpacing && Depth < Tol.MaxDepth)
			{
				--Extra;
				return Self(Self, L, Middle, Depth + 1) && Self(Self, Middle, R, Depth + 1);
			}
			Warn(Start);
		}
		Out.push_back(R.Station);
		return true;
	};
	Out.push_back(S0);
	for (std::size_t I = 1; I < Mandatory; ++I)
	{
		double Start = Out[I - 1].Value, End = Out[I].Value;
		FTrackFrame L, R;
		if (!Evaluate(Start, ETrackSide::After, L) || !Evaluate(End, ETrackSide::Before, R))
			break;
		double K = std::hypot(std::max(std::abs(L.Curvature.Horizontal), std::abs(R.Curvature.Horizontal)),
							  std::max(std::abs(L.Curvature.Vertical), std::abs(R.Curvature.Vertical)));
		double Step = Tol.MaxSpacing;
		if (K > 0)
			Step = std::min(Step, std::sqrt(8 * Tol.ChordError / (K * (1 + K * Radius))));
		double Count = std::ceil((End - Start) / Step);
		if (Count > static_cast<double>(Extra + 1))
		{
			Warn(Start);
			Count = static_cast<double>(Extra + 1);
		}
		const int N = std::max(1, static_cast<int>(Count));
		Extra -= N - 1;
		for (int J = 1; J <= N; ++J)
		{
			FTrackFrame Next = R;
			if (J < N && !Evaluate(Start + (End - Start) * (double(J) / N), ETrackSide::After, Next))
				break;
			if (!(Next.Station > L.Station))
			{
				Warn(Start);
				continue;
			}
			if (!Refine(Refine, L, Next, 0))
				break;
			L = Next;
		}
		if (Status != ETrackStatus::Ok)
			break;
	}
	if (Status != ETrackStatus::Ok)
	{
		Out.clear();
		return ERenderStatus::TrackQueryFailed;
	}
	Out.erase(Out.begin(), Out.begin() + Mandatory);
	return ERenderStatus::Ok;
}
} // namespace Railway::Rendering

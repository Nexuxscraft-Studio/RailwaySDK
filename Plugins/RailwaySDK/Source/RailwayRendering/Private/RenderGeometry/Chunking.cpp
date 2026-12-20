#include "RenderGeometry/Chunking.h"
#include "RenderGeometry/Extrusion.h"
#include "RenderGeometry/RenderHash.h"
#include "SamplingInternal.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Railway::Rendering
{
void FindChunks(std::span<const FChunkRange> Ranges, FStation S0, FStation S1, std::vector<std::int32_t> &Out)
{
	Out.clear();
	if (!(S0.Value <= S1.Value))
		return;
	for (const auto &C : Ranges)
		if (C.S0.Value <= S1.Value && C.S1.Value >= S0.Value)
			Out.push_back(C.Index);
}

static ERenderStatus PartitionRanges(const Track::FTrackAlignment &A, const FChunkSettings &Settings,
									 const FCompiledTrackVisual *Visual, std::vector<FChunkRange> &Out,
									 FRenderReport &Report)
{
	Out.clear();
	const double L = A.GetHorizontalLength(), Grid = Settings.OriginGrid;
	const double Target = Settings.TargetLength, Snap = Settings.SnapDistance;
	auto Fail = [&](ERenderStatus Status, ERenderIssueCode Code, double S, double Value, double Limit)
	{
		Report.Issues.push_back({ERenderIssueSeverity::Error, Code, S, Value, Limit, "Chunks"});
		return Status;
	};
	if (!(Grid >= .01 && Grid <= 100 && Target >= 25 && Target <= 1000 && Snap >= 0 && Snap <= 1 &&
		  L > 0 && L / Target < std::numeric_limits<std::int32_t>::max() && Settings.MaxVerticesPerChunk))
		return Fail(ERenderStatus::InvalidInput, ERenderIssueCode::InvalidSettings, 0, Target, 1000);

	std::vector<FStation> Breaks;
	if (A.SampleStations(FStation(0), FStation(L), 1e300, 1e300, Breaks) != Track::ETrackStatus::Ok)
		return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, 0, L, 0);
	auto Boundary = [&](double S)
	{
		auto It = std::lower_bound(Breaks.begin(), Breaks.end(), S,
			[](FStation B, double X) { return B.Value < X; });
		if (It != Breaks.begin() && (It == Breaks.end() || S - (It - 1)->Value <= It->Value - S))
			--It;
		return It != Breaks.end() && std::abs(It->Value - S) <= Snap ? It->Value : S;
	};

	// The settings-only API estimates the reference LOD0 rail (28 entries).
	// Production callers pass the actual compiled section and tolerances.
	std::size_t Ring = 28, Cap = 16;
	std::vector<FCrossSectionPoint> Points;
	if (Visual && Visual->Rail && !Visual->Rail->Lods.empty())
	{
		const auto &Section = Visual->Rail->Lods.front();
		Ring = Section.Ring.size();
		Cap = Section.Strips.size();
		for (double Sign : {-1., 1.})
			for (const auto &Strip : Section.Strips)
				for (auto Id : {Strip.Out, Strip.In})
				{
					if (Id >= Ring)
						return Fail(ERenderStatus::ProfileInvalid, ERenderIssueCode::InvalidSettings, 0,
									Id, static_cast<double>(Ring));
					const auto &Entry = Section.Ring[Id];
					Points.push_back({Sign * Entry.W, Entry.Z, Entry.Anchor});
				}
	}
	const auto Tol = Visual && !Visual->Settings.Lods.empty() ? Visual->Settings.Lods.front() : FLodTolerance{};
	std::vector<FChunkRange> Built;
	auto Emit = [&](auto &Self, double Lo, double Hi, int Depth) -> ERenderStatus
	{
		FChunkRange C;
		C.S0 = FStation(Lo);
		C.S1 = FStation(Hi);
		C.bFirst = Lo == 0;
		C.bLast = Hi == L;
		std::vector<FStation> Stations;
		FSamplingStats Stats;
		FRenderReport Prediction;
		const auto Status = SampleWithBudget(A, C.S0, C.S1, Points, Tol, Stations, Stats, Prediction,
											  Visual ? Visual->Settings.MaxStationsPerChunk : 20000, !Points.empty());
		if (Status != ERenderStatus::Ok)
		{
			Report.Issues.insert(Report.Issues.end(), Prediction.Issues.begin(), Prediction.Issues.end());
			return Status;
		}
		const auto Count = 2 * (Stations.size() * Ring + (C.bFirst + C.bLast) * Cap);
		if (Count > Settings.MaxVerticesPerChunk)
		{
			if (Depth >= 4 || Hi - Lo <= 25)
				return Fail(ERenderStatus::BudgetExceeded, ERenderIssueCode::VertexBudgetExceeded, Lo,
							static_cast<double>(Count), Settings.MaxVerticesPerChunk);
			const double Mid = Boundary(std::midpoint(Lo, Hi));
			const auto Left = Self(Self, Lo, Mid, Depth + 1);
			return Left == ERenderStatus::Ok ? Self(Self, Mid, Hi, Depth + 1) : Left;
		}
		const auto Frame = A.EvaluateTrackFrame(C.S0);
		const auto End = A.StationToDistance(C.S1);
		C.GeometryHash = HashAlignmentRange(A, C.S0, C.S1);
		if (!Frame.IsOk() || !End.IsOk() || !C.GeometryHash)
			return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, Lo, Hi, L);
		C.Index = static_cast<std::int32_t>(Built.size());
		C.D0 = Built.empty() ? Frame.Value.Distance : Built.back().D1;
		C.D1 = End.Value;
		auto Round = [Grid](double V) { return std::round(V / Grid) * Grid; };
		const auto P = Frame.Value.Origin;
		C.Origin = {Round(P.X), Round(P.Y), Round(P.Z)};
		Built.push_back(C);
		return ERenderStatus::Ok;
	};
	double Start = 0;
	for (std::int32_t I = 1; Start < L; ++I)
	{
		double End = I * Target >= L ? L : Boundary(I * Target);
		if (L - End < Snap)
			End = L;
		const auto Status = Emit(Emit, Start, End, 0);
		if (Status != ERenderStatus::Ok)
			return Status;
		Start = End;
	}
	Out.swap(Built);
	return ERenderStatus::Ok;
}

ERenderStatus PartitionAlignment(const Track::FTrackAlignment &A, const FChunkSettings &Settings,
								 std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	return PartitionRanges(A, Settings, nullptr, Out, Report);
}

ERenderStatus PartitionVisualAlignment(const Track::FTrackAlignment &A, const FCompiledTrackVisual &Visual,
									   std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	return PartitionRanges(A, Visual.Settings.Chunks, &Visual, Out, Report);
}
}

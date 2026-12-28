#include "RenderGeometry/Chunking.h"
#include "RenderGeometry/Extrusion.h"
#include "RenderGeometry/RenderHash.h"
#include "ChunkingInternal.h"
#include "SamplingInternal.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <map>
#include <set>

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

// Check the nominal sleeper envelope at alignment breaks, including cant extrema.
// Project level vertices into the actual pivot-adjusted sleeper frame.
static void CheckSupport(const FCompiledTrackVisual &V, const Track::FTrackFrame &F, FRenderReport &Report)
{
	const auto &Bed = *V.Trackbed;
	const double Seat = V.Rail ? V.Rail->SeatDepth : V.RailMesh->SeatDepth;
	const double Foot = V.Rail ? V.Rail->FootCentreLateral : V.RailMesh->FootCentreLateral;
	const double Bottom = -Seat - V.Sleepers->Height;
	const auto Level = Track::MakeTrackBasis(F.Heading, F.Pitch, 0);
	auto Project = [&](const FRingEntry &P)
	{
		if (P.Anchor == EAnchor::Track) return std::pair{P.W, P.Z};
		const auto D = (F.ReferencePoint - F.Origin) + Level.R * P.W + Level.U * P.Z;
		return std::pair{Track::Dot(D, F.Basis.R), Track::Dot(D, F.Basis.U)};
	};
	for (double Side : {-1., 1.})
	{
		const double X = Side * Foot;
		bool Covered = false;
		for (const auto &Strip : Bed.Strips)
		{
			if (Strip.Out >= Bed.Ring.size() || Strip.In >= Bed.Ring.size()) return;
			const auto [L, Z0] = Project(Bed.Ring[Strip.Out]);
			const auto [R, Z1] = Project(Bed.Ring[Strip.In]);
			if (X < L || X > R || R <= L) continue;
			Covered = true;
			const double Z = std::lerp(Z0, Z1, (X - L) / (R - L));
			if (Z < Bottom - 1e-12 || Z >= -Seat)
				Report.Issues.push_back({ERenderIssueSeverity::Warning, ERenderIssueCode::TrackbedClearance,
					F.Station.Value, Z, Bottom, Z < Bottom ? "Trackbed below sleeper at rail seat" : "Trackbed covers sleeper at rail seat"});
			break;
		}

		if (!Covered)
			Report.Issues.push_back({ERenderIssueSeverity::Warning, ERenderIssueCode::TrackbedClearance,
				F.Station.Value, X, 0, "Trackbed does not extend to rail seat"});

		// Interpolate the formation between consecutive level control points.
		const auto Corner = F.Origin - F.ReferencePoint + F.Basis.R * (Side * V.Sleepers->Length / 2) + F.Basis.U * Bottom;
		const double W = Track::Dot(Corner, Level.R), H = Track::Dot(Corner, Level.U);
		const FRingEntry *Prev = nullptr;
		for (const auto &P : Bed.Ring)
		{
			if (P.Anchor != EAnchor::Level) continue;
			if (Prev && Prev->W <= W && W <= P.W && Prev->W < P.W)
			{
				const double Formation = std::lerp(Prev->Z, P.Z, (W - Prev->W) / (P.W - Prev->W));
				if (H <= Formation)
					Report.Issues.push_back({ERenderIssueSeverity::Warning, ERenderIssueCode::TrackbedClearance,
						F.Station.Value, H, Formation, "Trackbed formation reaches sleeper bottom"});
				break;
			}
			Prev = &P;
		}
	}
}

static ERenderStatus PartitionRanges(const Track::FTrackAlignment &A, const FChunkSettings &Settings,
									 const FCompiledTrackVisual *Visual, FStation From, FStation To, std::int32_t Construction,
									 std::vector<FChunkRange> &Out, FRenderReport &Report)
{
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
	if (A.SampleStations(From, To, 1e300, 1e300, Breaks) != Track::ETrackStatus::Ok)
		return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, 0, L, 0);
	if (Visual && Visual->Trackbed && Visual->Sleepers && Visual->Sleepers->Length > 0 && (Visual->Rail || Visual->RailMesh))
	{
		const auto Initial = Report.Issues.size();
		for (const auto S : Breaks)
		{
			const auto Frame = A.EvaluateTrackFrame(S);
			if (Frame.IsOk()) CheckSupport(*Visual, Frame.Value, Report);
			if (Report.Issues.size() != Initial) break;
		}
	}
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
	const auto *Bed = Visual && Visual->Trackbed ? &*Visual->Trackbed : nullptr;
	if (Bed)
		for (const auto &Strip : Bed->Strips)
			for (auto Id : {Strip.Out, Strip.In})
			{
				if (Id >= Bed->Ring.size())
					return Fail(ERenderStatus::InvalidInput, ERenderIssueCode::InvalidSettings, 0, Id, 0);
				const auto &P = Bed->Ring[Id];
				Points.push_back({P.W, P.Z, P.Anchor});
			}
	const auto Tol = Visual && !Visual->Settings.Lods.empty() ? Visual->Settings.Lods.front() : FLodTolerance{};
	const auto *Mesh = Visual && Visual->RailMesh ? &*Visual->RailMesh : nullptr;
	FRailMeshRepeatPlan Plan;
	double Radius = 0, EdgeCount = 0;
	if (Mesh)
	{
		if (Mesh->Mesh.Lods.empty() || !(Tol.ChordError > 0 && Tol.MaxSpacing > 0))
			return Fail(ERenderStatus::InvalidInput, ERenderIssueCode::InvalidSettings, 0, 0, 0);
		const auto Status = PlanRailMeshRepeat(*Mesh, 0, A.GetLength3D().Value, Plan, Report);
		if (Status != ERenderStatus::Ok)
			return Status;
		for (double Y : {Mesh->InclinedBoxMin[0], Mesh->InclinedBoxMax[0]})
			for (double Z : {Mesh->InclinedBoxMin[1], Mesh->InclinedBoxMax[1]})
				Radius = std::max(Radius, std::hypot(Mesh->OriginLateral + Y, Z));

		if (Bed) Radius = std::max(Radius, Bed->MaxRadius);
		// Count unique edges extending along the segment, including quad diagonals.
		const auto &Source = Mesh->Mesh.Lods.front();
		std::set<std::pair<std::uint32_t, std::uint32_t>> Edges;
		for (std::size_t I = 0; I + 2 < Source.Indices.size(); I += 3)
			for (std::size_t J = 0; J < 3; ++J)
			{
				const auto X = Source.Indices[I + J], Y = Source.Indices[I + (J + 1) % 3];
				if (X >= Source.Positions.size() || Y >= Source.Positions.size())
					return Fail(ERenderStatus::RailMeshInvalid, ERenderIssueCode::InvalidSettings, 0, X, Y);
				if (Source.Positions[X][0] != Source.Positions[Y][0])
					Edges.emplace(std::min(X, Y), std::max(X, Y));
			}
		// A plane only cuts edges whose longitudinal intervals contain it.
		// Count the peak overlap, including diagonals, without summing disjoint
		// slices. At a shared slice, ending edges leave as new edges enter.
		std::map<float, std::int64_t> Events;
		for (const auto& [I, J] : Edges)
		{
			const auto [Start, End] = std::minmax(Source.Positions[I][0], Source.Positions[J][0]);
			++Events[Start];
			--Events[End];
		}
		std::int64_t Active = 0;
		for (const auto& Event : Events)
		{
			Active += Event.second;
			EdgeCount = std::max(EdgeCount, static_cast<double>(Active));
		}
	}
	std::vector<FChunkRange> Built;
	const auto FirstIndex = static_cast<std::int32_t>(Out.size());
	const double BedEnd = Bed ? 4. * static_cast<double>(Bed->Strips.size()) : 0;
	auto Emit = [&](auto &Self, double Lo, double Hi, int Depth) -> ERenderStatus
	{
		FChunkRange C;
		C.S0 = FStation(Lo);
		C.S1 = FStation(Hi);
		C.bFirst = Lo == 0;
		C.bLast = Hi == L;
		C.Construction = Construction;
		C.Start.bBorder = Lo == From.Value;
		C.End.bBorder = Hi == To.Value;
		std::vector<FStation> Stations;
		C.AlignmentDistance = A.GetLength3D().Value;
		double Count = 0;
		if (Mesh)
		{
			if (A.SampleStations(C.S0, C.S1, 1e300, 1e300, Stations) != Track::ETrackStatus::Ok)
				return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, Lo, Hi, L);
			double Peak = 0;
			for (auto S : Stations)
				for (auto Side : {Track::ETrackSide::Before, Track::ETrackSide::After})
				{
					if ((S.Value == Lo && Side == Track::ETrackSide::Before) ||
						(S.Value == Hi && Side == Track::ETrackSide::After))
						continue;
					const auto F = A.EvaluateTrackFrame(S, Side);
					const auto R = A.EvaluateFrameRates(S, Side);
					if (!F.IsOk() || !R.IsOk())
						return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, S.Value, Hi, L);
					const double Omega = Track::Length(Track::Cross(R.Value.AngularVelocity, F.Value.Basis.T));
					Peak = std::max(Peak, std::abs(F.Value.Curvature.Horizontal) + Radius * Omega);
				}
			const double Step = Peak > 0 ? std::min(Tol.MaxSpacing, std::sqrt(8 * .9 * Tol.ChordError / Peak))
										 : Tol.MaxSpacing;
			const auto StartD = A.StationToDistance(C.S0), EndD = A.StationToDistance(C.S1);
			if (!StartD.IsOk() || !EndD.IsOk())
				return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, Lo, Hi, L);
			const double Segments = std::ceil((EndD.Value.Value - Plan.Anchor - 1e-9) / Plan.EffectiveLength)
									- std::floor((StartD.Value.Value - Plan.Anchor + 1e-9) / Plan.EffectiveLength);
			const auto Vertices = static_cast<double>(Mesh->Mesh.Lods.front().Positions.size());
			Count = std::ceil(2 * Segments * (Vertices + EdgeCount * Plan.EffectiveLength / Step));
			if (Bed) Count += (std::ceil((Hi - Lo) / Step) + Stations.size()) * Bed->Ring.size();
		}
		else
		{
			FSamplingStats Stats;
			FRenderReport Prediction;
			const auto Status = SampleWithBudget(A, C.S0, C.S1, Points, Tol, Stations, Stats, Prediction,
												 Visual ? Visual->Settings.MaxStationsPerChunk : 20000, !Points.empty());
			if (Status != ERenderStatus::Ok)
			{
				Report.Issues.insert(Report.Issues.end(), Prediction.Issues.begin(), Prediction.Issues.end());
				return Status;
			}
			Count = static_cast<double>(2 * (Stations.size() * Ring + (C.Start.bBorder + C.End.bBorder) * Cap));
		}
		if (Bed && !Mesh) Count += static_cast<double>(Stations.size() * Bed->Ring.size());
		Count += (C.Start.bBorder + C.End.bBorder) * BedEnd;
		if (Count > Settings.MaxVerticesPerChunk)
		{
			if (Depth >= 4 || Hi - Lo <= 25)
			{
				const auto Status = Fail(ERenderStatus::BudgetExceeded, ERenderIssueCode::VertexBudgetExceeded,
					Lo, Count, Settings.MaxVerticesPerChunk);
				// Skip this range only. Report retains the station and rejected prediction.
				return Mesh ? ERenderStatus::Ok : Status;
			}
			const double Mid = Boundary(std::midpoint(Lo, Hi));
			const auto Left = Self(Self, Lo, Mid, Depth + 1);
			return Left == ERenderStatus::Ok ? Self(Self, Mid, Hi, Depth + 1) : Left;
		}
		const auto Frame = A.EvaluateTrackFrame(C.S0);
		const auto End = A.StationToDistance(C.S1);
		C.GeometryHash = HashAlignmentRange(A, C.S0, C.S1);
		if (!Frame.IsOk() || !End.IsOk() || !C.GeometryHash)
			return Fail(ERenderStatus::TrackQueryFailed, ERenderIssueCode::TrackStatus, Lo, Hi, L);
		C.Index = FirstIndex + static_cast<std::int32_t>(Built.size());
		C.D0 = Built.empty() || Built.back().S1.Value != Lo ? Frame.Value.Distance : Built.back().D1;
		C.D1 = End.Value;
		auto Round = [Grid](double V) { return std::round(V / Grid) * Grid; };
		const auto P = Frame.Value.Origin;
		C.Origin = {Round(P.X), Round(P.Y), Round(P.Z)};
		Built.push_back(C);
		return ERenderStatus::Ok;
	};
	double Start = From.Value;
	// Between constructions short remainders join the chunk beside them.
	const double Least = Target / 8;
	for (auto I = static_cast<std::int32_t>(Start / Target) + 1; Start < To.Value; ++I)
	{
		double End = I * Target >= To.Value ? To.Value : Boundary(I * Target);
		if (To.Value - End < (To.Value == L ? Snap : Least))
			End = To.Value;
		if (End - Start < Least && End < To.Value)
			continue;
		const auto Status = Emit(Emit, Start, End, 0);
		if (Status != ERenderStatus::Ok)
			return Status;
		Start = End;
	}
	if (Built.empty()) return ERenderStatus::BudgetExceeded;
	Out.insert(Out.end(), Built.begin(), Built.end());
	return ERenderStatus::Ok;
}

// One construction and free ends.
static ERenderStatus PartitionTrack(const Track::FTrackAlignment &A, const FChunkSettings &Settings, const FCompiledTrackVisual *Visual,
	std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	Out.clear();
	const auto Status = PartitionRanges(A, Settings, Visual, FStation(0), FStation(A.GetHorizontalLength()), 0, Out, Report);
	for (auto &C : Out)
		for (auto *End : {&C.Start, &C.End}) End->bCloseRails = End->bCloseBed = End->bBorder;
	return Status;
}

ERenderStatus PartitionAlignment(const Track::FTrackAlignment &A, const FChunkSettings &Settings,
								 std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	return PartitionTrack(A, Settings, nullptr, Out, Report);
}

ERenderStatus PartitionConstruction(const Track::FTrackAlignment &A, const FCompiledTrackVisual &Visual, FStation S0, FStation S1,
	std::int32_t Construction, std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	return PartitionRanges(A, Visual.Settings.Chunks, &Visual, S0, S1, Construction, Out, Report);
}

ERenderStatus PartitionVisualAlignment(const Track::FTrackAlignment &A, const FCompiledTrackVisual &Visual,
									   std::vector<FChunkRange> &Out, FRenderReport &Report)
{
	return PartitionTrack(A, Visual.Settings.Chunks, &Visual, Out, Report);
}
}

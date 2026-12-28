#include "RenderGeometry/Constructions.h"
#include "RenderGeometry/RenderHash.h"
#include "ChunkingInternal.h"
#include <algorithm>
#include <cmath>

namespace Railway::Rendering
{
namespace
{
constexpr double K_MinBlend = .1; // m; shorter is a step for the eye and would only give extreme slopes

// Stations of all borders, both ends of the track included.
bool FindBorders(const Track::FTrackAlignment &A, std::span<const FVisualSpan> In, std::vector<FConstructionRange> &Out)
{
	Out.clear();
	const double L = A.GetHorizontalLength();
	if (In.empty() || In.front().Station != 0) return false;
	std::vector<FStation> Breaks;
	if (In.size() > 1 && A.SampleStations(FStation(0), FStation(L), 1e300, 1e300, Breaks) != Track::ETrackStatus::Ok) return false;
	for (size_t I = 0; I < In.size(); ++I)
	{
		double S = In[I].Station;
		if (!In[I].Visual || !(S < L)) return false;
		if (I)
		{
			// Rounding must not leave a sliver between a border and a kink of the track.
			const auto Next = std::lower_bound(Breaks.begin(), Breaks.end(), S, [](FStation B, double X) { return B.Value < X; });
			for (auto It : {Next, Next == Breaks.begin() ? Next : std::prev(Next)})
				if (It != Breaks.end() && It->Value > 0 && It->Value < L && std::abs(It->Value - In[I].Station) <= 5e-4) S = It->Value;
			if (!(S > Out.back().S0.Value)) return false;
			const auto D = A.StationToDistance(FStation(S));
			if (!D.IsOk()) return false;
			Out.back().S1 = FStation(S);
			Out.back().D1 = D.Value;
		}
		auto &R = Out.emplace_back();
		R.S0 = FStation(S);
		R.D0 = I ? Out[I - 1].D1 : FTrackDistance(0);
		R.Visual = In[I].Visual;
	}
	Out.back().S1 = FStation(L);
	Out.back().D1 = A.GetLength3D();
	return true;
}

FJoinedTrack Describe(const Track::FTrackAlignment &A, const std::vector<FConstructionRange> &Ranges, std::uint64_t Key)
{
	FJoinedTrack Out;
	Out.Key = Key;
	for (const auto &R : Ranges) Out.Parts.push_back(DescribePart(*R.Visual, R.D0.Value, R.D1.Value));
	auto Pivot = [&](double S)
	{
		const auto F = A.EvaluateTrackFrame(FStation(S));
		return F.IsOk() ? Track::Length(F.Value.Origin - F.Value.ReferencePoint) : 0.;
	};
	Out.PivotStart = Pivot(0);
	Out.PivotEnd = Pivot(A.GetHorizontalLength());
	return Out;
}
} // namespace

FJoinedTrack DescribeTrack(const Track::FTrackAlignment &A, std::span<const FVisualSpan> In, std::uint64_t Key)
{
	std::vector<FConstructionRange> Ranges;
	return FindBorders(A, In, Ranges) ? Describe(A, Ranges, Key) : FJoinedTrack{Key};
}

bool FitsTrackLength(const Track::FTrackAlignment &A, const FCompiledTrackVisual &V, FRenderReport &Report)
{
	FRailMeshRepeatPlan Plan;
	return !V.RailMesh || PlanRailMeshRepeat(*V.RailMesh, 0, A.GetLength3D().Value, Plan, Report) == ERenderStatus::Ok;
}

ERenderStatus PlanConstructions(const Track::FTrackAlignment &A, std::span<const FVisualSpan> In,
	FTrackSurroundings Surroundings, FConstructionPlan &Out, FRenderReport &Report)
{
	Out = {};
	if (!FindBorders(A, In, Out.Ranges))
	{
		Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::InvalidSettings, 0, double(In.size()), 0, "Constructions"});
		return ERenderStatus::InvalidInput;
	}
	auto &Ranges = Out.Ranges;
	const auto N = std::int32_t(Ranges.size());
	for (std::int32_t I = 0; I < N; ++I)
	{
		const auto Status = PartitionConstruction(A, *Ranges[I].Visual, Ranges[I].S0, Ranges[I].S1, I, Out.Chunks, Report);
		if (Status == ERenderStatus::Ok) continue;
		Out.Chunks.clear();
		Out.Rejected = I;
		return Status;
	}
	if (Out.Chunks.empty()) return ERenderStatus::BudgetExceeded;

	if (Surroundings.Tracks.empty()) Surroundings.Tracks.emplace_back();
	auto &Own = Surroundings.Tracks.front();
	Own = Describe(A, Ranges, Own.Key);
	auto Fit = FitJoints(Surroundings);
	std::vector<bool> CloseRails(N + size_t(1)), CloseBed(N + size_t(1)); // at every border
	CloseRails.front() = Fit.bCloseRails[0];
	CloseBed.front() = Fit.bCloseBed[0];
	CloseRails.back() = Fit.bCloseRails[1];
	CloseBed.back() = Fit.bCloseBed[1];
	double Used = 0; // end of the transition before
	for (std::int32_t I = 0; I < N; ++I)
	{
		Ranges[I].Sleepers = std::move(Fit.Sleepers[I]);
		if (!I) continue;
		const auto &P = Own.Parts[I - 1], &Q = Own.Parts[I];
		CloseRails[I] = P.Rails != Q.Rails;
		CloseBed[I] = P.Bed != Q.Bed;
		const double S = Ranges[I].S0.Value, Half = In[I].BlendLength / 2, Limit = I + 1 < N ? Ranges[I + 1].S0.Value : A.GetHorizontalLength();
		// A border can have moved a little to a kink.
		if (CloseBed[I] && 2 * Half >= K_MinBlend && S - Half >= Used - 1e-3 && S + Half <= Limit + 1e-3 && CanBlend(*Ranges[I - 1].Visual, *Ranges[I].Visual))
		{
			const double Length = 2 * std::min({Half, S - Used, Limit - S});
			Out.Blends.push_back({S, Length, &*Ranges[I - 1].Visual->Trackbed, &*Ranges[I].Visual->Trackbed});
			CloseBed[I] = false;
			Used = S + Length / 2;
		}
		else Used = S;
	}

	std::vector<std::uint64_t> Mesh(N), Instances(N);
	for (std::int32_t I = 0; I < N; ++I)
	{
		Mesh[I] = HashVisualMesh(*Ranges[I].Visual);
		Instances[I] = HashVisualInstances(*Ranges[I].Visual);
	}
	for (auto &C : Out.Chunks)
	{
		const auto I = C.Construction;
		// Both sides of a border count from the same place, so that no sleeper is lost or drawn twice.
		if (C.Start.bBorder) C.D0 = Ranges[I].D0;
		if (C.End.bBorder) C.D1 = Ranges[I].D1;
		if (C.Start.bBorder) C.Start = {true, CloseRails[I], CloseBed[I]};
		if (C.End.bBorder) C.End = {true, CloseRails[I + 1], CloseBed[I + 1]};
		Out.MeshHashes.push_back(HashChunkMesh(C, *Ranges[I].Visual, Mesh[I], Out.Blends));
		Out.InstanceHashes.push_back(HashChunkInstances(C, *Ranges[I].Visual, Instances[I], &Ranges[I].Sleepers));
	}
	return ERenderStatus::Ok;
}
} // namespace Railway::Rendering

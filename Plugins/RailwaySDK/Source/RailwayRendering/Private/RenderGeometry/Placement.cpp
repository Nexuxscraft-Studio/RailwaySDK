#include "RenderGeometry/Placement.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Railway::Rendering
{
namespace
{
std::uint64_t SleeperMix(std::uint64_t X)
{
	X += 0x9e3779b97f4a7c15ULL;
	X = (X ^ (X >> 30)) * 0xbf58476d1ce4e5b9ULL;
	X = (X ^ (X >> 27)) * 0x94d049bb133111ebULL;
	return X ^ (X >> 31);
}

ERenderStatus PlacementBudgetError(FRenderReport& Report)
{
	Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::InstanceBudgetExceeded,
		0, 20001, 20000, "Instances.AssetSlot"});
	return ERenderStatus::BudgetExceeded;
}

ERenderStatus PlacementError(FRenderReport& Report, const char* Field, bool Query = false)
{
	Report.Issues.push_back({ERenderIssueSeverity::Error,
		Query ? ERenderIssueCode::TrackStatus : ERenderIssueCode::InvalidSettings, 0, 0, 0, Field});
	return Query ? ERenderStatus::TrackQueryFailed : ERenderStatus::InvalidInput;
}
}

ERenderStatus PlaceSleepers(const Track::FTrackAlignment& A, const FCompiledTrackVisual& V,
	const FChunkRange& Chunk, std::vector<FRenderInstance>& Out, FRenderReport& Report, const FSleeperFit* Fit)
{
	Out.clear();
	if (!V.Sleepers)
		return V.Fasteners.empty() ? ERenderStatus::Ok : PlacementError(Report, "Fasteners.Sleepers");
	const auto& L = *V.Sleepers;
	const double Start = Chunk.D0.Value, End = Chunk.D1.Value;
	if (V.Rail.has_value() == V.RailMesh.has_value() || L.Variants.empty() ||
		!(L.Spacing > 0 && std::isfinite(L.Spacing) && Start >= 0 && End >= Start &&
		  std::isfinite(End) && std::isfinite(L.GridOffset)))
		return PlacementError(Report, "Sleepers.Layout");
	const double Depth = V.Rail ? V.Rail->SeatDepth : V.RailMesh->SeatDepth;
	// Keep adjacent integer indices and grid distances distinguishable in double.
	if (!(Depth > 0 && std::isfinite(Depth) && (End + std::abs(L.GridOffset)) / L.Spacing < 0x1p50))
		return PlacementError(Report, "Sleepers.Grid");
	const FSleeperGrid Grid{L.Spacing, L.GridOffset, L.Width};
	std::unordered_map<std::uint32_t, std::size_t> Counts;
	std::vector<Track::FStation> Stations;
	auto Add = [&](std::int64_t K, double D)
	{
		const auto S = A.DistanceToStation(FTrackDistance(D));
		if (!S.IsOk())
		{
			Out.clear();
			return PlacementError(Report, "Sleepers.Distance", true);
		}
		Stations.push_back(S.Value);
		const auto& Asset = L.Variants[SleeperMix(L.Seed ^ static_cast<std::uint64_t>(K)) % L.Variants.size()];
		if (++Counts[Asset.AssetSlot] > 20000)
		{
			Out.clear();
			return PlacementBudgetError(Report);
		}
		Out.push_back({{}, {}, Asset.AssetSlot, K, 0, D});
		return ERenderStatus::Ok;
	};
	for (auto K = Grid.FirstAtOrAfter(Start);; ++K)
	{
		const double D = Grid.Distance(K);
		if (D > End || (D == End && !Chunk.bLast)) break;
		if (Fit && std::binary_search(Fit->Removed.begin(), Fit->Removed.end(), K)) continue;
		if (const auto Status = Add(K, D); Status != ERenderStatus::Ok) return Status;
	}
	if (Fit)
		for (double D : Fit->Added)
		{
			if (D < Start || D > End || (D == End && !Chunk.End.bBorder)) continue;
			if (const auto Status = Add(Grid.FirstAtOrAfter(D), D); Status != ERenderStatus::Ok) return Status;
		}
	std::vector<Track::FTrackFrame> Frames(Stations.size());
	std::vector<Track::ETrackStatus> Statuses(Stations.size());
	if (A.EvaluateTrackFrames(Stations, {}, Frames, Statuses) != Track::ETrackStatus::Ok)
	{
		Out.clear();
		return PlacementError(Report, "Sleepers.Batch", true);
	}
	for (std::size_t I = 0; I < Frames.size(); ++I)
	{
		if (Statuses[I] != Track::ETrackStatus::Ok)
		{
			Out.clear();
			return PlacementError(Report, "Sleepers.Frame", true);
		}
		Out[I].Position = Frames[I].Origin - Frames[I].Basis.U * Depth;
		Out[I].Basis = Frames[I].Basis;
	}
	return ERenderStatus::Ok;
}

ERenderStatus PlaceFasteners(const FCompiledTrackVisual& V, std::span<const FRenderInstance> Sleepers,
	std::vector<FRenderInstance>& Out, FRenderReport& Report)
{
	Out.clear();
	if (V.Fasteners.empty()) return ERenderStatus::Ok;
	if (!V.Sleepers || V.Rail.has_value() == V.RailMesh.has_value())
		return PlacementError(Report, "Fasteners.Installation");
	// Both compilers already include the gauge anchor and rail inclination here.
	const double Foot = V.Rail ? V.Rail->FootCentreLateral : V.RailMesh->FootCentreLateral;
	std::unordered_map<std::uint32_t, std::size_t> Counts;
	for (const auto& F : V.Fasteners)
	{
		auto& Count = Counts[F.Asset.AssetSlot];
		if (!Sleepers.empty() && F.SeatOffsets.size() > (20000 - Count) / 2 / Sleepers.size())
			return PlacementBudgetError(Report);
		Count += F.SeatOffsets.size() * 2 * Sleepers.size();
		if (F.SeatOffsets.empty() || !(Foot > 0 && std::isfinite(Foot)))
			return PlacementError(Report, "Fasteners.Seat");
		for (const auto& Offset : F.SeatOffsets)
			if (!std::isfinite(Foot + Offset[0]) || !std::isfinite(Offset[1]))
				return PlacementError(Report, "Fasteners.Offset");
	}
	for (const auto& S : Sleepers)
		for (const auto& F : V.Fasteners)
			for (const auto& Offset : F.SeatOffsets)
				for (std::uint8_t Side = 1; Side <= 2; ++Side)
				{
					const double W = (Side == 1 ? -1 : 1) * (Foot + Offset[0]);
					auto B = S.Basis;
					const auto P = S.Position + B.R * W + B.U * Offset[1];
					if (Side == 1 && F.bMirrorLeft)
					{
						B.T = B.T * -1;
						B.R = B.R * -1;
					}
					Out.push_back({P, B, F.Asset.AssetSlot, S.GridIndex, Side, S.Distance});
				}
	return ERenderStatus::Ok;
}
}

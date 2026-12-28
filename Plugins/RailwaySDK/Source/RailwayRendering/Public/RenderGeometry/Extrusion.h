#pragma once
#include "RenderGeometry/RailMesh.h"
#include "RenderGeometry/Chunking.h"
#include "RenderGeometry/RailProfile.h"
#include <memory>
#include <optional>
#include "RenderGeometry/CrossSection.h"
#include "RenderGeometry/MeshBuffers.h"
#include "RenderGeometry/Sampling.h"

namespace Railway::Rendering
{
struct FRenderSettings
{
	std::vector<FLodTolerance> Lods{FLodTolerance{}}; // index = LOD; defaults MATHEMATICS §4.4
	FChunkSettings Chunks;							  // §3.3
	std::uint32_t MaxStationsPerChunk = 20000; // budget; exceeding → ToleranceNotMet warning, coarser result kept
	double PositionScale = 1.0;				   // MATHEMATICS §7 (adapter passes 100)
	double RailWidthWarn = 0.002, RailWidthError = 0.0; // 0 → max(0.010, 0.01·e) (MATHEMATICS §2.4)
};
struct FInstanceAssetDesc
{
	std::uint32_t AssetSlot = 0;
	std::array<double,3> AnchorOffset{};
	std::array<double,4> AssetToTrack{0,0,0,1};
};
struct FSleeperLayoutDesc
{
	double Spacing = 0, GridOffset = 0, Height = 0;
	std::uint64_t Seed = 0;
	std::vector<FInstanceAssetDesc> Variants;
	double Length = 0; // transverse extent in metres
	double Width = 0;  // extent along the track in metres
};
struct FFastenerDesc
{
	FInstanceAssetDesc Asset;
	std::vector<std::array<double,2>> SeatOffsets;
	bool bMirrorLeft = true;
};
struct FCompiledTrackVisual
{
	FGaugeParams Gauge; // All zeros request derivation from the alignment
	FRenderSettings Settings;
	std::optional<FCompiledRail> Rail;
	std::optional<FCompiledRailMesh> RailMesh;
	std::optional<FCompiledSection> Trackbed;
	std::optional<FSleeperLayoutDesc> Sleepers;
	std::vector<FFastenerDesc> Fasteners;
	std::uint64_t ContentHash = 0;
	std::uint16_t TrackbedMaterialBase = 1;
	double RailTileAlong = 1, RailTileAcross = 1; // metres
};
using FCompiledTrackVisualPtr = std::shared_ptr<const FCompiledTrackVisual>;
// Two ballast beds change into each other over a length, half before and half behind the station.
struct FBedBlend
{
	double Station = 0, Length = 0; // m
	const FCompiledSection *Before = nullptr, *After = nullptr;
	std::int32_t Construction = 0; // the one behind the station
	// Only the two constructions at the station take part, also if the transition ends exactly where a third one begins.
	bool Reaches(const FChunkRange &C) const
	{
		return (C.Construction == Construction || C.Construction == Construction - 1) && C.S0.Value <= Station + Length / 2 && C.S1.Value >= Station - Length / 2;
	}
};
RAILWAYRENDERING_API bool CanBlend(const FCompiledTrackVisual &Before, const FCompiledTrackVisual &After);
struct FChunkMeshRequest
{
	const FChunkRange *Chunk;
	std::int32_t Lod;
	bool bRails = true, bTrackbed = true;
	std::vector<FStation>* DebugSamplerCuts = nullptr; // caller-owned, optional, filled synchronously
	std::span<const FBedBlend> Blends{}; // of the whole track; others than those of this chunk are ignored
};
RAILWAYRENDERING_API ERenderStatus BuildChunkMesh(const Track::FTrackAlignment &, const FCompiledTrackVisual &,
												  const FChunkMeshRequest &, FRenderMeshBuffers &Out, FSamplingStats &,
												  FRenderReport &, const std::atomic<bool> *Cancel = nullptr);
} // namespace Railway::Rendering

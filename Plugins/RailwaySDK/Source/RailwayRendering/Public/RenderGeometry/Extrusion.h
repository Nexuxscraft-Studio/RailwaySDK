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
struct FChunkMeshRequest
{
	const FChunkRange *Chunk;
	std::int32_t Lod;
	bool bRails = true, bTrackbed = true;
	std::vector<FStation>* DebugSamplerCuts = nullptr; // caller-owned, optional, filled synchronously
};
RAILWAYRENDERING_API ERenderStatus BuildChunkMesh(const Track::FTrackAlignment &, const FCompiledTrackVisual &,
												  const FChunkMeshRequest &, FRenderMeshBuffers &Out, FSamplingStats &,
												  FRenderReport &, const std::atomic<bool> *Cancel = nullptr);
} // namespace Railway::Rendering

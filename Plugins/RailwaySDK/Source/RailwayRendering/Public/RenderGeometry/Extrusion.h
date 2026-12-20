#pragma once
#include "RenderGeometry/Chunking.h"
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
struct FCompiledTrackVisual
{
	FGaugeParams Gauge; // All zeros request derivation from the alignment
	FRenderSettings Settings;
};
struct FChunkMeshRequest
{
	const FChunkRange *Chunk;
	std::int32_t Lod;
	bool bRails = true, bTrackbed = true;
};
RAILWAYRENDERING_API ERenderStatus BuildChunkMesh(const Track::FTrackAlignment &, const FCompiledTrackVisual &,
												  const FChunkMeshRequest &, FRenderMeshBuffers &Out, FSamplingStats &,
												  FRenderReport &, const std::atomic<bool> *Cancel = nullptr);
} // namespace Railway::Rendering

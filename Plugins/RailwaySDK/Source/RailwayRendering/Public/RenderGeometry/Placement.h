#pragma once
#include "RenderGeometry/Extrusion.h"
#include "RenderGeometry/TrackJoints.h"

namespace Railway::Rendering
{
struct FRenderInstance
{
	FTrackVec3 Position;
	FTrackBasis Basis;
	std::uint32_t AssetSlot = 0;
	std::int64_t GridIndex = 0;
	std::uint8_t Rail = 0; // 0 sleeper, 1 left, 2 right
	double Distance = 0;   // along the track, m
};
RAILWAYRENDERING_API ERenderStatus PlaceSleepers(const Track::FTrackAlignment&, const FCompiledTrackVisual&,
	const FChunkRange&, std::vector<FRenderInstance>& Out, FRenderReport&, const FSleeperFit* Fit = nullptr);
RAILWAYRENDERING_API ERenderStatus PlaceFasteners(const FCompiledTrackVisual&, std::span<const FRenderInstance> Sleepers,
	std::vector<FRenderInstance>& Out, FRenderReport&);
}

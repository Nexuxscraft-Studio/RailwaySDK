#pragma once
#include "RenderGeometry/Extrusion.h"
#include "RenderGeometry/TrackJoints.h"

namespace Railway::Rendering
{
RAILWAYRENDERING_API std::uint64_t HashAlignmentRange(const Track::FTrackAlignment &, FStation S0, FStation S1);
RAILWAYRENDERING_API std::uint64_t HashChunk(const FChunkRange &, const FCompiledTrackVisual &, std::int32_t Lod);
// Rails and trackbed on one side, sleepers and fasteners on the other, so that a new spacing does not build rails again.
// The parts of the visual are the same for all its chunks and are passed in.
RAILWAYRENDERING_API std::uint64_t HashVisualMesh(const FCompiledTrackVisual &);
RAILWAYRENDERING_API std::uint64_t HashVisualInstances(const FCompiledTrackVisual &);
RAILWAYRENDERING_API std::uint64_t HashChunkMesh(const FChunkRange &, const FCompiledTrackVisual &, std::uint64_t VisualMesh, std::span<const FBedBlend>);
RAILWAYRENDERING_API std::uint64_t HashChunkInstances(const FChunkRange &, const FCompiledTrackVisual &, std::uint64_t VisualInstances, const FSleeperFit *);
}

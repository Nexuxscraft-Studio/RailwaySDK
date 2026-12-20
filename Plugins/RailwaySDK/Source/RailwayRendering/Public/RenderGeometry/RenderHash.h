#pragma once
#include "RenderGeometry/Chunking.h"

namespace Railway::Rendering
{
struct FCompiledTrackVisual;
RAILWAYRENDERING_API std::uint64_t HashAlignmentRange(const Track::FTrackAlignment &, FStation S0, FStation S1);
RAILWAYRENDERING_API std::uint64_t HashChunk(const FChunkRange &, const FCompiledTrackVisual &, std::int32_t Lod);
}

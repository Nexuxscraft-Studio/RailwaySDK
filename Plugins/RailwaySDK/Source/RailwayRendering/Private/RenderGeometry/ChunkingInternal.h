#pragma once
#include "RenderGeometry/Extrusion.h"

namespace Railway::Rendering
{
// Appends the chunks of one construction. Their cuts follow the grid of the whole track, so that moving a border
// changes only the chunks next to it. The ends of the range are open; the caller decides which ones to close.
ERenderStatus PartitionConstruction(const Track::FTrackAlignment &, const FCompiledTrackVisual &, FStation S0, FStation S1,
	std::int32_t Construction, std::vector<FChunkRange> &Out, FRenderReport &);
}

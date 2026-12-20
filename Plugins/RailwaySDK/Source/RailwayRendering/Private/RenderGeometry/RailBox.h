#pragma once
#include "RenderGeometry/RenderTypes.h"

namespace Railway::Rendering
{
inline FTrackVec3 RailBoxPosition(const Track::FTrackFrame& Frame, double W, double Z)
{
	return Frame.Origin + Frame.Basis.R * W + Frame.Basis.U * Z;
}
}

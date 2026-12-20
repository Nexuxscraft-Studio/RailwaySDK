#pragma once
#include "RenderGeometry/RenderTypes.h"

namespace Railway::Rendering
{
struct FGaugeParams
{
	double Gauge = 0, MeasurementDepth = 0, CantReferenceWidth = 0;
}; // m

// Recovers G, e, d_G from public FTrackAlignment queries (MATHEMATICS §2.4). Ok or TrackQueryFailed.
RAILWAYRENDERING_API ERenderStatus DeriveGaugeParams(const Track::FTrackAlignment &, FGaugeParams &Out,
													 FStation At = FStation(0));
} // namespace Railway::Rendering

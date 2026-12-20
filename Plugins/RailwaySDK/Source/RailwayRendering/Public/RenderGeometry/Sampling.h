#pragma once
#include "RenderGeometry/RenderTypes.h"

namespace Railway::Rendering
{
struct FCrossSectionPoint
{
	double W, Z;
	EAnchor Anchor;
};
struct FLodTolerance
{
	double ChordError = 0.001;
	double FrameAngle = 0.01745;
	double MaxSpacing = 8;
	double MinSpacing = 0.05;
	std::int32_t MaxDepth = 20;
};
struct FSamplingStats
{
	std::int32_t ToleranceNotMet = 0;
	std::int64_t FrameEvaluations = 0;
};
RAILWAYRENDERING_API ERenderStatus SampleRenderStations(const Track::FTrackAlignment &, FStation S0, FStation S1,
														std::span<const FCrossSectionPoint> Points,
														const FLodTolerance &, std::vector<FStation> &Out,
														FSamplingStats &, FRenderReport &);
} // namespace Railway::Rendering

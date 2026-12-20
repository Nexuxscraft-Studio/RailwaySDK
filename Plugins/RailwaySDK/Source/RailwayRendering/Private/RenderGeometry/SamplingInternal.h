#pragma once
#include "RenderGeometry/Sampling.h"
namespace Railway::Rendering
{
ERenderStatus SampleWithBudget(const Track::FTrackAlignment &A, FStation S0, FStation S1,
							   std::span<const FCrossSectionPoint> Points, const FLodTolerance &Tol,
							   std::vector<FStation> &Out, FSamplingStats &Stats, FRenderReport &Report,
							   std::size_t Limit, bool bStripPairs = false);
}

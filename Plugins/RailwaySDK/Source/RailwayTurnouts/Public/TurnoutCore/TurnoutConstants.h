#pragma once

#include <limits>

// Numerical limits of the turnout mathematics (MATHEMATICS sections 4, 8 and 10). None of them is a railway rule.
namespace Railway::Turnouts
{
inline constexpr double K_ShortestPathElement = 1e-3;    // m, shortest straight or arc of a path
inline constexpr double K_SmallestRadius = 1.0;          // m, limit of RailwayTrack (curvature <= 1/m)
inline constexpr double K_FlattestCrossing = 1e-3;       // sin of the crossing angle
inline constexpr double K_CrossingResidual = 1e-9;       // m
inline constexpr double K_SameCrossing = 1e-6;           // m, one root found from both sides of an element joint
inline constexpr double K_CellHeading = 0.25;            // rad, largest change of heading in one search cell
inline constexpr double K_SmallestRailRatio = 1e-6;      // length of an offset rail / length of its path. Rounding of a station
                                                         // is about 1e-15 m / ratio and has to stay within the margin of 1e-9 m
inline constexpr int K_SearchSteps = 200;
inline constexpr double K_PlaneTolerance = 1e-6;         // m, stored heights and cant against the common plane
inline constexpr double K_VerticalCurveGap = 2e-3;       // m, a stored vertical curve is this much shorter than half a span
inline constexpr double K_ShortestSpan = 24e-3;          // m
inline constexpr int K_MostSpans = 100000;               // of one arc; more is a mistake in the values, not a turnout
inline constexpr double K_RatioConflict = 1e-9;          // rad
inline constexpr double K_NaN = std::numeric_limits<double>::quiet_NaN(); // no result
}

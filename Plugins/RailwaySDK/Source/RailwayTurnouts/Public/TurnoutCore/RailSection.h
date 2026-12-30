#pragma once

#include "TurnoutCore/TurnoutCoreApi.h"
#include "TrackCore/TrackTypes.h"
#include <optional>
#include <span>

namespace Railway::Turnouts
{
// The two widths of a rail profile that a turnout needs. Rendering compiles the same outline for its meshes.
struct FRailSection
{
	double HeadWidth = 0; // m, gauge face to the back of the head, at the depth where the gauge is measured
	double FootReach = 0; // m, gauge face to the outermost point behind it, normally the edge of the foot
};

// Outline of a right rail as in the rail profile: X from the track outwards, Y up from the running surface, closed, in metres.
// Inclination turns it as RailwayRendering does. Empty if a value is not finite, or if the line at Depth does not cross the rail
// in exactly one piece (a grooved rail, or a depth beside the head).
RAILWAYTURNOUTS_API std::optional<FRailSection> MeasureRail(std::span<const Track::FTrackVec2> Outline, double Inclination, double Depth);
}

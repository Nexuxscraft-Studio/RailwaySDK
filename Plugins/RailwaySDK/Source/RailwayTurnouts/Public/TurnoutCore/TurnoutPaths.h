#pragma once

#include "TurnoutCore/TurnoutLayout.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include <functional>

// Both directions between a turnout and the alignment descriptions of RailwayTrack (MATHEMATICS section 8.2).
// Nothing is saved here; the result is the input of FTrackAlignmentBuilder.
namespace Railway::Turnouts
{
struct FTurnoutAlignments
{
	Track::FTrackAlignmentDesc Through, Diverging;
};

struct FTurnoutPlacement
{
	Track::FTrackVec2 Position; // m, Toe in the route
	double Heading = 0;         // rad, facing direction
	int SpansPerArc = 0;        // 0 = as many as K_PlaneTolerance needs. Fewer are for measurements: ReadAlignments refuses them
};

// Number of spans of one arc so that stored heights and cant stay within Tolerance (MATHEMATICS section 8.3).
RAILWAYTURNOUTS_API int RequiredSpans(double ArcAngle, double Radius, double LargestHeading, const FInclinedPlane& Plane,
	double Tolerance = K_PlaneTolerance);

// Exact height, grade and cant at every span end, two parabolas in between, linear cant. Needs a cant reference width
// wider than the gauge, also on the level. Empty with a reason if a value is missing or an arc is too short for vertical
// curves in a gradient.
RAILWAYTURNOUTS_API std::optional<FTurnoutAlignments> MakeAlignments(const FTurnoutPlan& Plan, const FTurnoutPlacement& Placement,
	const std::function<Track::FTrackElementId()>& NewId, FTurnoutReport& Report);

// What the builder of RailwayTrack said about each path: the causes behind PathsInvalid, and its warnings.
struct FTurnoutPathReports
{
	Track::FTrackBuildReport Through, Diverging;
};

// Reads paths back into the turnout frame and checks the limits of this build. The stored paths decide, not a definition.
// PathReports stays empty if a limit of this build is found before the paths are built.
RAILWAYTURNOUTS_API std::optional<FTurnoutPlan> ReadAlignments(const FTurnoutAlignments& Stored, FTurnoutReport& Report,
	FTurnoutPathReports* PathReports = nullptr);
}

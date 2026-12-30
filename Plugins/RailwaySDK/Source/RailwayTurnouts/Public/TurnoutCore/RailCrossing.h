#pragma once

#include "TurnoutCore/PlanPath.h"
#include "TurnoutCore/TurnoutConstants.h"
#include <cstdint>

namespace Railway::Turnouts
{
struct FRailCrossing
{
	Track::FTrackVec2 Point;
	double StationA = 0, StationB = 0; // m, on the centre lines
	double HeadingA = 0, HeadingB = 0; // rad
	double Angle = 0;                  // heading of B minus heading of A, -pi..pi
};

enum class ECrossingStatus : std::uint8_t
{
	Ok,
	InvalidInput,    // not finite, or an empty path
	IrregularOffset, // 1 - curvature * offset < K_SmallestRailRatio: the offset curve is only a point or turns back
	NotConverged     // limit of steps, or a residual above K_CrossingResidual
};

struct FCrossingOptions
{
	int MaxSteps = K_SearchSteps;
};

struct FCrossingResult
{
	ECrossingStatus Status = ECrossingStatus::InvalidInput;
	std::vector<FRailCrossing> Crossings; // sorted by station on B; none twice at element joints
	std::vector<FRailCrossing> Touches;   // tangential contact, conditioned too badly to be a crossing
	bool bCommonRail = false;             // both curves run in the same place over an interval
};

// General search of MATHEMATICS section 4: all places where offset OffsetA of path A meets offset OffsetB of path B.
// It knows only paths and offsets, no turnout. Flat crossings are returned; the caller decides by their angle.
RAILWAYTURNOUTS_API FCrossingResult FindRailCrossings(const FPlanPath& A, double OffsetA,
	const FPlanPath& B, double OffsetB, const FCrossingOptions& Options = {});
}

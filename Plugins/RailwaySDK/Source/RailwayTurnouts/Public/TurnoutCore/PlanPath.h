#pragma once

#include "TurnoutCore/TurnoutCoreApi.h"
#include "TrackCore/TrackTypes.h"
#include <optional>
#include <span>
#include <vector>

namespace Railway::Turnouts
{
struct FPlanElement
{
	double Curvature = 0; // 1/m, + right, 0 = straight
	double Length = 0;    // m
};

struct FPlanPose
{
	Track::FTrackVec2 Position; // m
	double Heading = 0;         // rad, wrapped to -pi..pi
	double Curvature = 0;       // 1/m, behind a joint that of the following element
};

struct FPlanSegment
{
	double Station = 0, Length = 0, Curvature = 0;
	Track::FTrackVec2 Start;
	double Heading = 0;
};

struct FPlanProjection
{
	double Station = 0;
	double Offset = 0; // m, + right of the path
};

// Chain of straights and arcs in the plane of the turnout frame (origin Toe, X facing, Y right), joined with equal
// position and heading. The elements are evaluated by RailwayTrack. Only what a turnout needs in addition is here:
// closed projection, offset points and a straight extension. Immutable after Make; an empty path has length 0.
class FPlanPath
{
public:
	FPlanPath() = default;

	// Empty result if a value is not finite, a length is not positive, or one arc turns by 2 pi or more.
	static RAILWAYTURNOUTS_API std::optional<FPlanPath> Make(std::span<const FPlanElement> Elements,
		Track::FTrackVec2 Start = {}, double Heading = 0);

	double GetLength() const { return Length; }
	std::span<const FPlanSegment> GetSegments() const { return Segments; }

	// Stations outside [0, length] by more than the tolerance of RailwayTrack give NaN.
	RAILWAYTURNOUTS_API FPlanPose Evaluate(double Station) const;
	RAILWAYTURNOUTS_API Track::FTrackVec2 OffsetPoint(double Station, double Offset) const;

	// Nearest foot point inside the path, closed form for straights and arcs. Empty if no foot lies inside.
	RAILWAYTURNOUTS_API std::optional<FPlanProjection> Project(Track::FTrackVec2 Point) const;

	// The same path with a straight of this length added behind its end. Used for searching only.
	RAILWAYTURNOUTS_API FPlanPath Extended(double ByLength) const;

private:
	std::vector<FPlanSegment> Segments;
	double Length = 0;
};

// Single elements without their ends: a straight as endless line, an arc as full circle. Local station from the start.
RAILWAYTURNOUTS_API FPlanPose EvaluateSegment(const FPlanSegment& Segment, double LocalStation);
RAILWAYTURNOUTS_API FPlanProjection ProjectOnSegment(const FPlanSegment& Segment, Track::FTrackVec2 Point); // local station
}

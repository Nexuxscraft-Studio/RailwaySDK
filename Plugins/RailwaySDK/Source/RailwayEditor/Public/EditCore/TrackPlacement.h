#pragma once

// Geometry of track laying. Standard library and TrackCore only; metres, radians, route-local axes of RailwayTrack.
// Formulas and bounds: Docs/RailwayEditor/TRACK_PLACEMENT_MATHEMATICS.md and PARALLEL_TRACK_GEOMETRY.md.

#include "TrackCore/TrackAlignmentBuilder.h"
#include <functional>
#include <optional>
#include <vector>

#ifndef RAILWAYEDITOR_API
#define RAILWAYEDITOR_API
#endif

namespace Railway::Edit
{
using namespace Railway::Track;

inline constexpr double K_ShortestElement = 1e-3; // m, shortest element an edit may create
inline constexpr double K_ShortestTransition = 0.1; // m, automatic transition between nearly equal radii
inline constexpr double K_SameCurvature = 1e-9; // 1/m
inline constexpr double K_ParallelTolerance = 1e-4; // m, largest lateral error of a parallel transition
inline constexpr double K_Level = 1e-10; // grades closer than this are the same grade

/** State at the end of a track, seen in the direction of travel. */
struct FEnd
{
	FTrackVec2 Position;
	double Heading = 0, Curvature = 0;
	double Elevation = 0, Grade = 0, Cant = 0;
};
/** The same place seen in the opposite direction. */
RAILWAYEDITOR_API FEnd Reverse(const FEnd& End);
/** bAtStart: the state at station 0, still in the direction of the stations. */
RAILWAYEDITOR_API FEnd EndOf(const FTrackAlignment& Track, bool bAtStart = false);

enum class EMode : std::uint8_t { Straight, Curve, Transition };
enum class ESide : std::uint8_t { FromTarget, Left, Right };

enum class EIssue : std::uint8_t
{
	// Errors
	NeedsDirection, TooShort, Behind, NoSide, Radius, Transition, SameCurvature, Contradiction, FullCircle, NoRadius,
	JoinNotInLine, JoinOpposite, JoinBehind, JoinNoSpace, JoinTransition, JoinShift, JoinMode, JoinSide,
	GradeTooShort, HeightNotReachable, GradeLimit, CantNeedsTransition, CantAtJoin, LockAtJoin,
	ParallelRadius, ParallelAccuracy, Build,
	// Warnings
	CurvatureJump, ParallelGrade
};

struct FIssue
{
	EIssue Code;
	bool bError = true;
	double Value = 0, Limit = 0;
	int Track = 0; // 0: reference track, 1..: parallel tracks
};
RAILWAYEDITOR_API bool HasErrors(const std::vector<FIssue>& Issues);

/** New elements behind an end. Stations start at 0. */
struct FPart
{
	FEnd Start, End;
	double Length = 0;
	std::vector<FHorizontalElementDesc> Elements; // without IDs and start poses
	std::vector<double> Bounds; // station behind each element of the reference track
	std::vector<FProfilePointDesc> Profile;
	std::vector<FCantPointDesc> Cant;
	std::vector<FIssue> Issues;
	bool IsValid() const { return !Elements.empty() && !HasErrors(Issues); }
};

struct FPlanRequest
{
	FEnd Start;
	bool bHasDirection = true; // false: a straight takes its direction from the target
	EMode Mode = EMode::Straight;
	FTrackVec2 Target;
	std::optional<double> Length; // of the main element, without an added transition
	std::optional<double> Angle; // of an arc, rad, positive
	double Radius = 300;
	bool bRadiusFromTarget = false;
	ESide Side = ESide::FromTarget;
	bool bToStraight = false; // a transition ends without curvature instead of with Radius
	bool bAutoTransitions = true;
	double TransitionLength = 30; // between a straight and a curve
	double LengthStep = 0; // 0: off. A length that comes from the target is rounded to it
	std::optional<FEnd> Join; // the new part ends exactly here, in its own direction of travel
};
/** Plan of the next part. Profile and Cant stay empty. */
RAILWAYEDITOR_API FPart MakePlan(const FPlanRequest& Request);

struct FHeightRequest
{
	bool bHasGrade = true; // false: a new track has no grade to continue
	std::optional<double> EndElevation, EndGrade; // one or both
	double VerticalRadius = 2000;
};
/**
 * Fills Profile and the end of the part. The vertical curve lies completely behind the start, so existing track keeps its height.
 * Both values given: a second vertical curve leads to the wanted grade.
 */
RAILWAYEDITOR_API void MakeProfile(FPart& Part, const FHeightRequest& Request);
/** Cant in curves, in the direction of the curve; ramps lie on transitions. Fills Cant and the end of the part. */
RAILWAYEDITOR_API void MakeCant(FPart& Part, double CantInCurves, std::optional<double> Join = {});

/** Place beside a track; Offset is positive to the right. */
RAILWAYEDITOR_API FEnd Beside(const FEnd& End, double Offset);
/**
 * Parallel of a finished part. Straights and arcs are exact. A transition becomes a chain of clothoids that hits both ends
 * exactly and stays within K_ParallelTolerance in between. Height and grade at the end belong to the same cross-section; without
 * room for the second vertical curve only the height does, with the warning ParallelGrade.
 */
RAILWAYEDITOR_API FPart MakeParallel(const FPart& Reference, const FEnd& Start, double Offset, bool bHasGrade, double VerticalRadius, int Track, double* OutLateralError = nullptr);

using FNewId = std::function<FTrackElementId()>;
/** The part as a track of its own. */
RAILWAYEDITOR_API FTrackAlignmentDesc ToDesc(const FPart& Part, const FTrackGaugeDesc& Gauge, ECantPivot Pivot, const FNewId& NewId);
/** Adds the part behind the last station. Everything before it stays as it is. */
RAILWAYEDITOR_API void Append(FTrackAlignmentDesc& Track, const FPart& Part, const FNewId& NewId);
RAILWAYEDITOR_API double LengthOf(const FTrackAlignmentDesc& Track);
/** Elements First..Last as a track of its own with the same places and heights. */
RAILWAYEDITOR_API FTrackAlignmentDesc Extract(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, std::size_t First, std::size_t Last);

/** Differences between two ends that meet. Both are given in the direction that leaves their track. */
struct FFit
{
	double Distance = 0, Height = 0; // m
	double Heading = 0, Grade = 0; // rad, ratio
	double Curvature = 0, Cant = 0; // 1/m, m
	/** Position, height, direction, grade and cant agree. A step of the curvature is allowed. */
	RAILWAYEDITOR_API bool IsContinuous() const;
	RAILWAYEDITOR_API bool HasCurvatureStep() const;
};
RAILWAYEDITOR_API FFit Compare(const FEnd& A, const FEnd& B);
}

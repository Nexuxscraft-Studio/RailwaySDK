#pragma once

// Changes of laid track: values of elements, heights, cant, split, join and reverse. Standard library and TrackCore only;
// metres, radians, route-local axes of RailwayTrack. Every function returns a new description and leaves its input alone.
// The builder of RailwayTrack still decides whether the result is a track. Formulas: Docs/RailwayEditor/TRACK_EDITING_MATHEMATICS.md.

#include "EditCore/TrackPlacement.h"
#include <span>

namespace Railway::Edit
{
inline constexpr double K_LargestJoinShift = 1e-5; // m, how far joining may move the second track
inline constexpr double K_ShortestVerticalCurve = 1e-2; // m
inline constexpr double K_StationGap = 1e-3; // m, between a vertical curve and the next point of heights, cant or plan

enum class EChange : std::uint8_t
{
	// Errors
	NotFinite, TooShort, Radius, FullCircle, Kind, SameCurvature, OutOfTrack, AtTrackEnd, NextToBorder, NextToPoint,
	FixedStraight, FixedNeighbours, FixedParallel, FixedTransition, FixedNoSpace, FixedSide, FixedGrade,
	InsideCurve, NoRoom, CurveOverlap, GradeLimit, PointOrder, EndPoint, NoGradeChange,
	JoinPlace, JoinHeading, JoinHeight, JoinGrade, JoinCant, JoinGauge, JoinWidth, JoinPivot, JoinShift,
	GroundLimits, GroundGap, GroundGrade, GroundNoWay,
	// Notes
	CurvatureStep, CurveShortened, TransitionFollows
};

struct FChangeIssue
{
	EChange Code;
	bool bError = true;
	double Station = 0, Value = 0, Limit = 0;
};

/** Old stations From0..From1 are now at To0..To1, linear in between. Reversed track has To1 < To0. */
struct FStationPiece
{
	double From0 = 0, From1 = 0, To0 = 0, To1 = 0;
};
/** New place of an old station; empty if it is not in the map. At a border the later piece counts. */
RAILWAYEDITOR_API std::optional<double> MapStation(std::span<const FStationPiece> Map, double Station);
/** One map for two changes, one after the other. Both keep the order of the stations. */
RAILWAYEDITOR_API std::vector<FStationPiece> Chain(std::span<const FStationPiece> First, std::span<const FStationPiece> Second);

struct FChanged
{
	FTrackAlignmentDesc Track;
	std::vector<FStationPiece> Map;
	std::vector<FChangeIssue> Issues;
	RAILWAYEDITOR_API bool IsValid() const;
};

/** What stays in its place when an element changes. */
enum class EHold : std::uint8_t
{
	Start, // everything behind the element moves as one piece
	End, // everything before it moves as one piece
	Both // both ends stay with height and gradient; the straights beside the curve and the curve itself take up the change
};
enum class EHeights : std::uint8_t
{
	KeepHeights, // points keep their height, gradients change
	KeepGrades // points keep their gradients, later heights change
};

struct FElementChange
{
	std::size_t Index = 0;
	std::optional<double> Length, StartCurvature, EndCurvature; // an arc uses StartCurvature
};
struct FChangeRules
{
	EHold Hold = EHold::Start;
	EHeights Heights = EHeights::KeepHeights;
	bool bTransitionsFollow = true; // transitions beside a changed curvature take it over
};
RAILWAYEDITOR_API FChanged ChangeElement(const FTrackAlignmentDesc& Track, const FElementChange& Change, const FChangeRules& Rules);

/** What a handle in the viewport moves. */
enum class EGrip : std::uint8_t
{
	Start, // length; the end of the element stays
	End, // length; the start of the element stays
	Middle // curvature of an arc
};
/**
 * The change that brings the grip as close to Target as its element allows. Step: length and radius are rounded to it; 0: off.
 * Empty if nothing fits. Heights play no part. Hold and transitions as in Rules; Both also applies to Start and End.
 */
RAILWAYEDITOR_API std::optional<FElementChange> Drag(const FTrackAlignmentDesc& Track, std::size_t Index, EGrip Grip, FTrackVec2 Target, const FChangeRules& Rules, double Step = 0);
/** Rules for a grip: Start keeps the end and the other way round, unless both ends are fixed. */
RAILWAYEDITOR_API FChangeRules RulesOf(EGrip Grip, FChangeRules Rules);

/** Moves the whole track as one piece. */
struct FTrackMove
{
	std::optional<double> X, Y, Heading, Elevation; // of station 0
};
RAILWAYEDITOR_API FChanged MoveTrack(const FTrackAlignmentDesc& Track, const FTrackMove& Move);

// Heights. Points are counted as in FTrackAlignmentDesc::Profile. Points without a vertical curve between the ends are superfluous,
// because the builder allows no kink there; Tidy removes them, and every change does so first.
RAILWAYEDITOR_API void Tidy(FTrackAlignmentDesc& Track);

struct FProfilePointInfo
{
	double GradeBefore = 0, GradeAfter = 0;
	double Begin = 0, End = 0; // of the vertical curve
	double Radius = 0; // 0: no change of gradient
	std::optional<double> Extreme; // station of the highest or lowest place, if it lies inside the curve
	double ExtremeElevation = 0;
	bool bCrest = false;
};
RAILWAYEDITOR_API std::vector<FProfilePointInfo> Describe(std::span<const FProfilePointDesc> Profile);
/** Height by the closed formula of the parabola. */
RAILWAYEDITOR_API double ElevationAt(std::span<const FProfilePointDesc> Profile, double Station);

/** Curve: wanted length of the vertical curve; it becomes shorter if there is less room. Without Elevation the shape stays. */
RAILWAYEDITOR_API FChanged InsertProfilePoint(const FTrackAlignmentDesc& Track, double Station, std::optional<double> Elevation, double Curve, std::size_t* OutIndex = nullptr);
/** With KeepGrades all later points move up or down with this one. */
RAILWAYEDITOR_API FChanged MoveProfilePoint(const FTrackAlignmentDesc& Track, std::size_t Index, std::optional<double> Station, std::optional<double> Elevation, EHeights Heights = EHeights::KeepHeights);
RAILWAYEDITOR_API FChanged RaiseProfilePoints(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points, double Rise);
RAILWAYEDITOR_API FChanged DeleteProfilePoints(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points);
RAILWAYEDITOR_API FChanged SetVerticalCurves(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points, std::optional<double> Length, std::optional<double> Radius);
/** Gradient from point First to Last; points in between go. Without Grade the heights of both stay. Otherwise Last gets the height, and with KeepGrades all later points move with it. */
RAILWAYEDITOR_API FChanged SetGrade(const FTrackAlignmentDesc& Track, std::size_t First, std::size_t Last, std::optional<double> Grade, EHeights Heights = EHeights::KeepHeights);
/** The track gets this height at any station. Points closer than half of Curve move together; if there are none, a new point is added. */
RAILWAYEDITOR_API FChanged SetHeightAt(const FTrackAlignmentDesc& Track, double Station, double Elevation, double Curve, EHeights Heights = EHeights::KeepHeights);
/** One gradient between two stations. Its ends are points whose vertical curves are there, or new points; the curves lie on both sides of them. */
RAILWAYEDITOR_API FChanged SetGradeBetween(const FTrackAlignmentDesc& Track, double From, double To, double Grade, double Curve, EHeights Heights = EHeights::KeepHeights);

// Cant: positive raises the left rail, linear between the points.
RAILWAYEDITOR_API double CantAt(std::span<const FCantPointDesc> Cant, double Station);
RAILWAYEDITOR_API FChanged InsertCantPoint(const FTrackAlignmentDesc& Track, double Station, std::optional<double> Cant, std::size_t* OutIndex = nullptr);
RAILWAYEDITOR_API FChanged MoveCantPoint(const FTrackAlignmentDesc& Track, std::size_t Index, std::optional<double> Station, std::optional<double> Cant);
RAILWAYEDITOR_API FChanged SetCant(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points, double Cant);
RAILWAYEDITOR_API FChanged DeleteCantPoints(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points);

/** Part between two stations with the same places, heights and cant. Elements keep their IDs, also those that are cut. */
RAILWAYEDITOR_API FTrackAlignmentDesc CutOut(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, double From, double To, std::vector<FChangeIssue>* Issues = nullptr);

struct FSplit
{
	FTrackAlignmentDesc First, Second;
	std::size_t Element = 0; // last element of First
	bool bInside = false; // false: between two elements, and no element was cut
	double Station = 0;
	std::vector<FStationPiece> FirstMap, SecondMap;
	std::vector<FChangeIssue> Issues;
	RAILWAYEDITOR_API bool IsValid() const;
};
/** The second part of a cut element gets a new ID. */
RAILWAYEDITOR_API FSplit Split(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, double Station, const FNewId& NewId);

/** A track without the part between two stations. The part and the rests lie exactly where the track was. */
struct FIntervalCut
{
	std::optional<FTrackAlignmentDesc> Before, After; // empty: nothing remains there
	FTrackAlignmentDesc Inside; // in the direction of the track
	double From = 0, To = 0; // stations of the cuts, exactly on a border if they touch it
	std::vector<FStationPiece> BeforeMap, InsideMap, AfterMap;
	std::vector<FChangeIssue> Issues;
	RAILWAYEDITOR_API bool IsValid() const;
};
/**
 * Both cuts in the same original geometry, with the limits of Split. An end of the track within 1e-6 m is meant exactly.
 * The first rest (Before, else After) keeps the ID of an element that is cut; the other pieces of it get new ones. Whole elements keep theirs.
 */
RAILWAYEDITOR_API FIntervalCut CutInterval(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, double From, double To, const FNewId& NewId);

/**
 * Makes a track longer at its ends, straight on with the last gradient. The first and last element must be straight, without vertical
 * curve or change of cant at that end (Kind, InsideCurve, PointOrder). Heights and places of the old part stay. Map: of the old stations.
 */
RAILWAYEDITOR_API FChanged Lengthen(const FTrackAlignmentDesc& Track, double AtStart, double AtEnd);
/** Element Index and the next one as one element with the ID of the first, if they are two straights or two arcs of the same radius. Kind: they are not. */
RAILWAYEDITOR_API FChanged MergeElements(const FTrackAlignmentDesc& Track, std::size_t Index);

struct FJoin : FChanged // Map: of the second track
{
	FFit Fit;
	double Shift = 0; // m, upper bound of the movement of the second track
};
/** The start of Second meets the end of First. JointCurve: vertical curve between two different gradients, m. */
RAILWAYEDITOR_API FJoin Join(const FTrackAlignmentDesc& First, const FTrackAlignment& FirstTrack, const FTrackAlignmentDesc& Second, const FTrackAlignment& SecondTrack, std::optional<double> JointCurve = {});

/** The same track, travelled in the other direction. */
RAILWAYEDITOR_API FChanged Reverse(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track);

/** Last step after the heights were replaced: rounds stations as the builder needs them and names what cannot be built. */
RAILWAYEDITOR_API void FinishHeights(FChanged& Changed);

/** Stations between the elements, first 0, last the length. */
RAILWAYEDITOR_API std::vector<double> ElementBorders(const FTrackAlignmentDesc& Track);
}

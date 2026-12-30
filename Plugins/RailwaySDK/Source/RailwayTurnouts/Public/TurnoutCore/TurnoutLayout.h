#pragma once

#include "TurnoutCore/RailCrossing.h"
#include "TurnoutCore/TurnoutTypes.h"
#include <array>
#include <memory>

namespace Railway::Turnouts
{
// Paths in the turnout frame and the common plane: made from values or read from stored alignments.
struct FTurnoutPlan
{
	ETurnoutHand Hand = ETurnoutHand::Right;
	double Gauge = 0;
	FPlanPath Through, Diverging;
	FInclinedPlane Plane;
	double GaugeMeasurementDepth = 0; // m, only handed on to RailwayTrack; set by the caller or by ReadAlignments
};

struct FTurnoutPortPose
{
	ETurnoutPort Port = ETurnoutPort::Toe;
	Track::FTrackVec3 Position;  // m, turnout frame, track centre on the running plane
	double Heading = 0;          // rad, in facing direction at every port
	double Grade = 0;            // in the direction of Heading
	double CantAngle = 0, CantHeight = 0; // + left rail up
};

enum class EFrogForm : std::uint8_t { Straight, Curved }; // whether the diverging path is straight or an arc at the point

struct FFrogLayout
{
	Track::FTrackVec2 Point; // theoretical point: gauge faces cross
	double Angle = 0;        // between the gauge faces, > 0 for both hands. Not the turnout angle of a curved frog
	double Ratio = 0;        // cot(Angle), the n of 1:n
	double StationThrough = 0, StationDiverging = 0;
	EFrogForm Form = EFrogForm::Straight;

	// Real point: both gauge faces have the distance RealPointDistance from the theoretical one and are FrogBluntWidth apart.
	double RealPointDistance = 0;
	double RealStationThrough = 0, RealStationDiverging = 0;
	Track::FTrackVec2 RealPointThrough, RealPointDiverging;
};

struct FWingKnee
{
	Track::FTrackVec2 Point;
	double Station = 0;       // on the path that is guided up to here
	double FollowStation = 0; // on the other path, whose rail the wing follows from here
};

struct FGuidanceGap
{
	double Start = 0, End = 0; // stations on the own path: knee and real point
	double Length() const { return End - Start; }
};

struct FBladeLayout
{
	ETurnoutPath Path = ETurnoutPath::Through; // the blade guides on this path
	Track::ERailSide Side = Track::ERailSide::Left;
	double GaugeOffset = 0;   // m from the path centre, + right, closed
	double OpeningSign = 0;   // direction of the opening across the path, + right
	double TipStation = 0, FullHeadStation = 0, HeelStation = 0;
	double TipOffset = 0, HeelOffset = 0; // m, from the gauge face of the stock rail
	Track::FTrackVec2 TipPoint, HeelPoint;
	double PivotStation = 0;  // heel, or middle of the bending zone
	Track::FTrackVec2 PivotPoint;
	double SmallestFlangeway = 0, SmallestFlangewayStation = 0; // fully open blade
};

struct FBladeRotation
{
	Track::FTrackVec2 Pivot;
	double Angle = 0; // rad from +X towards +Y, 0 = closed
};

struct FGuardRail
{
	ETurnoutPath Path = ETurnoutPath::Through; // stations and offset refer to this path
	double FaceOffset = 0;   // working face in the parallel part, + right
	double FlareSign = 0;    // direction in which a flare opens
	double Start = 0, ParallelStart = 0, ParallelEnd = 0, End = 0;
	double FlareWidth = 0;

	// Offset of the working face with its flares. NaN outside [Start, End].
	RAILWAYTURNOUTS_API double FaceAt(double Station) const;
};

enum class ERailPart : std::uint8_t { StockRail, Blade, ClosureRail, WingRail, FrogRail, CheckRail };

// Every fixed or closed gauge face as offset of one path. Rails behind the real point are one part up to the port, because
// where a frog body ends depends on the rail profile.
struct FRailRun
{
	ERailPart Part = ERailPart::StockRail;
	ETurnoutPath Path = ETurnoutPath::Through;
	Track::ERailSide Side = Track::ERailSide::Left;
	double Offset = 0; // m, + right
	double Start = 0, End = 0;
};

// Calculated once and never changed. Rendering and physics read the same values and functions.
struct FTurnoutLayout
{
	FTurnoutPlan Plan;
	FTurnoutPartValues Parts;
	double TurnoutAngle = 0;                 // heading at Diverging without sign
	std::array<FTurnoutPortPose, 3> Ports;   // index ETurnoutPort
	FFrogLayout Frog;
	std::array<FWingKnee, 2> Knees;          // index ETurnoutPath
	std::array<FGuidanceGap, 2> Gaps;        // index ETurnoutPath
	double CheckGauge = 0;                   // frog face to working face of the check rail
	double GuardFaceWidth = 0;               // working face of the wing rail to that of the check rail
	std::array<FBladeLayout, 2> Blades;      // index ETurnoutPath
	std::array<std::optional<FGuardRail>, 2> CheckRails, WingRails; // index: path that is guided beside the check rail;
	                                         // wing rail: path that its rail guided before the knee
	std::vector<FRailRun> Rails;

	RAILWAYTURNOUTS_API const FPlanPath& PathOf(ETurnoutPath Path) const;
	double ZoneRatio() const { return Parts.Heel == EHeelType::Flexible ? Parts.HeelLength / Parts.BladeLength : 0; }

	// Distance d of the closed gauge face from that of the stock rail. NaN outside the path.
	RAILWAYTURNOUTS_API double StockRailDistance(ETurnoutPath Blade, double Station) const;
	RAILWAYTURNOUTS_API double BladeWidth(ETurnoutPath Blade, double Station) const; // min(d, head width)

	// Position 0 = set for Through, 1 = for Diverging. Results between tip and heel; NaN for other stations or positions.
	RAILWAYTURNOUTS_API double BladeOpening(ETurnoutPath Blade, double Station, double Position) const;
	RAILWAYTURNOUTS_API double BladeFreeWidth(ETurnoutPath Blade, double Station, double Position) const;
	// Gauge face moved at right angles to the closed blade. The form that all checks use; see BladeRotationOf for its limits.
	RAILWAYTURNOUTS_API Track::FTrackVec2 BladePoint(ETurnoutPath Blade, double Station, double Position) const;
	// Exact rigid movement of the part in front of the bending zone. It agrees with BladePoint across the blade up to
	// second order and keeps the length, which BladePoint does not.
	RAILWAYTURNOUTS_API FBladeRotation BladeRotationOf(ETurnoutPath Blade, double Position) const;

	// Height of the top against the running plane, <= 0.
	RAILWAYTURNOUTS_API double BladeTop(ETurnoutPath Blade, double Station) const;
	RAILWAYTURNOUTS_API double FrogTop(ETurnoutPath Path, double Station) const; // behind the real point
};

// Paths from the independent values. Empty after an error.
RAILWAYTURNOUTS_API std::optional<FTurnoutPlan> MakeTurnoutPlan(const FTurnoutPathValues& Values, ETurnoutHand Hand,
	const FInclinedPlane& Plane, FTurnoutReport& Report);

// Order: scalars, paths, frog, blades, clearances. A later group runs only without errors in the earlier ones.
// Null after an error. Adds to the report and never removes from it.
RAILWAYTURNOUTS_API std::shared_ptr<const FTurnoutLayout> CompileTurnout(const FTurnoutPlan& Plan,
	const FTurnoutPartValues& Parts, const FTurnoutChecks& Checks, FTurnoutReport& Report);

// Both steps; reports impossible scalars of paths and parts together.
RAILWAYTURNOUTS_API std::shared_ptr<const FTurnoutLayout> CompileTurnout(const FTurnoutPathValues& Values, ETurnoutHand Hand,
	const FInclinedPlane& Plane, const FTurnoutPartValues& Parts, const FTurnoutChecks& Checks, FTurnoutReport& Report);

// Geometric checks of a rigid axle at right angles to the track. Without a wheelset only WheelsetNotGiven is added.
RAILWAYTURNOUTS_API void CheckWheelset(const FTurnoutLayout& Layout, const std::optional<FWheelsetValues>& Wheelset, FTurnoutReport& Report);
}

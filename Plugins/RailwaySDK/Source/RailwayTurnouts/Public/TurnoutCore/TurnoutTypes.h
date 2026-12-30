#pragma once

#include "TurnoutCore/InclinedPlane.h"
#include "TurnoutCore/PlanPath.h"
#include "TurnoutCore/TurnoutConstants.h"
#include <cstdint>
#include <string>

// Inputs and reports. Metres and radians. Defaults mean "not set" and are refused; no default is a dimension.
namespace Railway::Turnouts
{
enum class ETurnoutHand : std::uint8_t { Right, Left };           // seen from Toe
enum class ETurnoutPath : std::uint8_t { Through, Diverging };
enum class ETurnoutPort : std::uint8_t { Toe, Through, Diverging };
enum class EHeelType : std::uint8_t { Flexible, Pivoted };

constexpr double HandSign(ETurnoutHand Hand) { return Hand == ETurnoutHand::Right ? 1.0 : -1.0; }

// Independent values of the paths: straight - arc - straight, through path straight. Everything else is derived.
struct FTurnoutPathValues
{
	double Gauge = 0;
	double LeadLength = -1;    // Toe to the start of the arc, 0 allowed
	double Radius = 0;         // centre line of the diverging path
	double Angle = 0;          // heading at the end of the arc
	double ThroughLength = 0;  // Toe to Through
	double DivergingLeg = -1;  // straight behind the arc, 0 allowed
};

struct FCheckRailValues
{
	double LengthBefore = 0, LengthAfter = 0; // parallel part before and behind the theoretical frog point, on the own path
	double FlareLength = 0, FlareWidth = 0;   // at both ends; additional flangeway at the end of the flare
};

struct FWingRailValues
{
	double LengthAfter = 0;                 // parallel part behind the theoretical frog point; it starts at the knee
	double FlareLength = 0, FlareWidth = 0;
};

struct FTopDrop
{
	double Depth = 0, Length = 0; // 0 = not lowered
};

struct FTurnoutPartValues
{
	double HeadWidth = 0;
	double TipThickness = -1;     // lateral offset of the gauge face at the tip; 0 allowed for geometry only
	double BladeLength = 0;       // tip to heel, station difference on the own path
	double Throw = 0;             // opening at the tip
	EHeelType Heel = EHeelType::Flexible;
	double HeelLength = 0;        // bending zone, only for Flexible
	double FrogFlangeway = 0, CheckFlangeway = 0;
	double FrogBluntWidth = 0;
	std::optional<double> BladeFlangeway; // required free width beside the open blade
	std::optional<double> FlangewayDepth;
	std::optional<FWingRailValues> WingRail;
	std::optional<FCheckRailValues> CheckRailThrough, CheckRailDiverging;
	FTopDrop BladeTopDrop, FrogPointDrop;
	double CheckRailRaise = 0;    // m above the running plane
};

// Given by the user for one check and not stored in layout or definition: these values belong to the vehicle.
struct FWheelsetValues
{
	double BackToBackMin = 0, BackToBackMax = 0;
	double FlangeThicknessMin = 0, FlangeThicknessMax = 0;
	std::optional<double> FlangeHeight;
};

struct FTurnoutChecks
{
	bool bForDisplay = false;           // a mesh needs a tip with thickness and rail feet that are apart at the rear ports
	std::optional<double> FootReach;    // m, gauge face to the outer edge of the rail foot, from the rail profile
	std::optional<FWheelsetValues> Wheelset;
	int MaxSearchSteps = K_SearchSteps;
};

enum class ETurnoutIssueKind : std::uint8_t
{
	Invalid,     // impossible, contradictory or not calculable within the limits of the search: no layout
	Unsupported, // possible, but not in this build: no layout
	Warning,     // layout is valid
	Information,
	NotChecked   // optional check without its input; never counts as passed
};

enum class ETurnoutIssueCode : std::uint16_t
{
	NonFinite, GaugeInvalid, RadiusInvalid, AngleInvalid, LegNegative, ElementTooShort, RatioConflict,
	ThroughEndsBeforeFrog, DivergingEndsBeforeFrog, NoCrossing, FrogBluntInvalid, FrogNotUnique, CrossingTooFlat,
	FlangewayInvalid, BladeTipInvalid, BladeTooShort, RailFeetAtPort, BladeReachesFrog, ThrowInvalid, HeelZoneInvalid,
	DropInvalid, ElementNotSupported, ThroughNotStraight, ThroughCanted, ThroughVerticalCurve, PlaneMismatch,
	PivotUnsupported, BladeGapSmall, CheckRailTooShort, NoseUnprotected, FlangeDoesNotFit, WheelsetJams, OpenBladeTouched,
	AdverseCrossSlope, WheelsetNotGiven,
	// Not in the table of 007.1, added by 007.2.
	NotConverged,     // named in MATHEMATICS section 4.1
	GuardRailInvalid, // length or flare of a check or wing rail negative, or outside its path
	WheelsetInvalid,  // wheelset values contradictory; its checks are not made
	PathsInvalid,     // stored paths cannot be built or do not belong together
	CheckNotMade      // the field names the missing value
};

struct FTurnoutIssue
{
	ETurnoutIssueKind Kind;
	ETurnoutIssueCode Code;
	std::string Field;           // value or part concerned
	double Value = 0, Limit = 0; // SI; 0 if they mean nothing for this code
};

struct FTurnoutReport
{
	std::vector<FTurnoutIssue> Issues; // always in the same order for the same input

	RAILWAYTURNOUTS_API void Add(ETurnoutIssueKind Kind, ETurnoutIssueCode Code, const char* Field, double Value = 0, double Limit = 0);
	RAILWAYTURNOUTS_API bool HasErrors() const; // Invalid or Unsupported
	RAILWAYTURNOUTS_API bool Has(ETurnoutIssueCode Code) const;
};

RAILWAYTURNOUTS_API const char* ToString(ETurnoutIssueCode Code);

// Ratio 1:n in the only meaning of the SDK, tan(angle) = 1/n. NaN if n is not positive and finite.
RAILWAYTURNOUTS_API double AngleFromRatio(double N);
RAILWAYTURNOUTS_API double RatioFromAngle(double Angle);
// For input that has both. Adds RatioConflict above K_RatioConflict.
RAILWAYTURNOUTS_API bool CheckRatio(double Angle, double N, FTurnoutReport& Report);
}

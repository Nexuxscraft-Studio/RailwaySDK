#pragma once

#include "TurnoutReferenceValues.h"
#include "TurnoutCore/BladeMotion.h"
#include "TurnoutCore/TurnoutPaths.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

// Shared by the standalone program and the automation tests. All dimensions are synthetic.
namespace Railway::Turnouts::Tests
{
// Limits of VALIDATION_AND_TESTS section 1.2. They are never raised to make a test pass.
inline constexpr double K_PlaceLimit = 1e-11;        // m
inline constexpr double K_ClosedAngleLimit = 1e-13;  // rad
inline constexpr double K_SearchAngleLimit = 1e-11;  // rad
inline constexpr double K_SampleLimit = 1e-6;        // m
inline constexpr double K_MirrorLimit = 1e-12;       // m
inline constexpr double K_ShapeLimit = 1e-14;

class FReporter
{
public:
	virtual ~FReporter() = default;
	// Reference value: recorded with its deviation.
	virtual void Near(const std::string& Label, double Actual, double Expected, double Tolerance) = 0;
	virtual void True(const std::string& Label, bool bValue) = 0;
};

struct FTurnoutTest
{
	const char* Name;
	void (*Run)(FReporter&);
};

inline FTurnoutPathValues PathsOf(const FSimpleReference& R)
{
	return {R.Gauge, R.Lead, R.Radius, R.Angle, R.Through, R.Leg};
}

inline FTurnoutPartValues PartsOf(const FSimpleReference& R)
{
	FTurnoutPartValues P;
	P.HeadWidth = R.Head;
	P.TipThickness = R.Tip;
	P.BladeLength = R.Blade;
	P.Throw = R.Throw;
	P.Heel = EHeelType::Pivoted;
	P.FrogFlangeway = R.Wing;
	P.CheckFlangeway = R.Check;
	P.FrogBluntWidth = R.Blunt;
	return P;
}

inline std::shared_ptr<const FTurnoutLayout> Compile(const FTurnoutPathValues& V, const FTurnoutPartValues& P,
	ETurnoutHand Hand = ETurnoutHand::Right, const FTurnoutChecks& Checks = {}, FTurnoutReport* Out = nullptr, FInclinedPlane Plane = {})
{
	FTurnoutReport Report;
	auto Layout = CompileTurnout(V, Hand, Plane, P, Checks, Report);
	if (Out) *Out = Report;
	return Layout;
}

// Codes that mean "wrong or doubtful". Information and checks that were not made are looked at separately.
inline std::string Findings(const FTurnoutReport& Report)
{
	std::set<std::string> Codes;
	for (const FTurnoutIssue& I : Report.Issues)
		if (I.Kind != ETurnoutIssueKind::Information && I.Kind != ETurnoutIssueKind::NotChecked) Codes.insert(ToString(I.Code));
	std::string Text;
	for (const std::string& Code : Codes) Text += (Text.empty() ? "" : ",") + Code;
	return Text;
}

inline std::function<Track::FTrackElementId()> Ids()
{
	return [Next = std::uint64_t{0}]() mutable { return Track::FTrackElementId{7, ++Next}; };
}

inline FPlanPath MakePath(std::vector<FPlanElement> Elements, Track::FTrackVec2 Start = {}, double Heading = 0)
{
	return FPlanPath::Make(Elements, Start, Heading).value();
}

// Closed formulas for right turnouts, independent of the code under test: where the rail Left metres to the left of the
// diverging path reaches the height Y.
struct FClosedPoint { double X, Heading, Station; };

inline FClosedPoint ClosedRailAt(const FTurnoutPathValues& V, double Left, double Y)
{
	const double Ro = V.Radius + Left;
	const double Up = V.Radius - Y;
	const double Across = std::sqrt((Left + Y) * (Ro + Up)); // not Ro - Up, which loses digits
	const double Theta = std::atan2(Across, Up);
	if (Theta <= V.Angle) return {V.LeadLength + Across, Theta, V.LeadLength + V.Radius * Theta};
	const double Half = std::sin(V.Angle / 2);
	const double U = (Y - V.Radius * 2 * Half * Half + Left * std::cos(V.Angle)) / std::sin(V.Angle);
	return {V.LeadLength + Ro * std::sin(V.Angle) + U * std::cos(V.Angle), V.Angle, V.LeadLength + V.Radius * V.Angle + U};
}

inline double ClosedDistanceDiverging(const FTurnoutPathValues& V, double S)
{
	const double Ro = V.Radius + V.Gauge / 2;
	const double Turn = std::clamp((S - V.LeadLength) / V.Radius, 0.0, V.Angle);
	const double Behind = (std::max)(0.0, S - V.LeadLength - V.Radius * V.Angle);
	return 2 * Ro * std::pow(std::sin(Turn / 2), 2) + Behind * std::sin(V.Angle);
}

inline double ClosedDistanceThrough(const FTurnoutPathValues& V, double S)
{
	const double H = V.Gauge / 2, Ri = V.Radius - H, U = (std::max)(0.0, S - V.LeadLength);
	const double Xe = V.Radius * std::sin(V.Angle), Ye = 2 * V.Radius * std::pow(std::sin(V.Angle / 2), 2);
	if ((U - Xe) * std::cos(V.Angle) + (H - Ye) * std::sin(V.Angle) <= 0) return U * U / (std::hypot(U, Ri) + Ri);
	return H + (U - Xe) * std::sin(V.Angle) - (H - Ye) * std::cos(V.Angle);
}

inline double ClosedShape(double Q, double Zone)
{
	if (Zone == 0) return Q;
	const double Lever = 1 - Zone / 2;
	return Q < Zone ? Q * Q / (2 * Zone * Lever) : (Q - Zone / 2) / Lever;
}
}

#include "TurnoutCore/TurnoutTypes.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Turnouts
{
void FTurnoutReport::Add(ETurnoutIssueKind Kind, ETurnoutIssueCode Code, const char* Field, double Value, double Limit)
{
	Issues.push_back({Kind, Code, Field, Value, Limit});
}

bool FTurnoutReport::HasErrors() const
{
	return std::any_of(Issues.begin(), Issues.end(), [](const FTurnoutIssue& I)
		{ return I.Kind == ETurnoutIssueKind::Invalid || I.Kind == ETurnoutIssueKind::Unsupported; });
}

bool FTurnoutReport::Has(ETurnoutIssueCode Code) const
{
	return std::any_of(Issues.begin(), Issues.end(), [Code](const FTurnoutIssue& I) { return I.Code == Code; });
}

const char* ToString(ETurnoutIssueCode Code)
{
	using E = ETurnoutIssueCode;
	switch (Code)
	{
	case E::NonFinite: return "NonFinite";
	case E::GaugeInvalid: return "GaugeInvalid";
	case E::RadiusInvalid: return "RadiusInvalid";
	case E::AngleInvalid: return "AngleInvalid";
	case E::LegNegative: return "LegNegative";
	case E::ElementTooShort: return "ElementTooShort";
	case E::RatioConflict: return "RatioConflict";
	case E::ThroughEndsBeforeFrog: return "ThroughEndsBeforeFrog";
	case E::DivergingEndsBeforeFrog: return "DivergingEndsBeforeFrog";
	case E::NoCrossing: return "NoCrossing";
	case E::FrogBluntInvalid: return "FrogBluntInvalid";
	case E::FrogNotUnique: return "FrogNotUnique";
	case E::CrossingTooFlat: return "CrossingTooFlat";
	case E::FlangewayInvalid: return "FlangewayInvalid";
	case E::BladeTipInvalid: return "BladeTipInvalid";
	case E::BladeTooShort: return "BladeTooShort";
	case E::RailFeetAtPort: return "RailFeetAtPort";
	case E::BladeReachesFrog: return "BladeReachesFrog";
	case E::ThrowInvalid: return "ThrowInvalid";
	case E::HeelZoneInvalid: return "HeelZoneInvalid";
	case E::DropInvalid: return "DropInvalid";
	case E::ElementNotSupported: return "ElementNotSupported";
	case E::ThroughNotStraight: return "ThroughNotStraight";
	case E::ThroughCanted: return "ThroughCanted";
	case E::ThroughVerticalCurve: return "ThroughVerticalCurve";
	case E::PlaneMismatch: return "PlaneMismatch";
	case E::PivotUnsupported: return "PivotUnsupported";
	case E::BladeGapSmall: return "BladeGapSmall";
	case E::CheckRailTooShort: return "CheckRailTooShort";
	case E::NoseUnprotected: return "NoseUnprotected";
	case E::FlangeDoesNotFit: return "FlangeDoesNotFit";
	case E::WheelsetJams: return "WheelsetJams";
	case E::OpenBladeTouched: return "OpenBladeTouched";
	case E::AdverseCrossSlope: return "AdverseCrossSlope";
	case E::WheelsetNotGiven: return "WheelsetNotGiven";
	case E::NotConverged: return "NotConverged";
	case E::GuardRailInvalid: return "GuardRailInvalid";
	case E::WheelsetInvalid: return "WheelsetInvalid";
	case E::PathsInvalid: return "PathsInvalid";
	case E::CheckNotMade: return "CheckNotMade";
	}
	return "Unknown";
}

double AngleFromRatio(double N)
{
	return std::isfinite(N) && N > 0 ? std::atan(1 / N) : std::numeric_limits<double>::quiet_NaN();
}

double RatioFromAngle(double Angle)
{
	return std::isfinite(Angle) && Angle > 0 && Angle < Track::K_Pi / 2
		? 1 / std::tan(Angle) : std::numeric_limits<double>::quiet_NaN();
}

bool CheckRatio(double Angle, double N, FTurnoutReport& Report)
{
	const double FromRatio = AngleFromRatio(N);
	if (!std::isfinite(Angle) || !std::isfinite(FromRatio))
	{
		Report.Add(ETurnoutIssueKind::Invalid, std::isfinite(Angle) && std::isfinite(N) ? ETurnoutIssueCode::AngleInvalid
			: ETurnoutIssueCode::NonFinite, "Ratio", N);
		return false;
	}
	if (std::abs(Angle - FromRatio) <= K_RatioConflict) return true;
	Report.Add(ETurnoutIssueKind::Invalid, ETurnoutIssueCode::RatioConflict, "Ratio", Angle, FromRatio);
	return false;
}
}

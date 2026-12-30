#include "TurnoutChecks.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>

namespace Railway::Turnouts
{
using EKind = ETurnoutIssueKind;
using ECode = ETurnoutIssueCode;

std::optional<FTurnoutPlan> MakeTurnoutPlan(const FTurnoutPathValues& V, ETurnoutHand Hand, const FInclinedPlane& Plane,
	FTurnoutReport& Report)
{
	FTurnoutReport Own;
	const auto Invalid = [&](ECode Code, const char* Field, double Value, double Limit = 0) { Own.Add(EKind::Invalid, Code, Field, Value, Limit); };
	const auto Finish = [&](std::optional<FTurnoutPlan> Plan)
	{
		Report.Issues.insert(Report.Issues.end(), Own.Issues.begin(), Own.Issues.end());
		return Plan;
	};

	const std::pair<const char*, double> Values[] = {{"Gauge", V.Gauge}, {"LeadLength", V.LeadLength}, {"Radius", V.Radius},
		{"Angle", V.Angle}, {"ThroughLength", V.ThroughLength}, {"DivergingLeg", V.DivergingLeg},
		{"Plane.Elevation", Plane.Elevation}, {"Plane.Grade", Plane.Grade}, {"Plane.CantReferenceWidth", Plane.CantReferenceWidth}};
	for (const auto& [Field, Value] : Values)
		if (!std::isfinite(Value)) Invalid(ECode::NonFinite, Field, Value);
	if (Own.HasErrors()) return Finish({});

	if (V.Gauge <= 0) Invalid(ECode::GaugeInvalid, "Gauge", V.Gauge);
	// RailwayTrack asks for a reference width above the gauge. On a level turnout it has no effect.
	else if (Plane.Grade != 0 && Plane.CantReferenceWidth <= V.Gauge)
		Invalid(ECode::GaugeInvalid, "Plane.CantReferenceWidth", Plane.CantReferenceWidth, V.Gauge);
	const double SmallestRadius = V.Gauge > 0 ? (std::max)(K_SmallestRadius, V.Gauge / 2) : K_SmallestRadius;
	if (V.Radius < K_SmallestRadius || V.Radius <= V.Gauge / 2) Invalid(ECode::RadiusInvalid, "Radius", V.Radius, SmallestRadius);
	if (!(V.Angle > 0 && V.Angle < Track::K_Pi / 2)) Invalid(ECode::AngleInvalid, "Angle", V.Angle, Track::K_Pi / 2);
	const std::pair<const char*, double> Lengths[] = {{"LeadLength", V.LeadLength}, {"DivergingLeg", V.DivergingLeg},
		{"ThroughLength", V.ThroughLength}};
	for (const auto& [Field, Value] : Lengths)
	{
		if (Value < 0) Invalid(ECode::LegNegative, Field, Value);
		else if (Value > 0 && Value < K_ShortestPathElement) Invalid(ECode::ElementTooShort, Field, Value, K_ShortestPathElement);
	}
	if (V.ThroughLength == 0) Invalid(ECode::ThroughEndsBeforeFrog, "ThroughLength", 0);
	const double Arc = V.Radius * V.Angle;
	if (!Own.HasErrors() && !(Arc >= K_ShortestPathElement)) Invalid(ECode::ElementTooShort, "Radius * Angle", Arc, K_ShortestPathElement);
	if (Own.HasErrors()) return Finish({});

	std::vector<FPlanElement> Elements;
	if (V.LeadLength > 0) Elements.push_back({0, V.LeadLength});
	Elements.push_back({HandSign(Hand) / V.Radius, Arc});
	if (V.DivergingLeg > 0) Elements.push_back({0, V.DivergingLeg});
	const FPlanElement Straight{0, V.ThroughLength};
	const auto Through = FPlanPath::Make({&Straight, 1});
	const auto Diverging = FPlanPath::Make(Elements);
	if (!Through || !Diverging)
	{
		Invalid(ECode::NonFinite, "Paths", 0); // overflow of finite values
		return Finish({});
	}
	return Finish(FTurnoutPlan{Hand, V.Gauge, *Through, *Diverging, Plane});
}

std::shared_ptr<const FTurnoutLayout> CompileTurnout(const FTurnoutPathValues& Values, ETurnoutHand Hand,
	const FInclinedPlane& Plane, const FTurnoutPartValues& Parts, const FTurnoutChecks& Checks, FTurnoutReport& Report)
{
	const auto Plan = MakeTurnoutPlan(Values, Hand, Plane, Report);
	if (Plan) return CompileTurnout(*Plan, Parts, Checks, Report);
	CheckPartScalars(Parts, Values.Gauge, Checks, Report);
	return nullptr;
}
}

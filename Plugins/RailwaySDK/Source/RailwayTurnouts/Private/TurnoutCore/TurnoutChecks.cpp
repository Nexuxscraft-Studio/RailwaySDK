#include "TurnoutChecks.h"
#include <algorithm>
#include <cmath>

namespace Railway::Turnouts
{
using EKind = ETurnoutIssueKind;
using ECode = ETurnoutIssueCode;

bool CheckPartScalars(const FTurnoutPartValues& P, double Gauge, const FTurnoutChecks& Checks, FTurnoutReport& Report)
{
	bool bOk = true;
	const auto Invalid = [&](ECode Code, const char* Field, double Value, double Limit = 0)
	{
		Report.Add(EKind::Invalid, Code, Field, Value, Limit);
		bOk = false;
	};
	const auto Finite = [&](const char* Field, double Value)
	{
		if (!std::isfinite(Value)) Invalid(ECode::NonFinite, Field, Value);
	};

	Finite("HeadWidth", P.HeadWidth);
	Finite("TipThickness", P.TipThickness);
	Finite("BladeLength", P.BladeLength);
	Finite("Throw", P.Throw);
	Finite("HeelLength", P.HeelLength);
	Finite("FrogFlangeway", P.FrogFlangeway);
	Finite("CheckFlangeway", P.CheckFlangeway);
	Finite("FrogBluntWidth", P.FrogBluntWidth);
	Finite("BladeTopDrop.Depth", P.BladeTopDrop.Depth);
	Finite("BladeTopDrop.Length", P.BladeTopDrop.Length);
	Finite("FrogPointDrop.Depth", P.FrogPointDrop.Depth);
	Finite("FrogPointDrop.Length", P.FrogPointDrop.Length);
	Finite("CheckRailRaise", P.CheckRailRaise);
	if (P.BladeFlangeway) Finite("BladeFlangeway", *P.BladeFlangeway);
	if (P.FlangewayDepth) Finite("FlangewayDepth", *P.FlangewayDepth);
	if (Checks.FootReach) Finite("FootReach", *Checks.FootReach);
	if (P.WingRail)
	{
		Finite("WingRail.LengthAfter", P.WingRail->LengthAfter);
		Finite("WingRail.FlareLength", P.WingRail->FlareLength);
		Finite("WingRail.FlareWidth", P.WingRail->FlareWidth);
	}
	const std::pair<const char*, const std::optional<FCheckRailValues>*> CheckRails[] = {
		{"CheckRailThrough", &P.CheckRailThrough}, {"CheckRailDiverging", &P.CheckRailDiverging}};
	for (const auto& [Field, Rail] : CheckRails)
		if (*Rail)
			for (double Value : {(*Rail)->LengthBefore, (*Rail)->LengthAfter, (*Rail)->FlareLength, (*Rail)->FlareWidth}) Finite(Field, Value);
	if (!bOk) return false;

	if (P.FrogFlangeway <= 0) Invalid(ECode::FlangewayInvalid, "FrogFlangeway", P.FrogFlangeway);
	if (P.CheckFlangeway <= 0) Invalid(ECode::FlangewayInvalid, "CheckFlangeway", P.CheckFlangeway);
	if (P.FrogFlangeway > 0 && P.CheckFlangeway > 0 && Gauge > 0 && P.FrogFlangeway + P.CheckFlangeway >= Gauge)
		Invalid(ECode::FlangewayInvalid, "FrogFlangeway + CheckFlangeway", P.FrogFlangeway + P.CheckFlangeway, Gauge);
	if (P.BladeFlangeway && *P.BladeFlangeway <= 0) Invalid(ECode::FlangewayInvalid, "BladeFlangeway", *P.BladeFlangeway);
	if (P.FlangewayDepth && *P.FlangewayDepth <= 0) Invalid(ECode::FlangewayInvalid, "FlangewayDepth", *P.FlangewayDepth);
	if (P.FrogBluntWidth <= 0) Invalid(ECode::FrogBluntInvalid, "FrogBluntWidth", P.FrogBluntWidth);

	if (!(P.TipThickness >= 0 && P.TipThickness < P.HeadWidth)) Invalid(ECode::BladeTipInvalid, "TipThickness", P.TipThickness, P.HeadWidth);
	else if (Checks.bForDisplay && P.TipThickness == 0) Invalid(ECode::BladeTipInvalid, "TipThickness", 0);
	const bool bZone = P.Heel == EHeelType::Flexible;
	if (P.BladeLength <= 0) Invalid(ECode::BladeTooShort, "BladeLength", P.BladeLength);
	else if (bZone && !(P.HeelLength > 0 && P.HeelLength <= P.BladeLength))
		Invalid(ECode::HeelZoneInvalid, "HeelLength", P.HeelLength, P.BladeLength);
	else if (P.Throw >= 2 * (P.BladeLength - (bZone ? P.HeelLength / 2 : 0)))
		Invalid(ECode::ThrowInvalid, "Throw", P.Throw, 2 * P.BladeLength); // no rotation reaches it
	if (P.Throw <= 0) Invalid(ECode::ThrowInvalid, "Throw", P.Throw);

	if (P.BladeTopDrop.Depth < 0 || P.BladeTopDrop.Length < 0 || (P.BladeLength > 0 && P.BladeTopDrop.Length > P.BladeLength))
		Invalid(ECode::DropInvalid, "BladeTopDrop", P.BladeTopDrop.Depth, P.BladeLength);
	if (P.FrogPointDrop.Depth < 0 || P.FrogPointDrop.Length < 0) Invalid(ECode::DropInvalid, "FrogPointDrop", P.FrogPointDrop.Depth);

	if (P.WingRail && (std::min)({P.WingRail->LengthAfter, P.WingRail->FlareLength, P.WingRail->FlareWidth}) < 0)
		Invalid(ECode::GuardRailInvalid, "WingRail", 0);
	for (const auto& [Field, Rail] : CheckRails)
		if (*Rail && (std::min)({(*Rail)->LengthBefore, (*Rail)->LengthAfter, (*Rail)->FlareLength, (*Rail)->FlareWidth}) < 0)
			Invalid(ECode::GuardRailInvalid, Field, 0);
	if (Checks.FootReach && *Checks.FootReach <= 0) Invalid(ECode::RailFeetAtPort, "FootReach", *Checks.FootReach);
	return bOk;
}

void CheckWheelset(const FTurnoutLayout& Layout, const std::optional<FWheelsetValues>& Wheelset, FTurnoutReport& Report)
{
	if (!Wheelset)
	{
		Report.Add(EKind::NotChecked, ECode::WheelsetNotGiven, "Wheelset");
		return;
	}
	const FWheelsetValues& W = *Wheelset;
	const auto Range = [](double Min, double Max) { return std::isfinite(Min) && std::isfinite(Max) && Min > 0 && Min <= Max; };
	if (!Range(W.BackToBackMin, W.BackToBackMax) || !Range(W.FlangeThicknessMin, W.FlangeThicknessMax)
		|| (W.FlangeHeight && !(std::isfinite(*W.FlangeHeight) && *W.FlangeHeight > 0)))
	{
		// The turnout itself is not wrong, but nothing about the wheelset has been shown.
		Report.Add(EKind::NotChecked, ECode::WheelsetInvalid, "Wheelset");
		return;
	}
	const FTurnoutPartValues& P = Layout.Parts;
	const auto Warn = [&](ECode Code, const char* Field, double Value, double Limit) { Report.Add(EKind::Warning, Code, Field, Value, Limit); };

	// From the widths of the flangeways. A check or wing rail that is not given has been reported as not checked before.
	const double Reach = W.BackToBackMax + W.FlangeThicknessMax;
	if (Reach > Layout.CheckGauge) Warn(ECode::NoseUnprotected, "CheckGauge", Reach, Layout.CheckGauge);
	if (W.BackToBackMin < Layout.GuardFaceWidth) Warn(ECode::WheelsetJams, "GuardFaceWidth", W.BackToBackMin, Layout.GuardFaceWidth);
	if (W.FlangeThicknessMax >= P.FrogFlangeway) Warn(ECode::FlangeDoesNotFit, "FrogFlangeway", W.FlangeThicknessMax, P.FrogFlangeway);
	if (W.FlangeThicknessMax >= P.CheckFlangeway) Warn(ECode::FlangeDoesNotFit, "CheckFlangeway", W.FlangeThicknessMax, P.CheckFlangeway);
	if (!W.FlangeHeight) Report.Add(EKind::NotChecked, ECode::CheckNotMade, "FlangeHeight");
	else if (!P.FlangewayDepth) Report.Add(EKind::NotChecked, ECode::CheckNotMade, "FlangewayDepth");
	else if (*W.FlangeHeight >= *P.FlangewayDepth) Warn(ECode::FlangeDoesNotFit, "FlangewayDepth", *W.FlangeHeight, *P.FlangewayDepth);

	const double Needed = Layout.Plan.Gauge - W.BackToBackMin - W.FlangeThicknessMin;
	for (const FBladeLayout& Blade : Layout.Blades)
		if (Blade.SmallestFlangeway <= Needed)
			Warn(ECode::OpenBladeTouched, Blade.Path == ETurnoutPath::Through ? "BladeThrough" : "BladeDiverging", Blade.SmallestFlangeway, Needed);
}
}

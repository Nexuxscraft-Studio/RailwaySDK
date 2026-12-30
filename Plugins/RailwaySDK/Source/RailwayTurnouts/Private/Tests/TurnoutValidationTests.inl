#pragma once

#include "TurnoutBladeTests.inl"

// Group E: every code of MATHEMATICS section 9 once, and a neighbour just beside the limit that passes.
namespace Railway::Turnouts::Tests
{
struct FInput
{
	FTurnoutPathValues V = PathsOf(K_Simple[0]);
	FTurnoutPartValues P = PartsOf(K_Simple[0]);
	FTurnoutChecks C;
	FInclinedPlane Plane;
};

inline void Expect(FReporter& Out, const std::string& Name, const std::string& Codes, void (*Change)(FInput&))
{
	FInput I;
	Change(I);
	FTurnoutReport Report;
	const auto L = Compile(I.V, I.P, ETurnoutHand::Right, I.C, &Report, I.Plane);
	Out.True(Name + ": expected [" + Codes + "], got [" + Findings(Report) + "]", Findings(Report) == Codes);
	Out.True(Name + ": layout only without errors", (L != nullptr) == !Report.HasErrors());
	// Same input, same report.
	FTurnoutReport Second;
	Compile(I.V, I.P, ETurnoutHand::Right, I.C, &Second, I.Plane);
	bool bSame = Second.Issues.size() == Report.Issues.size();
	for (std::size_t K = 0; bSame && K < Report.Issues.size(); ++K)
		bSame = Report.Issues[K].Code == Second.Issues[K].Code && Report.Issues[K].Field == Second.Issues[K].Field;
	Out.True(Name + ": repeatable", bSame);
}

// T-TO-V01
inline void SyntheticErrors(FReporter& Out)
{
	Expect(Out, "SYN-T1", "", [](FInput&) {});
	Expect(Out, "SYN-E1 G = 0", "GaugeInvalid", [](FInput& I) { I.V.Gauge = 0; });
	Expect(Out, "SYN-E2 R = 0.4", "RadiusInvalid", [](FInput& I) { I.V.Radius = 0.4; });
	Expect(Out, "SYN-E3 alpha = 0", "AngleInvalid", [](FInput& I) { I.V.Angle = 0; });
	Expect(Out, "SYN-E4 L0 = -1", "LegNegative", [](FInput& I) { I.V.LeadLength = -1; });
	Expect(Out, "SYN-E5 f_w = 0.97", "FlangewayInvalid", [](FInput& I) { I.P.FrogFlangeway = 0.97; });
	Expect(Out, "SYN-E6 T = 1.5", "DivergingEndsBeforeFrog", [](FInput& I) { I.V.DivergingLeg = 1.5; });
	Expect(Out, "SYN-E7 L_T = 15", "ThroughEndsBeforeFrog", [](FInput& I) { I.V.ThroughLength = 15; });
	Expect(Out, "SYN-E8 t = 0.07", "BladeTipInvalid", [](FInput& I) { I.P.TipThickness = 0.07; });
	Expect(Out, "SYN-E9 L_b = 2", "BladeTooShort", [](FInput& I) { I.P.BladeLength = 2; });
	Expect(Out, "SYN-E10 L_b = 14", "BladeReachesFrog", [](FInput& I) { I.P.BladeLength = 14; });
	Expect(Out, "SYN-E11 D = 0", "ThrowInvalid", [](FInput& I) { I.P.Throw = 0; });
}

inline FWheelsetValues Wheelset(double AMin, double AMax, double DMin, double DMax)
{
	return {AMin, AMax, DMin, DMax, std::nullopt};
}

// Shortest blade of SYN-T1 whose heel reaches the full head on both sides.
inline double LongerFullHead()
{
	const FSimpleReference& R = K_Simple[0];
	return (std::max)(R.FullThrough - R.TipX, R.FullDiverging - R.TipStation);
}

// T-TO-V02 and neighbours of the limits
inline void FurtherCodes(FReporter& Out)
{
	Expect(Out, "nothing set", "AngleInvalid,BladeTipInvalid,BladeTooShort,FlangewayInvalid,FrogBluntInvalid,GaugeInvalid,LegNegative,RadiusInvalid,ThroughEndsBeforeFrog,ThrowInvalid",
		[](FInput& I) { I.V = {}; I.P = {}; });
	Expect(Out, "R = G/2 above 1 m", "RadiusInvalid", [](FInput& I) { I.V.Gauge = 3; I.V.Radius = 1.5; });
	Expect(Out, "alpha = pi/2", "AngleInvalid", [](FInput& I) { I.V.Angle = Track::K_Pi / 2; });
	Expect(Out, "alpha just below pi/2", "", [](FInput& I) { I.V.Angle = Track::K_Pi / 2 - 1e-6; });
	Expect(Out, "negative angle", "AngleInvalid", [](FInput& I) { I.V.Angle = -0.12; });
	Expect(Out, "negative through length", "LegNegative", [](FInput& I) { I.V.ThroughLength = -20; });
	Expect(Out, "no straight in front of or behind the arc", "", [](FInput& I) { I.V.LeadLength = 0; I.V.DivergingLeg = 0; I.V.Angle = 0.3; });
	Expect(Out, "L0 = 0.0005", "ElementTooShort", [](FInput& I) { I.V.LeadLength = 0.0005; });
	Expect(Out, "L0 = 0.001", "", [](FInput& I) { I.V.LeadLength = 0.001; });
	Expect(Out, "arc of 0.5 mm", "ElementTooShort", [](FInput& I) { I.V.Angle = 5e-6; });
	Expect(Out, "alpha = 0.0005, long legs", "CrossingTooFlat", [](FInput& I) { I.V.Angle = 0.0005; I.V.ThroughLength = I.V.DivergingLeg = 2200; });
	Expect(Out, "alpha = 0.00101, long legs", "", [](FInput& I) { I.V.Angle = 0.00101; I.V.ThroughLength = I.V.DivergingLeg = 2200; I.P.BladeLength = 80; });
	Expect(Out, "L_T just behind the real point", "", [](FInput& I) { I.V.ThroughLength = K_Simple[0].FrogX + K_Simple[0].RealDistance + 1e-6; });
	Expect(Out, "L_T just before the real point", "ThroughEndsBeforeFrog", [](FInput& I) { I.V.ThroughLength = K_Simple[0].FrogX + K_Simple[0].RealDistance - 1e-6; });
	Expect(Out, "diverging just behind the real point", "", [](FInput& I) { I.V.DivergingLeg = K_Simple[0].RealStation - 13 + 1e-6; });
	Expect(Out, "diverging just before the real point", "DivergingEndsBeforeFrog", [](FInput& I) { I.V.DivergingLeg = K_Simple[0].RealStation - 13 - 1e-6; });
	Expect(Out, "both legs too short", "DivergingEndsBeforeFrog,ThroughEndsBeforeFrog", [](FInput& I) { I.V.DivergingLeg = 0.5; I.V.ThroughLength = 10; });
	Expect(Out, "b = 0", "FrogBluntInvalid", [](FInput& I) { I.P.FrogBluntWidth = 0; });
	Expect(Out, "b wider than the search", "FrogBluntInvalid", [](FInput& I) { I.P.FrogBluntWidth = 50; });
	Expect(Out, "f_w + f_c = G", "FlangewayInvalid", [](FInput& I) { I.P.FrogFlangeway = I.P.CheckFlangeway = 0.5; });
	Expect(Out, "negative check flangeway", "FlangewayInvalid", [](FInput& I) { I.P.CheckFlangeway = -0.04; });
	Expect(Out, "t = 0 for a mesh", "BladeTipInvalid", [](FInput& I) { I.P.TipThickness = 0; I.C.bForDisplay = true; });
	Expect(Out, "t = 0 for the geometry", "", [](FInput& I) { I.P.TipThickness = 0; });
	Expect(Out, "heel just before the full head", "BladeTooShort", [](FInput& I) { I.P.BladeLength = LongerFullHead() - 1e-6; });
	Expect(Out, "heel just behind the full head", "", [](FInput& I) { I.P.BladeLength = LongerFullHead() + 1e-6; });
	Expect(Out, "heel just before the throat", "", [](FInput& I) { I.P.BladeLength = K_Simple[0].KneeDivergingStation - K_Simple[0].TipStation - 1e-6; });
	Expect(Out, "heel just behind the throat", "BladeReachesFrog", [](FInput& I) { I.P.BladeLength = K_Simple[0].KneeDivergingStation - K_Simple[0].TipStation + 1e-6; });
	Expect(Out, "throw that no rotation reaches", "ThrowInvalid", [](FInput& I) { I.P.Throw = 10; });
	Expect(Out, "bending zone 0", "HeelZoneInvalid", [](FInput& I) { I.P.Heel = EHeelType::Flexible; I.P.HeelLength = 0; });
	Expect(Out, "bending zone longer than the blade", "HeelZoneInvalid", [](FInput& I) { I.P.Heel = EHeelType::Flexible; I.P.HeelLength = 5.001; });
	Expect(Out, "bending zone as long as the blade", "", [](FInput& I) { I.P.Heel = EHeelType::Flexible; I.P.HeelLength = 5; });
	Expect(Out, "drop -0.001", "DropInvalid", [](FInput& I) { I.P.BladeTopDrop = {-0.001, 1}; });
	Expect(Out, "drop longer than the blade", "DropInvalid", [](FInput& I) { I.P.BladeTopDrop = {0.001, 5.01}; });
	Expect(Out, "drop longer than the frog", "DropInvalid", [](FInput& I) { I.P.FrogPointDrop = {0.001, 5}; });
	Expect(Out, "required flangeway 0.050", "BladeGapSmall", [](FInput& I) { I.P.BladeFlangeway = 0.050; });
	Expect(Out, "required flangeway 0.046", "", [](FInput& I) { I.P.BladeFlangeway = 0.046; });
	Expect(Out, "required flangeway 0", "FlangewayInvalid", [](FInput& I) { I.P.BladeFlangeway = 0.0; });
	Expect(Out, "check rail ends at 15.40", "CheckRailTooShort", [](FInput& I) { I.P.CheckRailThrough = FCheckRailValues{0.6, 15.40 - K_Simple[0].FrogX, 0.2, 0.03}; });
	Expect(Out, "check rail starts too late", "CheckRailTooShort", [](FInput& I) { I.P.CheckRailDiverging = FCheckRailValues{0.3, 0.2, 0.2, 0.03}; });
	Expect(Out, "check rail covers the gap", "", [](FInput& I) { I.P.CheckRailThrough = I.P.CheckRailDiverging = FCheckRailValues{0.38, 0.09, 0.2, 0.03}; });
	Expect(Out, "check rail beyond the port", "GuardRailInvalid", [](FInput& I) { I.P.CheckRailThrough = FCheckRailValues{0.6, 4.6, 0.2, 0.03}; });
	Expect(Out, "negative length of the wing rail", "GuardRailInvalid", [](FInput& I) { I.P.WingRail = FWingRailValues{-0.1, 0.2, 0.03}; });
	Expect(Out, "wing rail beyond the port", "GuardRailInvalid", [](FInput& I) { I.P.WingRail = FWingRailValues{0.2, 9, 0.03}; });
	Expect(Out, "rail feet overlap, display", "RailFeetAtPort", [](FInput& I) { I.V.ThroughLength = 15.5; I.C.FootReach = 0.07; I.C.bForDisplay = true; });
	Expect(Out, "rail feet overlap, geometry only", "RailFeetAtPort", [](FInput& I) { I.V.ThroughLength = 15.5; I.C.FootReach = 0.07; });
	Expect(Out, "rail feet apart", "", [](FInput& I) { I.C.FootReach = 0.07; I.C.bForDisplay = true; });
	Expect(Out, "gradient without reference width", "GaugeInvalid", [](FInput& I) { I.Plane = {0, 0.04, 0}; });
	Expect(Out, "gradient", "", [](FInput& I) { I.Plane = {0, 0.04, 1.06}; });
	Expect(Out, "search stopped after 5 steps", "NotConverged", [](FInput& I) { I.C.MaxSearchSteps = 5; });

	// Closest valid and invalid values of the remaining limits.
	Expect(Out, "tiny gauge is no wrong gauge", "FlangewayInvalid", [](FInput& I) { I.V.Gauge = 1e-6; });
	Expect(Out, "reference width = gauge", "GaugeInvalid", [](FInput& I) { I.Plane = {0, 0.04, 1}; });
	Expect(Out, "reference width just above the gauge", "", [](FInput& I) { I.Plane = {0, 0.04, 1 + 1e-9}; });
	Expect(Out, "R just below 1 m", "RadiusInvalid", [](FInput& I) { I.V.Radius = 1 - 1e-9; I.V.DivergingLeg = 20; });
	Expect(Out, "R = 1 m", "", [](FInput& I) { I.V.Radius = 1; I.V.DivergingLeg = 20; });
	Expect(Out, "R just above G/2", "", [](FInput& I) { I.V.Gauge = 3; I.V.Radius = 1.5 + 1e-6; I.V.ThroughLength = I.V.DivergingLeg = 60; });
	Expect(Out, "R above G/2 by 1e-12, the blades use other rails", "", [](FInput& I) { I.V.Gauge = 3; I.V.Radius = 1.5 + 1e-12; I.V.ThroughLength = I.V.DivergingLeg = 60; });
	Expect(Out, "f_w + f_c just below G", "", [](FInput& I) { I.P.FrogFlangeway = 0.5; I.P.CheckFlangeway = 0.5 - 1e-9; });
	Expect(Out, "t = W", "BladeTipInvalid", [](FInput& I) { I.P.TipThickness = I.P.HeadWidth; });
	Expect(Out, "t just below W", "", [](FInput& I) { I.P.TipThickness = I.P.HeadWidth - 1e-9; });
	Expect(Out, "throw = 2 L_b", "ThrowInvalid", [](FInput& I) { I.P.Throw = 10; });
	Expect(Out, "throw just below 2 L_b", "", [](FInput& I) { I.P.Throw = 10 - 1e-9; });
	Expect(Out, "throw just above 0", "", [](FInput& I) { I.P.Throw = 1e-9; });
	Expect(Out, "drop as long as the blade", "", [](FInput& I) { I.P.BladeTopDrop = {0, 5}; });
	Expect(Out, "drop just longer than the blade", "DropInvalid", [](FInput& I) { I.P.BladeTopDrop = {0, 5 + 1e-9}; });
	Expect(Out, "check rail ends just before the port", "", [](FInput& I) { I.P.CheckRailThrough = FCheckRailValues{0.6, 20 - K_Simple[0].FrogX - 0.2 - 1e-9, 0.2, 0.03}; });
	Expect(Out, "check rail ends just behind the port", "GuardRailInvalid", [](FInput& I) { I.P.CheckRailThrough = FCheckRailValues{0.6, 20 - K_Simple[0].FrogX - 0.2 + 1e-9, 0.2, 0.03}; });
	// The inner rails run straight apart behind the frog of SYN-T1: distance (L_T - x_F) sin(alpha) at the port.
	Expect(Out, "rail feet just touch", "RailFeetAtPort", [](FInput& I) { I.V.ThroughLength = 15.5; I.C.FootReach = (15.5 - K_Simple[0].FrogX) * std::sin(0.12) / 2 + 1e-9; });
	Expect(Out, "rail feet just apart", "", [](FInput& I) { I.V.ThroughLength = 15.5; I.C.FootReach = (15.5 - K_Simple[0].FrogX) * std::sin(0.12) / 2 - 1e-9; });

	FTurnoutReport Ratio;
	Out.True("alpha = 0.12 with 1:8", !CheckRatio(0.12, 8, Ratio) && Findings(Ratio) == "RatioConflict");
	Ratio = {};
	Out.True("matching ratio", CheckRatio(K_Simple[2].Angle + 0.9e-9, 7, Ratio) && Ratio.Issues.empty());
	Out.True("ratio beside the limit", !CheckRatio(K_Simple[2].Angle + 1.1e-9, 7, Ratio));
	Ratio = {};
	Out.True("impossible ratio", !CheckRatio(0.12, 0, Ratio) && Findings(Ratio) == "AngleInvalid");
}

inline void NonFiniteFields(FReporter& Out)
{
	const double Bad[] = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
	const auto Check = [&](const FInput& I, int Field)
	{
		FTurnoutReport Report;
		const auto L = Compile(I.V, I.P, ETurnoutHand::Right, I.C, &Report, I.Plane);
		Out.True("not finite, field " + std::to_string(Field) + ": " + Findings(Report), !L && Findings(Report) == "NonFinite");
	};
	double FTurnoutPathValues::* const Paths[] = {&FTurnoutPathValues::Gauge, &FTurnoutPathValues::LeadLength, &FTurnoutPathValues::Radius,
		&FTurnoutPathValues::Angle, &FTurnoutPathValues::ThroughLength, &FTurnoutPathValues::DivergingLeg};
	double FTurnoutPartValues::* const Parts[] = {&FTurnoutPartValues::HeadWidth, &FTurnoutPartValues::TipThickness, &FTurnoutPartValues::BladeLength,
		&FTurnoutPartValues::Throw, &FTurnoutPartValues::HeelLength, &FTurnoutPartValues::FrogFlangeway, &FTurnoutPartValues::CheckFlangeway,
		&FTurnoutPartValues::FrogBluntWidth, &FTurnoutPartValues::CheckRailRaise};
	double FInclinedPlane::* const Planes[] = {&FInclinedPlane::Elevation, &FInclinedPlane::Grade, &FInclinedPlane::CantReferenceWidth};
	for (double Value : Bad)
	{
		int Field = 0;
		for (auto Member : Paths) { FInput I; I.V.*Member = Value; Check(I, Field++); }
		for (auto Member : Parts) { FInput I; I.P.*Member = Value; Check(I, Field++); }
		for (auto Member : Planes) { FInput I; I.Plane.*Member = Value; Check(I, Field++); }
		{ FInput I; I.P.BladeFlangeway = Value; Check(I, Field++); }
		{ FInput I; I.P.FlangewayDepth = Value; Check(I, Field++); }
		{ FInput I; I.P.BladeTopDrop.Depth = Value; Check(I, Field++); }
		{ FInput I; I.P.BladeTopDrop.Length = Value; Check(I, Field++); }
		{ FInput I; I.P.FrogPointDrop.Depth = Value; Check(I, Field++); }
		{ FInput I; I.P.FrogPointDrop.Length = Value; Check(I, Field++); }
		{ FInput I; I.P.WingRail = FWingRailValues{Value, 0.2, 0.03}; Check(I, Field++); }
		{ FInput I; I.P.CheckRailThrough = FCheckRailValues{0.6, Value, 0.2, 0.03}; Check(I, Field++); }
		{ FInput I; I.P.CheckRailDiverging = FCheckRailValues{0.6, 0.4, 0.2, Value}; Check(I, Field++); }
		{ FInput I; I.C.FootReach = Value; Check(I, Field++); }
	}
}

// Paths that cannot come from the three values, given directly.
inline void FreePaths(FReporter& Out)
{
	const auto Try = [&](const char* Name, const FPlanPath& Through, const FPlanPath& Diverging, const std::string& Codes, FTurnoutPartValues P = PartsOf(K_Simple[0]))
	{
		FTurnoutPlan Plan;
		Plan.Gauge = 1;
		Plan.Through = Through;
		Plan.Diverging = Diverging;
		FTurnoutReport Report;
		const auto L = CompileTurnout(Plan, P, {}, Report);
		Out.True(std::string(Name) + ": expected [" + Codes + "], got [" + Findings(Report) + "]", Findings(Report) == Codes && (L != nullptr) == Codes.empty());
		return L;
	};
	const FPlanPath Line = MakePath({{0, 60}});
	Try("SYN-M1, reverse curve", Line, MakePath({{0, 1}, {0.01, 12}, {-0.01, 24}, {0, 5}}), "FrogNotUnique");
	// The same curve, shorter: the second crossing lies outside of the turnout.
	Try("reverse curve without a second crossing", Line, MakePath({{0, 1}, {0.01, 12}, {-0.01, 14}}), "");
	// Turns away, comes back and ends parallel or beyond: the frog rails never meet, also with longer legs.
	Try("branch that ends parallel after 0.25 m", Line, MakePath({{0, 1}, {0.01, 5}, {-0.01, 5}, {0, 20}}), "NoCrossing");
	Try("branch that ends parallel after 1.44 m", Line, MakePath({{0, 1}, {0.01, 12}, {-0.01, 12}, {0, 20}}), "");
	// The branch comes back beside the blades: the flangeway would close behind the full head.
	FTurnoutPartValues Long = PartsOf(K_Simple[0]);
	const FPlanPath Back = MakePath({{0, 1}, {0.01, 5}, {-0.01, 12}, {0.01, 30}});
	for (const double Blade : {16.0, 32.2})
	{
		Long.BladeLength = Blade;
		Try("blade beside a reverse curve", MakePath({{0, 60}}), Back, "ElementNotSupported", Long);
	}
	// The same path with blades that end while it still turns away.
	Long.BladeLength = 5;
	Try("blade in front of the return", MakePath({{0, 60}}), Back, "", Long);
	// Starts within the tolerance of the start, but the tip lies in front of Toe.
	Long.TipThickness = 0;
	Try("tip in front of Toe", Line, MakePath({{0.01, 12}, {0, 8}}, {-5e-7, 0}), "PathsInvalid", Long);
	Try("tip at Toe", Line, MakePath({{0.01, 12}, {0, 8}}), "", Long);
	// Full head of the through blade in front of its tip.
	FTurnoutPartValues Thin = PartsOf(K_Simple[0]);
	Thin.HeadWidth = 0.00301;
	Thin.Throw = 0.03;
	const auto Knife = Try("head hardly thicker than the tip", Line, MakePath({{0, 1}, {0.01, 12}, {0, 8}}), "", Thin);
	if (Knife)
		for (const FBladeLayout& B : Knife->Blades)
		{
			Out.True("smallest flangeway on the blade", B.SmallestFlangewayStation >= B.TipStation);
			Out.Near("its width", Knife->BladeFreeWidth(B.Path, B.SmallestFlangewayStation, B.Path == ETurnoutPath::Through ? 1 : 0), B.SmallestFlangeway, 1e-15);
		}
	Try("curved through path", MakePath({{1.0 / 300, 30}}), MakePath({{0, 1}, {0.01, 30}}), "ThroughNotStraight");
	Try("no path", {}, Line, "PathsInvalid");
	Try("branch without an arc", Line, Line, "AngleInvalid");
	Try("branch to the other side", Line, MakePath({{0, 1}, {-0.01, 12}, {0, 8}}), "AngleInvalid");
	Try("start beside Toe", Line, MakePath({{0, 1}, {0.01, 12}, {0, 8}}, {0, 0.001}), "PathsInvalid");
	Try("radius below half the gauge", Line, MakePath({{0, 1}, {1 / 0.9, 0.5}, {0, 8}}), "RadiusInvalid");

	// A compound curve needs no other code. Its frog against circles calculated here.
	const auto L = Try("two arcs of different radius", Line, MakePath({{0, 1}, {0.005, 6}, {0.01, 20}}), "");
	if (L)
	{
		// Second centre: on the normal at the joint. The rail of radius 100.5 reaches y = 0.5.
		const double Turn = 0.03;
		const double Cx = 1 + 200 * std::sin(Turn) - 100 * std::sin(Turn), Cy = 200 * (1 - std::cos(Turn)) + 100 * std::cos(Turn);
		Out.Near("frog of a compound curve", L->Frog.Point.X, Cx + std::sqrt(100.5 * 100.5 - (Cy - 0.5) * (Cy - 0.5)), K_PlaceLimit);
	}
	// An arc divided into equal pieces is the same turnout.
	const auto Whole = Try("whole arc", MakePath({{0, 20}}), MakePath({{0, 1}, {0.01, 12}, {0, 8}}), "");
	const auto Divided = Try("divided arc", MakePath({{0, 7}, {0, 13}}), MakePath({{0, 0.4}, {0, 0.6}, {0.01, 3}, {0.01, 4.5}, {0.01, 4.5}, {0, 8}}), "");
	if (Whole && Divided)
	{
		Out.Near("divided: frog", Divided->Frog.Point.X, Whole->Frog.Point.X, K_PlaceLimit);
		for (std::size_t I = 0; I < 2; ++I)
		{
			Out.Near("divided: tip", Divided->Blades[I].TipStation, Whole->Blades[I].TipStation, K_PlaceLimit);
			Out.Near("divided: full head", Divided->Blades[I].FullHeadStation, Whole->Blades[I].FullHeadStation, K_PlaceLimit);
			Out.Near("divided: smallest flangeway", Divided->Blades[I].SmallestFlangeway, Whole->Blades[I].SmallestFlangeway, K_PlaceLimit);
		}
	}
}

inline void WheelsetChecks(FReporter& Out)
{
	const auto Report = [](std::optional<FWheelsetValues> W, double Throw = 0.1, std::optional<double> Depth = {})
	{
		FInput I;
		I.P.Throw = Throw;
		I.P.FlangewayDepth = Depth;
		I.C.Wheelset = W;
		FTurnoutReport R;
		Compile(I.V, I.P, ETurnoutHand::Right, I.C, &R);
		return R;
	};
	const auto Is = [&](const char* Name, const FTurnoutReport& R, const std::string& Codes)
		{ Out.True(std::string(Name) + ": expected [" + Codes + "], got [" + Findings(R) + "]", Findings(R) == Codes && !R.HasErrors()); };
	const auto NotChecked = [](const FTurnoutReport& R, ETurnoutIssueCode Code, const char* Field)
	{
		return std::any_of(R.Issues.begin(), R.Issues.end(), [&](const FTurnoutIssue& I) { return I.Kind == ETurnoutIssueKind::NotChecked && I.Code == Code && I.Field == Field; });
	};

	const FTurnoutReport None = Report({});
	Is("no wheelset", None, "");
	Out.True("no wheelset is reported as not checked", NotChecked(None, ETurnoutIssueCode::WheelsetNotGiven, "Wheelset"));
	for (const char* Field : {"BladeFlangeway", "FootReach", "CheckRailThrough", "CheckRailDiverging", "WingRail"})
		Out.True(std::string("not checked: ") + Field, NotChecked(None, ETurnoutIssueCode::CheckNotMade, Field));

	const FTurnoutReport Fits = Report(Wheelset(0.930, 0.932, 0.026, 0.027));
	Is("wheelset that fits", Fits, "");
	Out.True("a given wheelset is checked", !Fits.Has(ETurnoutIssueCode::WheelsetNotGiven));
	Out.True("height of the flange not given", NotChecked(Fits, ETurnoutIssueCode::CheckNotMade, "FlangeHeight"));
	Is("NoseUnprotected", Report(Wheelset(0.930, 0.935, 0.025, 0.028)), "NoseUnprotected");
	Is("WheelsetJams", Report(Wheelset(0.910, 0.932, 0.026, 0.027), 0.2), "WheelsetJams");
	Is("OpenBladeTouched", Report(Wheelset(0.920, 0.932, 0.020, 0.027)), "OpenBladeTouched");
	Is("FlangeDoesNotFit, width", Report(Wheelset(0.916, 0.918, 0.041, 0.041)), "FlangeDoesNotFit");

	// Both sides of every limit of SYN-T1: C = 0.96, S = 0.915, smallest flangeway from the reference.
	const double Gap = K_Simple[0].GapHingedDiverging;
	for (const double Side : {-1e-9, 1e-9})
	{
		const bool bAbove = Side > 0;
		Is("limit of the check gauge", Report(Wheelset(0.930, 0.932, 0.026, 0.028 + Side)), bAbove ? "NoseUnprotected" : "");
		Is("limit of the guard faces", Report(Wheelset(0.915 + Side, 0.918, 0.0395, 0.0395)), bAbove ? "" : "WheelsetJams");
		Is("limit of the open blade", Report(Wheelset(0.930, 0.932, 0.07 - Gap + Side, 0.027)), bAbove ? "" : "OpenBladeTouched");
		Is("limit of the check flangeway", Report(Wheelset(0.916, 0.918, 0.0395, 0.040 + Side)), bAbove ? "FlangeDoesNotFit" : "");
	}

	FWheelsetValues High = Wheelset(0.930, 0.932, 0.026, 0.027);
	High.FlangeHeight = 0.03;
	Is("flange as high as the flangeway is deep", Report(High, 0.1, 0.03), "FlangeDoesNotFit");
	Is("flange lower than the flangeway", Report(High, 0.1, 0.0301), "");
	Out.True("depth not given", NotChecked(Report(High), ETurnoutIssueCode::CheckNotMade, "FlangewayDepth"));

	// Contradictory values make no check and no success.
	for (const FWheelsetValues& W : {Wheelset(0.932, 0.930, 0.026, 0.027), Wheelset(0, 0, 0, 0), Wheelset(0.93, std::numeric_limits<double>::quiet_NaN(), 0.026, 0.027)})
	{
		const FTurnoutReport R = Report(W);
		Out.True("contradictory wheelset", NotChecked(R, ETurnoutIssueCode::WheelsetInvalid, "Wheelset") && Findings(R).empty());
	}
}
}

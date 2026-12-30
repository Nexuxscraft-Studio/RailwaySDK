#pragma once

#include "TurnoutGeometryTests.inl"

// Group B: general crossing search, frog, real point, knees, check rails.
namespace Railway::Turnouts::Tests
{
inline void FrogReference(FReporter& Out)
{
	for (const FSimpleReference& R : K_Simple)
		for (const ETurnoutHand Hand : {ETurnoutHand::Right, ETurnoutHand::Left})
		{
			const double Sign = HandSign(Hand);
			const std::string Name = std::string(R.Name) + (Sign > 0 ? " right " : " left ");
			const auto L = Compile(PathsOf(R), PartsOf(R), Hand);
			if (!L) { Out.True(Name, false); continue; }
			const FFrogLayout& F = L->Frog;
			Out.Near(Name + "x_F", F.Point.X, R.FrogX, K_PlaceLimit);
			Out.Near(Name + "y_F", F.Point.Y, Sign * R.Gauge / 2, K_PlaceLimit);
			Out.Near(Name + "theta_F", F.Angle, R.FrogAngle, K_SearchAngleLimit);
			Out.Near(Name + "frog ratio", F.Ratio * std::tan(R.FrogAngle), 1, 1e-10);
			Out.Near(Name + "s_F through", F.StationThrough, R.FrogX, K_PlaceLimit);
			Out.Near(Name + "s_F diverging", F.StationDiverging, R.FrogStation, K_PlaceLimit);
			Out.True(Name + "form", (F.Form == EFrogForm::Curved) == (R.Curved == 1));
			Out.True(Name + "frog angle and turnout angle", R.Curved == 1 ? F.Angle < L->TurnoutAngle - 0.001 : std::abs(F.Angle - L->TurnoutAngle) < K_SearchAngleLimit);
			Out.Near(Name + "r_b", F.RealPointDistance, R.RealDistance, K_PlaceLimit);
			Out.Near(Name + "real point, through", F.RealStationThrough, R.FrogX + R.RealDistance, K_PlaceLimit);
			Out.Near(Name + "real point, diverging", F.RealStationDiverging, R.RealStation, K_PlaceLimit);
			Out.Near(Name + "blunt width", Length(F.RealPointThrough - F.RealPointDiverging), R.Blunt, K_PlaceLimit);
			Out.Near(Name + "K_T", L->Knees[0].Station, R.KneeThroughX, K_PlaceLimit);
			Out.Near(Name + "K_T on diverging", L->Knees[0].FollowStation, R.KneeThroughFollow, K_PlaceLimit);
			Out.Near(Name + "K_D x", L->Knees[1].Point.X, R.KneeDivergingX, K_PlaceLimit);
			Out.Near(Name + "K_D on through", L->Knees[1].FollowStation, R.KneeDivergingX, K_PlaceLimit);
			Out.Near(Name + "K_D station", L->Knees[1].Station, R.KneeDivergingStation, K_PlaceLimit);
			Out.Near(Name + "K_D y", L->Knees[1].Point.Y, Sign * (R.Gauge / 2 - R.Wing), K_PlaceLimit);
			Out.Near(Name + "gap through", L->Gaps[0].Length(), R.FrogX + R.RealDistance - R.KneeThroughX, K_PlaceLimit);
			Out.Near(Name + "gap diverging", L->Gaps[1].Length(), R.RealStation - R.KneeDivergingStation, K_PlaceLimit);
			Out.Near(Name + "C", L->CheckGauge, R.Gauge - R.Check, K_PlaceLimit);
			Out.Near(Name + "S", L->GuardFaceWidth, R.Gauge - R.Check - R.Wing, K_PlaceLimit);
		}
}

// T-TO-M04
inline void FrogAtLimitAngle(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	for (const FLimitReference& Limit : K_Limits)
	{
		FTurnoutPathValues V = PathsOf(R);
		V.Angle = Limit.Angle;
		const auto L = Compile(V, PartsOf(R));
		if (!L) { Out.True(Limit.Name, false); continue; }
		Out.Near(std::string(Limit.Name) + " x_F", L->Frog.Point.X, Limit.FrogX, K_PlaceLimit);
		Out.Near(std::string(Limit.Name) + " theta_F", L->Frog.Angle, Limit.FrogAngle, K_SearchAngleLimit);
		Out.Near(std::string(Limit.Name) + " r_b", L->Frog.RealPointDistance, Limit.RealDistance, K_PlaceLimit);
		Out.True(std::string(Limit.Name) + " form", (L->Frog.Form == EFrogForm::Curved) == (Limit.Angle > K_LimitAngle));
	}
	// Exactly at the limit the frog lies on the joint of arc and straight. Both neighbours find it; it must count once.
	FTurnoutPathValues V = PathsOf(R);
	V.Angle = K_LimitAngle;
	const auto L = Compile(V, PartsOf(R));
	Out.True("frog on a joint", L != nullptr);
	if (L) Out.Near("x_F at the limit", L->Frog.Point.X, 1 + std::sqrt(200.0), K_PlaceLimit);
}

inline void CompareCrossing(FReporter& Out, const FCrossingReference& R, const FCrossingResult& Found, std::size_t Index, std::size_t Count)
{
	Out.True(std::string(R.Name) + " status and number", Found.Status == ECrossingStatus::Ok && Found.Crossings.size() == Count && Found.Touches.empty() && !Found.bCommonRail);
	if (Found.Crossings.size() <= Index) return;
	const FRailCrossing& C = Found.Crossings[Index];
	Out.Near(std::string(R.Name) + " x", C.Point.X, R.X, K_PlaceLimit);
	Out.Near(std::string(R.Name) + " y", C.Point.Y, R.Y, K_PlaceLimit);
	Out.Near(std::string(R.Name) + " angle", C.Angle, R.Angle, K_SearchAngleLimit);
}

// T-TO-M02
inline void CrossingsOtherTypes(FReporter& Out)
{
	const FPlanPath Right = MakePath({{0, 1}, {1.0 / 150, 150 * 0.09}, {0, 12}});
	const FPlanPath Left = MakePath({{0, 1}, {-1.0 / 150, 150 * 0.09}, {0, 12}});
	CompareCrossing(Out, K_Crossings[0], FindRailCrossings(Left, 0.5, Right, -0.5), 0, 1);
	CompareCrossing(Out, K_Crossings[1], FindRailCrossings(MakePath({{0, 1}, {1.0 / 300, 30}}), 0.5, MakePath({{0, 1}, {0.01, 30}}), -0.5), 0, 1);
	const FPlanPath A = MakePath({{0, 40}}, {-20, 0});
	const FPlanPath B = MakePath({{0, 40}}, {-20 * std::cos(0.2), -20 * std::sin(0.2)}, 0.2);
	const double Sides[4][2] = {{0.5, -0.5}, {-0.5, 0.5}, {0.5, 0.5}, {-0.5, -0.5}};
	for (std::size_t I = 0; I < 4; ++I) CompareCrossing(Out, K_Crossings[2 + I], FindRailCrossings(A, Sides[I][0], B, Sides[I][1]), 0, 1);
	const auto Reverse = FindRailCrossings(MakePath({{0, 60}}), 0.5, MakePath({{0, 1}, {0.01, 12}, {-0.01, 24}, {0, 5}}), -0.5);
	CompareCrossing(Out, K_Crossings[6], Reverse, 0, 2);
	CompareCrossing(Out, K_Crossings[7], Reverse, 1, 2);
}

// T-TO-M03
inline void CrossingsSpecial(FReporter& Out)
{
	const FPlanPath Line = MakePath({{0, 60}});
	// Parallel rails.
	auto Found = FindRailCrossings(Line, 0.5, MakePath({{0, 60}}, {0, 4}), -0.5);
	Out.True("parallel", Found.Status == ECrossingStatus::Ok && Found.Crossings.empty() && Found.Touches.empty() && !Found.bCommonRail);
	// Common rail in front of the blades. Its end is neither a crossing nor a contact.
	Found = FindRailCrossings(Line, -0.5, MakePath({{0, 1}, {0.01, 12}, {0, 8}}), -0.5);
	Out.True("common rail", Found.Status == ECrossingStatus::Ok && Found.bCommonRail && Found.Crossings.empty() && Found.Touches.empty());
	// A common rail ends where one element ends. The later contact on the same line stays, whichever path comes first.
	const FPlanPath Wave = MakePath({{0, 1}, {0.01, 5}, {-0.01, 10}, {0.01, 10}});
	for (const bool bSwap : {false, true})
	{
		Found = bSwap ? FindRailCrossings(Line, 0, Wave, 0) : FindRailCrossings(Wave, 0, Line, 0);
		Out.True("contact behind a common rail", Found.bCommonRail && Found.Crossings.empty() && Found.Touches.size() == 1);
		if (Found.Touches.size() == 1) Out.Near("its place", Found.Touches[0].Point.X, 1 + 400 * std::sin(0.05), 1e-6);
	}
	// The same on arcs: the common rail ends where the short arc ends, and that is no contact.
	const FPlanPath Short = MakePath({{0.01, 1}, {0, 20}}), LongArc = MakePath({{0.01, 24}});
	for (const bool bSwap : {false, true})
	{
		Found = bSwap ? FindRailCrossings(LongArc, 0, Short, 0) : FindRailCrossings(Short, 0, LongArc, 0);
		Out.True("common arc", Found.Status == ECrossingStatus::Ok && Found.bCommonRail && Found.Crossings.empty() && Found.Touches.empty());
	}
	// Beside the centre of an arc its offset rail shrinks to a point. Touching a line there is no common rail; closer than the
	// limit the rail is refused. The very short arc keeps the whole rail below the rounding of the search.
	for (const double Turning : {0.2, 1e-7})
		for (const double Ratio : {2e-6, 0.5e-6, 1e-12, 0x1p-53})
			for (const double FirstX : {-5.0, 0.0})
				for (const bool bSwap : {false, true})
				{
					const double Offset = 1 - Ratio;
					const FPlanPath Tiny = MakePath({{1, Turning}}), Through = MakePath({{0, 10}}, {FirstX, Offset});
					Found = bSwap ? FindRailCrossings(Tiny, Offset, Through, 0) : FindRailCrossings(Through, 0, Tiny, Offset);
					const bool bRefused = Ratio < 1e-6;
					Out.True("rail shrunk to a point, ratio " + std::to_string(Ratio * 1e6) + "e-6", !Found.bCommonRail && Found.Crossings.empty()
						&& Found.Status == (bRefused ? ECrossingStatus::IrregularOffset : ECrossingStatus::Ok) && Found.Touches.size() == (bRefused ? 0u : 1u));
				}
	// Common part in the middle of one long element.
	Found = FindRailCrossings(MakePath({{0, 5}}, {40, 0}), 0, Line, 0);
	Out.True("common rail inside a long element", Found.bCommonRail && Found.Crossings.empty() && Found.Touches.empty());
	// An arc whose rail touches a straight rail from below: centre (30, -100.5), rail radius 100.5, highest point y = 0.
	const double Turn = 0.2;
	const FPlanPath Arc = MakePath({{0.01, 40}}, {30 - 100 * std::sin(Turn), 0 + 99.5 - 100 * std::cos(Turn)}, -Turn);
	const double Top = 99.5 - 100 - 0.5; // offset -0.5 of the arc, seen in Y: the smallest value
	Found = FindRailCrossings(Line, Top, Arc, -0.5);
	Out.True("touching rails", Found.Status == ECrossingStatus::Ok && Found.Crossings.empty() && Found.Touches.size() == 1);
	if (!Found.Touches.empty()) Out.Near("place of contact", Found.Touches[0].Point.X, 30, 1e-6);
	// A little higher both roots exist, a little lower none.
	Found = FindRailCrossings(Line, Top + 1e-6, Arc, -0.5);
	Out.True("two roots close to a contact", Found.Crossings.size() == 2 && Found.Touches.empty());
	if (Found.Crossings.size() == 2)
		Out.Near("their distance", Found.Crossings[1].Point.X - Found.Crossings[0].Point.X, 2 * std::sqrt(1e-6 * (2 * 100.5 - 1e-6)), 1e-9);
	Found = FindRailCrossings(Line, Top - 1e-6, Arc, -0.5);
	Out.True("no root beside a contact", Found.Crossings.empty() && Found.Touches.empty());

	// A root exactly on joints of both paths, in four combinations of split elements.
	const FPlanPath Whole = MakePath({{0, 40}}, {-20 * std::cos(0.2), -20 * std::sin(0.2)}, 0.2);
	const FPlanPath Split = MakePath({{0, 20}, {0, 20}}, {-20 * std::cos(0.2), -20 * std::sin(0.2)}, 0.2);
	for (const FPlanPath& A : {MakePath({{0, 40}}, {-20, 0}), MakePath({{0, 20}, {0, 20}}, {-20, 0})})
		for (const FPlanPath& B : {Whole, Split})
		{
			Found = FindRailCrossings(A, 0, B, 0);
			Out.True("root on a joint counts once", Found.Status == ECrossingStatus::Ok && Found.Crossings.size() == 1);
			if (!Found.Crossings.empty()) Out.Near("root on a joint", Length(Found.Crossings[0].Point), 0, K_PlaceLimit);
		}

	// Every joint of finely divided arcs is a possible place to lose or double the frog.
	std::vector<FPlanElement> Pieces{{0, 1}};
	for (int I = 0; I < 200; ++I) Pieces.push_back({0.01, 0.1});
	Found = FindRailCrossings(Line, 0.5, MakePath(Pieces), -0.5);
	Out.True("divided arc", Found.Crossings.size() == 1);
	if (!Found.Crossings.empty()) Out.Near("frog on a divided arc", Found.Crossings[0].Point.X, 1 + std::sqrt(200.0), K_PlaceLimit);

	// Both ends too short: nothing is invented.
	Found = FindRailCrossings(MakePath({{0, 10}}), 0.5, MakePath({{0, 1}, {0.01, 12}, {0, 8}}), -0.5);
	Out.True("short path A", Found.Status == ECrossingStatus::Ok && Found.Crossings.empty());

	// Offset curve beyond the centre of its arc, and broken input.
	Out.True("irregular offset", FindRailCrossings(Line, 0, MakePath({{0.5, 2}}), 2).Status == ECrossingStatus::IrregularOffset);
	Out.True("irregular offset of A", FindRailCrossings(MakePath({{-0.5, 2}}), -2.5, Line, 0).Status == ECrossingStatus::IrregularOffset);
	Out.True("NaN", FindRailCrossings(Line, std::numeric_limits<double>::quiet_NaN(), Line, 0).Status == ECrossingStatus::InvalidInput);
	Out.True("empty path", FindRailCrossings(FPlanPath(), 0, Line, 0).Status == ECrossingStatus::InvalidInput);
	Out.True("limit of steps", FindRailCrossings(Line, 0.5, MakePath({{0, 1}, {0.01, 12}, {0, 8}}), -0.5, {5}).Status == ECrossingStatus::NotConverged);
	Out.True("full turn refused", !FPlanPath::Make(std::vector<FPlanElement>{{1, 6.3}}));
}

inline void Conditioning(FReporter& Out)
{
	const FPlanPath A = MakePath({{0, 20}});
	const FPlanPath B = MakePath({{0, 1}, {0.01, 12}, {0, 8}});
	const auto At = [&](double Shift) { return FindRailCrossings(A, 0.5 + Shift, B, -0.5).Crossings.at(0).StationB; };
	Out.Near("lateral error times 1/sin(theta)", (At(1e-6) - At(0)) / 1e-6, 1 / std::sin(0.12), 1e-6);
}

// T-TO-G04: closed formulas against the general search.
inline void ClosedAgainstSearch(FReporter& Out)
{
	double Place = 0, Angle = 0;
	int Built = 0, Curved = 0;
	for (const FSeededCase& C : SeededCases(1000))
	{
		const auto L = Compile(C.V, C.P);
		if (!L) continue;
		++Built;
		const double H = C.V.Gauge / 2;
		const auto Add = [&](double A, double B) { Place = (std::max)(Place, std::isfinite(A) ? std::abs(A - B) : 1); };
		Curved += C.Frog.Heading < C.V.Angle;
		Add(L->Frog.Point.X, C.Frog.X);
		Add(L->Frog.StationDiverging, C.Frog.Station);
		Angle = (std::max)(Angle, std::abs(L->Frog.Angle - C.Frog.Heading));
		Add(L->Knees[0].Station, ClosedRailAt(C.V, H - C.P.FrogFlangeway, H).X);
		Add(L->Knees[1].Station, ClosedRailAt(C.V, H, H - C.P.FrogFlangeway).Station);
		const FClosedPoint Tip = ClosedRailAt(C.V, H, C.P.TipThickness - H);
		Add(L->Blades[1].TipStation, Tip.Station);
		Add(L->Blades[0].TipStation, Tip.X);
		Add(L->Blades[1].FullHeadStation, ClosedRailAt(C.V, H, C.P.HeadWidth - H).Station);
		Add(ClosedDistanceThrough(C.V, L->Blades[0].FullHeadStation), C.P.HeadWidth);
		Add(L->Blades[1].HeelOffset, ClosedDistanceDiverging(C.V, L->Blades[1].HeelStation));
		Add(L->Blades[0].HeelOffset, ClosedDistanceThrough(C.V, L->Blades[0].HeelStation));
	}
	Out.Near("seeded turnouts built", Built, 1000, 0);
	Out.True("both forms of the frog occur", Curved > 100 && Curved < 900);
	Out.Near("largest difference of a place", Place, 0, K_PlaceLimit);
	Out.Near("largest difference of the frog angle", Angle, 0, K_SearchAngleLimit);
}

inline void GuardRails(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	FTurnoutPartValues P = PartsOf(R);
	P.WingRail = FWingRailValues{0.3, 0.2, 0.05};
	P.CheckRailThrough = P.CheckRailDiverging = FCheckRailValues{0.6, 0.4, 0.25, 0.05};
	FTurnoutReport Report;
	const auto L = Compile(PathsOf(R), P, ETurnoutHand::Right, {}, &Report);
	Out.True("no finding", L && Findings(Report).empty());
	if (!L) return;
	const FGuardRail& T = *L->CheckRails[0];
	const FGuardRail& D = *L->CheckRails[1];
	Out.True("paths", T.Path == ETurnoutPath::Through && D.Path == ETurnoutPath::Diverging);
	Out.Near("check rail beside the left rail of Through", T.FaceOffset, -0.46, 1e-15);
	Out.Near("check rail beside the right rail of Diverging", D.FaceOffset, 0.46, 1e-15);
	Out.Near("parallel start", T.ParallelStart, R.FrogX - 0.6, K_PlaceLimit);
	Out.Near("parallel end", D.ParallelEnd, R.FrogStation + 0.4, K_PlaceLimit);
	Out.Near("flare opens the flangeway", T.FaceAt(T.Start), -0.41, 1e-12);
	Out.Near("middle of the flare", D.FaceAt(D.End - 0.125), 0.435, 1e-12);
	Out.Near("parallel", T.FaceAt(R.FrogX), -0.46, 1e-15);
	Out.True("outside", std::isnan(T.FaceAt(T.Start - 0.01)) && std::isnan(T.FaceAt(T.End + 0.01)));

	// The check gauge as distance of two faces in space, at the frog, square to the straight frog leg of each path.
	const auto Across = [&](ETurnoutPath Path, double Station, double A, double B)
		{ return Length(L->PathOf(Path).OffsetPoint(Station, A) - L->PathOf(Path).OffsetPoint(Station, B)); };
	Out.Near("check gauge in space", Across(ETurnoutPath::Through, R.FrogX, 0.5, T.FaceOffset), L->CheckGauge, K_PlaceLimit);

	// A wing rail begins exactly at the knee and keeps the flangeway to the rail of the frog.
	for (std::size_t I = 0; I < 2; ++I)
	{
		const FGuardRail& W = *L->WingRails[I];
		const FPlanPath& Path = L->PathOf(W.Path);
		Out.Near("wing starts at the knee", Length(Path.OffsetPoint(W.Start, W.FaceOffset) - L->Knees[I].Point), 0, K_PlaceLimit);
		const double Frog = I == 0 ? -0.5 : 0.5; // left rail of Diverging, right rail of Through
		Out.Near("flangeway at the wing", std::abs(W.FaceOffset - Frog), 0.045, 1e-15);
		Out.Near("wing flare", std::abs(W.FaceAt(W.End) - Frog), 0.095, 1e-12);
	}
	// The free passage between both guard faces, on Through.
	Out.Near("S between the faces", L->WingRails[1]->FaceOffset - T.FaceOffset, L->GuardFaceWidth, 1e-15);

	// Rails of one side of a path join without gap or overlap, apart from the guidance gap.
	for (const ETurnoutPath Path : {ETurnoutPath::Through, ETurnoutPath::Diverging})
	{
		std::map<ERailPart, FRailRun> Runs;
		for (const FRailRun& Run : L->Rails)
			if (Run.Path == Path && Run.Part != ERailPart::StockRail && Run.Part != ERailPart::WingRail && Run.Part != ERailPart::CheckRail) Runs[Run.Part] = Run;
		Out.True("three guided parts", Runs.size() == 3);
		Out.Near("blade to closure rail", Runs[ERailPart::Blade].End, Runs[ERailPart::ClosureRail].Start, 0);
		Out.Near("gap to the frog", Runs[ERailPart::FrogRail].Start - Runs[ERailPart::ClosureRail].End, L->Gaps[static_cast<std::size_t>(Path)].Length(), 0);
		Out.Near("to the port", Runs[ERailPart::FrogRail].End, L->PathOf(Path).GetLength(), 0);
	}
	Out.Near("number of rail parts", static_cast<double>(L->Rails.size()), 12, 0);
}
}

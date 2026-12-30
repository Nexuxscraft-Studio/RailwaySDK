#pragma once

#include "TurnoutGeometryTests.inl"

// Group D: common inclined plane and its stored form in RailwayTrack.
namespace Railway::Turnouts::Tests
{
inline constexpr double K_E = 1.06; // synthetic reference width of SYN-T5

inline void SlopePorts(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	for (const ETurnoutHand Hand : {ETurnoutHand::Right, ETurnoutHand::Left})
		for (const double G : {0.04, 0.0, -0.04})
		{
			const double Sign = HandSign(Hand), Up = G / 0.04;
			FTurnoutReport Report;
			const auto L = Compile(PathsOf(R), PartsOf(R), Hand, {}, &Report, {0, G, K_E});
			const std::string Name = std::string(Sign > 0 ? "right" : "left") + (G > 0 ? " g+ " : G < 0 ? " g- " : " level ");
			Out.True(Name + "layout", L != nullptr);
			if (!L) continue;
			const auto& P = L->Ports[2];
			Out.Near(Name + "height", P.Position.Z, Up * K_SlopeHeight, K_PlaceLimit);
			Out.Near(Name + "grade", P.Grade, Up * K_SlopeGrade, K_ClosedAngleLimit);
			Out.Near(Name + "cant angle", P.CantAngle, Sign * Up * K_SlopeCantAngle, K_ClosedAngleLimit);
			Out.Near(Name + "cant", P.CantHeight, Sign * Up * K_SlopeCant, K_PlaceLimit);
			Out.Near(Name + "Through height", L->Ports[1].Position.Z, G * R.Through, K_PlaceLimit);
			Out.Near(Name + "Through cant", L->Ports[1].CantHeight, 0, 0);
			Out.True(Name + "information", Report.Has(ETurnoutIssueCode::AdverseCrossSlope) == (G < 0) && Findings(Report).empty());
			// Helps in the curve or adverse: the sign of the cant against the curvature.
			if (G != 0) Out.True(Name + "sign table", (P.CantHeight * L->Plan.Diverging.GetSegments()[1].Curvature > 0) == (G > 0));
		}
	const auto High = Compile(PathsOf(R), PartsOf(R), ETurnoutHand::Right, {}, nullptr, {812.5, 0.04, K_E});
	Out.Near("elevation of Toe", High->Ports[0].Position.Z, 812.5, 0);
	Out.Near("elevation of Diverging", High->Ports[2].Position.Z, 812.5 + K_SlopeHeight, K_PlaceLimit);
}

// Both rails of both paths in one plane, checked with the frame of RailwayTrack and the vector normal of the plane.
inline void CommonPlane(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	for (const ETurnoutHand Hand : {ETurnoutHand::Right, ETurnoutHand::Left})
		for (const double G : {0.04, -0.04, 0.12})
		{
			const FInclinedPlane Plane{5, G, K_E};
			const auto L = Compile(PathsOf(R), PartsOf(R), Hand, {}, nullptr, Plane);
			if (!L) { Out.True("layout", false); continue; }
			const Track::FTrackVec3 Normal = Normalize(Track::FTrackVec3{-G, 0, 1});
			double Worst = 0, Tilt = 0;
			for (const FPlanPath* Path : {&L->Plan.Through, &L->Plan.Diverging})
				for (int I = 0; I <= 2000; ++I)
				{
					const FPlanPose P = Path->Evaluate(Path->GetLength() * I / 2000);
					const auto Basis = Track::MakeTrackBasis(P.Heading, std::atan(Plane.GradeAt(P.Heading)), Plane.CantAngleAt(P.Heading));
					const Track::FTrackVec3 Centre{P.Position.X, P.Position.Y, Plane.HeightAt(P.Position.X)};
					for (double Side : {-0.5, 0.5})
						Worst = (std::max)(Worst, std::abs(Dot(Centre + Basis.R * (Side * K_E) - Track::FTrackVec3{0, 0, 5}, Normal)));
					Tilt = (std::max)(Tilt, Length(Basis.U - Normal));
				}
			Out.Near("running surfaces off the plane", Worst, 0, K_PlaceLimit);
			Out.Near("track normal against plane normal", Tilt, 0, K_ClosedAngleLimit);
		}
}

struct FStoredErrors { double Height = 0, Grade = 0, Cant = 0, Plane = 0; };

inline FStoredErrors MeasureStored(const Track::FTrackAlignment& A, const FTurnoutPlan& Plan, const FTurnoutPlacement& Place)
{
	// Exact values from closed formulas of MATHEMATICS section 8.1, written for the turnout frame.
	FStoredErrors E;
	const double G = Plan.Plane.Grade, Norm = std::hypot(1.0, G), Total = Plan.Diverging.GetLength();
	const double C = std::cos(Place.Heading), S = std::sin(Place.Heading);
	for (int I = 0; I <= 20000; ++I)
	{
		const Track::FStation Station(Total * I / 20000);
		const auto Frame = A.EvaluateTrackFrame(Station, Track::ETrackSide::After, Track::EOutOfRangePolicy::Clamp).Value;
		const double Psi = Track::WrapAngle(Frame.Heading - Place.Heading);
		const auto Along = [&](Track::FTrackVec3 P) { return (P.X - Place.Position.X) * C + (P.Y - Place.Position.Y) * S; };
		E.Height = (std::max)(E.Height, std::abs(Frame.ReferencePoint.Z - Plan.Plane.Elevation - G * Along(Frame.ReferencePoint)));
		E.Grade = (std::max)(E.Grade, std::abs(Frame.Grade - G * std::cos(Psi)));
		E.Cant = (std::max)(E.Cant, std::abs(Frame.Cant.Height - K_E * G * std::sin(Psi) / Norm));
		for (const auto Side : {Track::ERailSide::Left, Track::ERailSide::Right})
		{
			const auto Rail = A.EvaluateRail(Station, Side, Track::ERailReference::RunningSurface, Track::EOutOfRangePolicy::Clamp).Value;
			E.Plane = (std::max)(E.Plane, std::abs(Rail.Z - Plan.Plane.Elevation - G * Along(Rail)) / Norm);
		}
	}
	return E;
}

inline std::string TrackFindings(const Track::FTrackBuildReport& Report)
{
	std::set<int> Codes;
	for (const auto& I : Report.Issues) Codes.insert(static_cast<int>(I.Code));
	std::string Text;
	for (int Code : Codes) Text += std::to_string(Code) + " ";
	return Text;
}

// T-TO-M08 and M09 in one: the table of MATHEMATICS section 11.4 with the real builder of RailwayTrack.
inline void StoredTable(FReporter& Out)
{
	struct FRow { int N; double Height, HeightBound, Grade, Cant, CantBound, Plane; };
	constexpr FRow Rows[] = {
		{1, 2.14e-05, 7.20e-05, 2.40e-05, 4.69e-06, 9.13e-06, 2.35e-05}, {2, 2.68e-06, 9.00e-06, 6.01e-06, 1.72e-06, 2.28e-06, 3.47e-06},
		{3, 8.04e-07, 2.67e-06, 2.69e-06, 8.47e-07, 1.01e-06, 1.19e-06}, {4, 3.46e-07, 1.12e-06, 1.53e-06, 5.00e-07, 5.71e-07, 5.73e-07},
		{5, 1.82e-07, 5.76e-07, 9.95e-07, 3.29e-07, 3.65e-07, 3.31e-07}, {8, 4.93e-08, 1.41e-07, 4.17e-07, 1.34e-07, 1.43e-07, 1.10e-07}};
	FTurnoutReport Report;
	const auto Plan = MakeTurnoutPlan(PathsOf(K_Simple[0]), ETurnoutHand::Right, {0, 0.04, K_E}, Report);
	Out.True("plan", Plan.has_value());
	if (!Plan) return;
	Out.Near("spans for 1e-6 m", RequiredSpans(0.12, 100, 0.12, Plan->Plane), 5, 0);
	for (const FRow& Row : Rows)
	{
		FTurnoutPlacement Place;
		Place.SpansPerArc = Row.N;
		const auto Stored = MakeAlignments(*Plan, Place, Ids(), Report);
		Out.True("stored form", Stored.has_value());
		if (!Stored) continue;
		Track::FTrackBuildReport Build;
		const auto A = Track::FTrackAlignmentBuilder::Build(Stored->Diverging, {}, Build);
		const std::string Name = "N=" + std::to_string(Row.N) + " ";
		Out.True(Name + "built without a finding", A && Build.Issues.empty());
		if (!A) continue;
		Out.Near(Name + "profile points", static_cast<double>(Stored->Diverging.Profile.size()), 2 + 2 * Row.N, 0);
		const FStoredErrors E = MeasureStored(*A, *Plan, Place);
		// 1 % of the table; its three digits add up to half of the last one.
		Out.Near(Name + "height error", E.Height, Row.Height, 0.01 * Row.Height);
		Out.Near(Name + "grade error", E.Grade, Row.Grade, 0.01 * Row.Grade);
		Out.Near(Name + "cant error", E.Cant, Row.Cant, 0.01 * Row.Cant);
		Out.Near(Name + "rail off the plane", E.Plane, Row.Plane, 0.01 * Row.Plane);
		const double Shorter = 0.04 * 0.12 * (12.0 / Row.N) / 200 * 0.002 / 8;
		Out.True(Name + "bounds", E.Height <= Row.HeightBound + Shorter && E.Cant <= Row.CantBound);
	}
}

inline void StoredInRoute(FReporter& Out)
{
	for (const ETurnoutHand Hand : {ETurnoutHand::Right, ETurnoutHand::Left})
		for (const double G : {0.04, -0.04})
			for (const int N : {0, 8})
				for (const bool bFar : {false, true})
				{
					FTurnoutReport Report;
					const auto Plan = MakeTurnoutPlan(PathsOf(K_Simple[0]), Hand, {bFar ? 812.0 : 0.0, G, K_E}, Report);
					if (!Plan) { Out.True("plan", false); continue; }
					FTurnoutPlacement Place;
					Place.SpansPerArc = N;
					if (bFar) { Place.Position = {1e5, 1e5}; Place.Heading = 2.1; }
					const auto Stored = MakeAlignments(*Plan, Place, Ids(), Report);
					if (!Stored) { Out.True("stored form", false); continue; }
					Track::FTrackBuildReport BuildT, BuildD;
					const auto T = Track::FTrackAlignmentBuilder::Build(Stored->Through, {}, BuildT);
					const auto D = Track::FTrackAlignmentBuilder::Build(Stored->Diverging, {}, BuildD);
					Out.True("both paths built", T && D && BuildT.Issues.empty());
					if (!T || !D) continue;
					const bool bOnlyExpected = std::all_of(BuildD.Issues.begin(), BuildD.Issues.end(), [](const auto& I)
						{ return I.Code == Track::ETrackIssueCode::CantSignMismatch && I.Severity == Track::ETrackIssueSeverity::Warning; });
					Out.True("only the expected CantSignMismatch", G > 0 ? BuildD.Issues.empty() : !BuildD.Issues.empty() && bOnlyExpected);
					const FStoredErrors E = MeasureStored(*D, *Plan, Place);
					Out.Near("height off the plane", E.Height, 0, K_PlaneTolerance);
					Out.Near("cant off the plane", E.Cant, 0, K_PlaneTolerance);
					Out.Near("rails off the plane", E.Plane, 0, K_PlaneTolerance);

					// Exact at the port, and the layout continues in the route without a step.
					const auto End = D->EvaluateTrackFrame(Track::FStation(D->GetHorizontalLength())).Value;
					FTurnoutPartValues Parts = PartsOf(K_Simple[0]);
					FTurnoutReport Second;
					const auto L = CompileTurnout(*Plan, Parts, {}, Second);
					if (!L) { Out.True("layout", false); continue; }
					const auto& Port = L->Ports[2];
					const double C = std::cos(Place.Heading), S = std::sin(Place.Heading);
					const Track::FTrackVec3 InRoute{Place.Position.X + C * Port.Position.X - S * Port.Position.Y,
						Place.Position.Y + S * Port.Position.X + C * Port.Position.Y, Port.Position.Z};
					const double Rounding = bFar ? 1e-9 : K_PlaceLimit;
					Out.Near("port in the route", Length(InRoute - End.Origin), 0, Rounding);
					Out.Near("grade at the port", End.Grade, Port.Grade, bFar ? 1e-10 : 1e-12);
					Out.Near("cant at the port", End.Cant.Height, Port.CantHeight, 1e-15);
					Out.Near("heading at the port", Track::WrapAngle(End.Heading - Place.Heading - Port.Heading), 0, 1e-12);
					// Same stations at element borders, bit by bit: meshes need equal or clearly separate places.
					for (std::int32_t I = 0; I < D->GetElementCount(); ++I)
						Out.Near("station of an element border", D->GetElement(I).Value.StartStation.Value, Plan->Diverging.GetSegments()[static_cast<std::size_t>(I)].Station, 0);
				}
}

// T-TO-G02: sixteen headings, 100 km away. Values of the layout come from the turnout frame and stay equal.
inline void RigidMotion(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	const auto L = Compile(PathsOf(R), PartsOf(R));
	if (!L) { Out.True("layout", false); return; }
	double Worst = 0, Read = 0;
	FTurnoutReport Report;
	for (int I = 0; I < 16; ++I)
	{
		FTurnoutPlacement Place{{1e5, -1e5}, I * Track::K_Pi / 8 - 3, 0};
		FTurnoutPlan Plan = L->Plan;
		Plan.Plane = {0, 0.02, K_E};
		const auto Stored = MakeAlignments(Plan, Place, Ids(), Report);
		if (!Stored) { Out.True("stored form", false); continue; }
		Track::FTrackBuildReport Build;
		const auto T = Track::FTrackAlignmentBuilder::Build(Stored->Through, {}, Build);
		const auto D = Track::FTrackAlignmentBuilder::Build(Stored->Diverging, {}, Build);
		// The frog from both paths in the route: plan points, so without the cant of the frame.
		const auto Beside = [](const Track::FTrackAlignment& A, double Station, double Offset)
		{
			const auto P = A.EvaluatePlanPosition(Track::FStation(Station)).Value;
			const double H = A.EvaluateHeading(Track::FStation(Station)).Value;
			return P + Track::FTrackVec2{-std::sin(H), std::cos(H)} * Offset;
		};
		Worst = (std::max)(Worst, Length(Beside(*T, L->Frog.StationThrough, 0.5) - Beside(*D, L->Frog.StationDiverging, -0.5)));
		const auto Back = ReadAlignments(*Stored, Report);
		if (!Back) { Out.True("read back", false); continue; }
		const auto Again = CompileTurnout(*Back, L->Parts, {}, Report);
		if (!Again) { Out.True("layout again", false); continue; }
		Read = (std::max)(Read, std::abs(Again->Frog.Point.X - L->Frog.Point.X) + std::abs(Again->Blades[1].SmallestFlangeway - L->Blades[1].SmallestFlangeway));
	}
	Out.Near("frog of both paths in the route", Worst, 0, 1e-9);
	Out.Near("layout from the stored paths", Read, 0, 0);
}

inline void ReadStoredPaths(FReporter& Out)
{
	const auto Make = [](double Grade)
	{
		FTurnoutReport Report;
		const auto Plan = MakeTurnoutPlan(PathsOf(K_Simple[0]), ETurnoutHand::Left, {10, Grade, K_E}, Report);
		FTurnoutPlan Deep = *Plan;
		Deep.GaugeMeasurementDepth = 0.014;
		return *MakeAlignments(Deep, {{100, 200}, 0.7, 0}, Ids(), Report);
	};
	const auto Read = [&](const char* Name, FTurnoutAlignments Stored, const std::string& Expected, bool bUnsupported = false)
	{
		FTurnoutReport Report;
		const auto Plan = ReadAlignments(Stored, Report);
		Out.True(std::string(Name) + " -> " + Findings(Report), Findings(Report) == Expected && Plan.has_value() == Expected.empty());
		for (const auto& I : Report.Issues) Out.True("kind", (I.Kind == ETurnoutIssueKind::Unsupported) == bUnsupported);
		return Plan;
	};
	const auto Good = Read("valid", Make(0.04), "");
	if (Good)
	{
		Out.True("hand from the curvature", Good->Hand == ETurnoutHand::Left);
		Out.Near("grade", Good->Plane.Grade, 0.04, 1e-14);
		Out.Near("gauge", Good->Gauge, 1, 0);
		Out.Near("measuring depth", Good->GaugeMeasurementDepth, 0.014, 0);
	}

	auto S = Make(0.04);
	S.Through.Horizontal[0].Type = Track::EHorizontalElementType::Arc;
	S.Through.Horizontal[0].StartCurvature = S.Through.Horizontal[0].EndCurvature = 1.0 / 300;
	Read("curved through path", S, "ThroughNotStraight", true);
	S = Make(0);
	for (auto& P : S.Through.Cant) P.Cant = 0.01;
	Read("canted through path", S, "ThroughCanted", true);
	for (auto& P : S.Through.Cant) P.Cant = 0.9e-6;
	Read("cant within the tolerance", S, "");
	S = Make(0);
	S.Through.Profile = {{0, 10, 0}, {10, 10, 4}, {20, 10.1, 0}};
	Read("vertical curve in the through path", S, "ThroughVerticalCurve", true);
	S = Make(0.04);
	S.Diverging.Horizontal[1].Type = Track::EHorizontalElementType::Clothoid;
	S.Diverging.Horizontal[1].StartCurvature = 0;
	Read("clothoid", S, "ElementNotSupported", true);
	S = Make(0.04);
	S.Diverging.CantPivot = Track::ECantPivot::LowRail;
	Read("pivot at the low rail with cant", S, "PivotUnsupported", true);
	S = Make(0);
	S.Diverging.CantPivot = S.Through.CantPivot = Track::ECantPivot::LowRail;
	Read("pivot at the low rail without cant", S, "");
	S = Make(0.04);
	S.Diverging.Profile.back().Elevation += 1e-5;
	Read("height at the port + 1e-5", S, "PlaneMismatch");
	S = Make(0.04);
	S.Diverging.Profile.back().Elevation += 5e-7;
	Read("height at the port + 5e-7", S, "");
	S = Make(0.04);
	S.Diverging.Cant.back().Cant += 1e-5;
	Read("cant at the port + 1e-5", S, "PlaneMismatch");
	S = Make(0);
	S.Diverging.GaugeParams.Gauge = 1.001;
	Read("different gauges", S, "PathsInvalid");
	S = Make(0);
	S.Diverging.GaugeParams.GaugeMeasurementDepth = 0.010;
	Read("different measuring depths", S, "PathsInvalid");
	S = Make(0);
	S.Diverging.StartPosition.X += 1e-5;
	Read("different start", S, "PathsInvalid");
	S = Make(0);
	S.Diverging.bDeriveStartPoses = false;
	Read("own start poses", S, "PathsInvalid");
	S = Make(0);
	S.Diverging.Horizontal.clear();
	Read("path without elements", S, "PathsInvalid");
	// The builder refuses these before their first point is read.
	for (const std::size_t Points : {0u, 1u})
		for (const int Which : {1, 2, 3})
		{
			S = Make(0);
			if (Which & 1) S.Through.Profile.resize(Points);
			if (Which & 2) S.Diverging.Profile.resize(Points);
			Read("profile without enough points", S, "PathsInvalid");
			S = Make(0.04);
			if (Which & 1) S.Through.Cant.resize(Points);
			if (Which & 2) S.Diverging.Cant.resize(Points);
			Read("cant without enough points", S, "PathsInvalid");
		}
	Read("empty description", {}, "PathsInvalid");
	S = Make(0);
	S.Diverging.Horizontal.clear();
	FTurnoutReport Broken;
	FTurnoutPathReports Causes;
	Out.True("cause of the builder is handed on", !ReadAlignments(S, Broken, &Causes) && !Causes.Diverging.Issues.empty() && Causes.Through.Issues.empty());

	// Rules of the user belong to the builder of RailwayTrack, not to the turnout. It reports them for both paths.
	Track::FTrackValidationPolicy Rules;
	Rules.MinRadius = 150;
	Rules.MaxGrade = 0.03;
	Rules.MaxCant = 0.004;
	Track::FTrackBuildReport Build;
	S = Make(0.04);
	Out.True("rules only warn", Track::FTrackAlignmentBuilder::Build(S.Diverging, Rules, Build) != nullptr);
	for (const auto Code : {Track::ETrackIssueCode::RadiusBelowRule, Track::ETrackIssueCode::GradeAboveRule, Track::ETrackIssueCode::CantAboveRule})
		Out.True("rule reported", std::any_of(Build.Issues.begin(), Build.Issues.end(), [&](const auto& I) { return I.Code == Code; }));

	// Refused instead of stored wrongly.
	FTurnoutReport Report;
	const auto Plan = MakeTurnoutPlan(PathsOf(K_Simple[0]), ETurnoutHand::Right, {0, 0.04, K_E}, Report);
	Out.Near("spans decided by the cant", RequiredSpans(1.2, 10, 1.2, Plan->Plane), 85, 0);
	const auto Refuses = [&](const char* Name, const FTurnoutPlan& P, const FTurnoutPlacement& Place, const std::string& Code, bool bIds = true)
	{
		FTurnoutReport Reason;
		const auto Stored = bIds ? MakeAlignments(P, Place, Ids(), Reason) : MakeAlignments(P, Place, nullptr, Reason);
		Out.True(std::string(Name) + " -> " + Findings(Reason), Findings(Reason) == Code && Stored.has_value() == Code.empty());
	};
	Refuses("valid", *Plan, {}, "");
	Refuses("no identifiers", *Plan, {}, "PathsInvalid", false);
	Refuses("spans of 24.0 mm", *Plan, {{}, 0, 500}, "");
	Refuses("spans of 23.95 mm", *Plan, {{}, 0, 501}, "ElementTooShort");
	Refuses("negative number of spans", *Plan, {{}, 0, -1}, "PathsInvalid");
	Refuses("place not finite", *Plan, {{0, std::numeric_limits<double>::infinity()}, 0, 0}, "NonFinite");
	Refuses("heading not finite", *Plan, {{}, std::numeric_limits<double>::quiet_NaN(), 0}, "NonFinite");
	Refuses("empty plan", {}, {}, "PathsInvalid");
	auto Changed = *Plan;
	Changed.Plane = {0, 0, 0};
	Refuses("no reference width, level", Changed, {}, "GaugeInvalid");
	const FTurnoutPathValues Vast{1, 1, 1e24, 0.5, 1e24, 1};
	FTurnoutReport VastReport;
	const auto VastPlan = MakeTurnoutPlan(Vast, ETurnoutHand::Right, {0, 0.04, K_E}, VastReport);
	Out.True("vast plan", VastPlan.has_value());
	if (VastPlan) Refuses("absurd number of spans", *VastPlan, {}, "ElementTooShort");
	Changed = *Plan;
	Changed.GaugeMeasurementDepth = -0.001;
	Refuses("negative measuring depth", Changed, {}, "GaugeInvalid");

	// Too few spans leave the plane; the reader says so.
	const auto Coarse = MakeAlignments(*Plan, {{}, 0, 1}, Ids(), Report);
	Report = {};
	Out.True("one span is refused when read", Coarse && !ReadAlignments(*Coarse, Report) && Findings(Report) == "PlaneMismatch");
}
}

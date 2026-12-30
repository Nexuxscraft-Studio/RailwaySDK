#pragma once

#include "TurnoutGeometryTests.inl"

// Group C: blades.
namespace Railway::Turnouts::Tests
{
inline FTurnoutPartValues WithZone(FTurnoutPartValues P, double Ratio)
{
	P.Heel = Ratio > 0 ? EHeelType::Flexible : EHeelType::Pivoted;
	P.HeelLength = Ratio * P.BladeLength;
	return P;
}

// T-TO-M05 and the closed values of M07
inline void BladeReference(FReporter& Out)
{
	for (const FSimpleReference& R : K_Simple)
		for (const ETurnoutHand Hand : {ETurnoutHand::Right, ETurnoutHand::Left})
			for (const double Zone : {0.0, 0.3})
			{
				const std::string Name = std::string(R.Name) + (Hand == ETurnoutHand::Right ? " right " : " left ") + (Zone > 0 ? "zone " : "hinged ");
				const auto L = Compile(PathsOf(R), WithZone(PartsOf(R), Zone), Hand);
				if (!L) { Out.True(Name, false); continue; }
				const FBladeLayout& T = L->Blades[0];
				const FBladeLayout& D = L->Blades[1];
				if (Zone == 0)
				{
					Out.Near(Name + "tip x", D.TipPoint.X, R.TipX, K_PlaceLimit);
					Out.Near(Name + "tip, through", T.TipStation, R.TipX, K_PlaceLimit);
					Out.Near(Name + "tip, diverging", D.TipStation, R.TipStation, K_PlaceLimit);
					Out.Near(Name + "tip offset, diverging", D.TipOffset, R.Tip, K_PlaceLimit);
					Out.Near(Name + "tip offset, through", T.TipOffset, R.TipOffsetThrough, K_PlaceLimit);
					Out.Near(Name + "full head, diverging", D.FullHeadStation, R.FullDiverging, K_PlaceLimit);
					Out.Near(Name + "full head, through", T.FullHeadStation, R.FullThrough, K_PlaceLimit);
					Out.Near(Name + "heel, diverging", D.HeelStation, R.TipStation + R.Blade, K_PlaceLimit);
					Out.Near(Name + "heel, through", T.HeelStation, R.TipX + R.Blade, K_PlaceLimit);
					Out.Near(Name + "heel offset, diverging", D.HeelOffset, R.HeelDiverging, K_PlaceLimit);
					Out.Near(Name + "heel offset, through", T.HeelOffset, R.HeelThrough, K_PlaceLimit);
				}
				Out.Near(Name + "smallest flangeway, diverging", D.SmallestFlangeway, Zone > 0 ? R.GapZoneDiverging : R.GapHingedDiverging, K_PlaceLimit);
				Out.Near(Name + "smallest flangeway, through", T.SmallestFlangeway, Zone > 0 ? R.GapZoneThrough : R.GapHingedThrough, K_PlaceLimit);
				Out.Near(Name + "rotation, diverging", L->BladeRotationOf(ETurnoutPath::Diverging, 0).Angle, -HandSign(Hand) * (Zone > 0 ? R.RotationZoneDiverging : R.RotationHingedDiverging), K_ClosedAngleLimit);
				Out.Near(Name + "rotation, through", L->BladeRotationOf(ETurnoutPath::Through, 1).Angle, HandSign(Hand) * (Zone > 0 ? R.RotationZoneThrough : R.RotationHingedThrough), K_ClosedAngleLimit);
			}
}

// T-TO-M06
inline void MovementShape(FReporter& Out)
{
	for (double Zone : {0.0, 1e-9, 0.05, 0.3, 0.75, 1.0})
	{
		Out.Near("S(0)", BladeShape(0, Zone), 0, K_ShapeLimit);
		Out.Near("S(1)", BladeShape(1, Zone), 1, K_ShapeLimit);
		double Previous = 0;
		bool bMonotone = true, bSlope = true;
		for (int I = 1; I <= 10000; ++I)
		{
			const double Q = I / 10000.0, S = BladeShape(Q, Zone);
			bMonotone &= S > Previous;
			Previous = S;
			if (I < 10000 && std::abs(Q - Zone) > 1e-5)
				bSlope &= std::abs((BladeShape(Q + 1e-6, Zone) - BladeShape(Q - 1e-6, Zone)) / 2e-6 - BladeShapeSlope(Q, Zone)) < 1e-8;
		}
		Out.True("monotone", bMonotone);
		Out.True("slope is the derivative", bSlope);
		if (Zone > 0 && Zone < 1)
		{
			// Both branches of the formula at the border, computed here.
			const double Lever = 1 - Zone / 2;
			Out.Near("S at the border from the zone", BladeShape(std::nextafter(Zone, 0.0), Zone), Zone / (2 * Lever), K_ShapeLimit);
			Out.Near("S at the border from the rest", BladeShape(Zone, Zone), Zone / (2 * Lever), K_ShapeLimit);
			Out.Near("slope at the border from the zone", BladeShapeSlope(std::nextafter(Zone, 0.0), Zone), 1 / Lever, K_ShapeLimit);
			Out.Near("slope at the border from the rest", BladeShapeSlope(Zone, Zone), 1 / Lever, K_ShapeLimit);
			// Constant curvature: the second difference is the same everywhere in the zone.
			const double H = Zone / 8;
			const auto Second = [&](double Q) { return (BladeShape(Q - H, Zone) - 2 * BladeShape(Q, Zone) + BladeShape(Q + H, Zone)) / (H * H); };
			if (Zone > 0.01) Out.Near("constant curvature in the zone", Second(Zone / 4), Second(3 * Zone / 4), 1e-9);
			if (Zone > 0.01) Out.Near("rest moves as one body", BladeShape(1, Zone) - 2 * BladeShape((1 + Zone) / 2, Zone) + BladeShape(Zone, Zone), 0, K_ShapeLimit);
		}
	}
	for (double Q : {0.1, 0.5, 0.9}) Out.Near("zone 0 is the rotation", BladeShape(Q, 0), Q, K_ShapeLimit);
	for (double Q : {0.1, 0.5, 0.9}) Out.Near("small zone tends to the rotation", BladeShape(Q, 1e-15), Q, K_ShapeLimit);
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	for (const auto& [Q, Zone] : {std::pair{-0.1, 0.3}, {1.1, 0.3}, {0.5, -0.1}, {0.5, 1.1}, {NaN, 0.3}, {0.5, NaN}})
		Out.True("outside the range", std::isnan(BladeShape(Q, Zone)) && std::isnan(BladeShapeSlope(Q, Zone)));
	Out.Near("rotation, small angle", BladeRotationAngle(1e-6, 5), 2e-7, 1e-20);
	Out.True("rotation that cannot be reached", std::isnan(BladeRotationAngle(11, 5)) && std::isnan(BladeRotationAngle(1, 0)));
}

// T-TO-M07
inline void DenseFlangeway(FReporter& Out)
{
	for (const FSimpleReference& R : K_Simple)
		for (const double Zone : {0.0, 0.3, 1.0})
		{
			const FTurnoutPathValues V = PathsOf(R);
			const auto L = Compile(V, WithZone(PartsOf(R), Zone));
			if (!L) { Out.True(R.Name, false); continue; }
			for (const FBladeLayout& B : L->Blades)
			{
				const bool bThrough = B.Path == ETurnoutPath::Through;
				double Smallest = 1e9, Difference = 0;
				for (int I = 0; I <= 20000; ++I)
				{
					const double S = I == 20000 ? B.HeelStation : B.TipStation + R.Blade * I / 20000;
					const double Distance = bThrough ? ClosedDistanceThrough(V, S) : ClosedDistanceDiverging(V, S);
					const double Free = R.Throw * ClosedShape(1 - I / 20000.0, Zone) + (std::max)(0.0, Distance - R.Head);
					Smallest = (std::min)(Smallest, Free);
					const double Position = bThrough ? 1 : 0;
					if (I % 10 == 0) Difference = (std::max)(Difference, std::abs(L->BladeFreeWidth(B.Path, (std::min)(S, B.HeelStation), Position) - Free));
				}
				// The free width has a corner at the full head, which the even samples miss by up to 0.25 mm. With a slope of
				// about 0.02 that alone is more than the limit, so the corner of the closed formula is a sample of its own.
				const double Corner = bThrough ? R.FullThrough : R.FullDiverging;
				Smallest = (std::min)(Smallest, R.Throw * ClosedShape((B.HeelStation - Corner) / R.Blade, Zone));
				const std::string Name = std::string(R.Name) + (bThrough ? " through" : " diverging") + " zone " + std::to_string(Zone).substr(0, 3);
				Out.True(Name + " no sample below the minimum", Smallest >= B.SmallestFlangeway - 1e-9);
				Out.Near(Name + " minimum against samples", B.SmallestFlangeway, Smallest, K_SampleLimit);
				Out.Near(Name + " free width against closed form", Difference, 0, K_PlaceLimit);
			}
		}
	// Where the smallest value lies in the three added cases.
	const auto Place = [](const FSimpleReference& R) { return Compile(PathsOf(R), PartsOf(R))->Blades[1]; };
	const FBladeLayout Tight = Place(K_Simple[0]), Inner = Place(K_Simple[4]), Heel = Place(K_Simple[5]);
	Out.Near("SYN-T1 at the full head", Tight.SmallestFlangewayStation, Tight.FullHeadStation, 0);
	Out.True("SYN-T10 between full head and heel", Inner.SmallestFlangewayStation > Inner.FullHeadStation + 0.1 && Inner.SmallestFlangewayStation < Inner.HeelStation - 0.1);
	Out.Near("SYN-T11 at the heel", Heel.SmallestFlangewayStation, Heel.HeelStation, 0);
}

inline void BladePositions(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	for (const double Zone : {0.0, 0.3})
	{
		const auto L = Compile(PathsOf(R), WithZone(PartsOf(R), Zone));
		if (!L) { Out.True("layout", false); continue; }
		const auto Through = ETurnoutPath::Through, Diverging = ETurnoutPath::Diverging;
		const FBladeLayout& T = L->Blades[0];
		const FBladeLayout& D = L->Blades[1];
		// p = 0 is set for Through: its blade is closed, the other one open. p = 1 the other way round.
		Out.Near("p = 0, through closed", L->BladeOpening(Through, T.TipStation, 0), 0, 0);
		Out.Near("p = 0, diverging open", L->BladeOpening(Diverging, D.TipStation, 0), R.Throw, 1e-15);
		Out.Near("p = 1, through open", L->BladeOpening(Through, T.TipStation, 1), R.Throw, 1e-15);
		Out.Near("p = 1, diverging closed", L->BladeOpening(Diverging, D.TipStation, 1), 0, 0);
		Out.Near("closed gauge face", Length(L->BladePoint(Diverging, 5, 1) - L->Plan.Diverging.OffsetPoint(5, -0.5)), 0, 0);
		Out.Near("free width at the open tip", L->BladeFreeWidth(Diverging, D.TipStation, 0), R.Throw, K_PlaceLimit);
		for (double P : {0.0, 0.25, 0.5, 0.75, 1.0})
		{
			Out.Near("both openings add to the throw", L->BladeOpening(Through, T.TipStation, P) + L->BladeOpening(Diverging, D.TipStation, P), R.Throw, 1e-15);
			Out.Near("heel stays, through", L->BladeOpening(Through, T.HeelStation, P), 0, 0);
			Out.Near("heel stays, diverging", Length(L->BladePoint(Diverging, D.HeelStation, P) - D.HeelPoint), 0, 1e-15);
		}
		// Both blades move the same way: to the left (-Y) in a right turnout when p rises.
		for (const FBladeLayout& B : L->Blades)
			Out.True("common direction", L->BladePoint(B.Path, B.TipStation, 0.6).Y < L->BladePoint(B.Path, B.TipStation, 0.4).Y);
		for (double P : {-0.01, 1.01, std::numeric_limits<double>::quiet_NaN()})
			Out.True("position outside 0..1", std::isnan(L->BladeOpening(Through, 3, P)) && std::isnan(L->BladePoint(Through, 3, P).X) && std::isnan(L->BladeRotationOf(Through, P).Angle));
		Out.True("station outside the blade", std::isnan(L->BladeOpening(Through, T.TipStation - 0.01, 1)) && std::isnan(L->BladeFreeWidth(Diverging, D.HeelStation + 0.01, 0)));

		// Continuous along the blade: no step at the border of the zone.
		double Step = 0;
		for (int I = 0; I < 5000; ++I)
			Step = (std::max)(Step, std::abs(L->BladeOpening(Diverging, D.TipStation + I * 0.001, 0) - L->BladeOpening(Diverging, D.TipStation + (I + 1) * 0.001 * (1 - 1e-12), 0)));
		Out.True("no step", Step < 0.001 * R.Throw / R.Blade / (1 - Zone / 2) * 1.0001);

		// Exact rotation against the lateral form that the checks use, for the rigid part and both blades.
		for (const FBladeLayout& B : L->Blades)
		{
			const double Position = B.Path == Through ? 1 : 0;
			const FBladeRotation Turn = L->BladeRotationOf(B.Path, Position);
			const FPlanPath& Path = L->PathOf(B.Path);
			double Sideways = 0, Lengthwise = 0;
			for (int I = 0; I <= 100; ++I)
			{
				const double S = B.TipStation + (R.Blade * (1 - Zone)) * I / 100;
				const auto Arm = Path.OffsetPoint(S, B.GaugeOffset) - Turn.Pivot;
				const double C = std::cos(Turn.Angle), N = std::sin(Turn.Angle);
				const Track::FTrackVec2 Moved = Turn.Pivot + Track::FTrackVec2{C * Arm.X - N * Arm.Y, N * Arm.X + C * Arm.Y};
				const auto Delta = Moved - L->BladePoint(B.Path, S, Position);
				const double Heading = Path.Evaluate(S).Heading;
				Sideways = (std::max)(Sideways, std::abs(-std::sin(Heading) * Delta.X + std::cos(Heading) * Delta.Y));
				Lengthwise = (std::max)(Lengthwise, std::abs(std::cos(Heading) * Delta.X + std::sin(Heading) * Delta.Y));
				if (I == 0) Out.Near("chord of the tip is the throw", Length(Moved - B.TipPoint), R.Throw, 1e-14);
			}
			// Limit of RENDERING section 4 for the opening: 0.1 mm. Along the blade the shift is larger and expected.
			Out.True("rotation agrees sideways within 0.1 mm", Sideways < 1e-4);
			Out.True("shift along the blade below 5 mm", Lengthwise < 5e-3);
		}
	}
}

inline void LoweredTops(FReporter& Out)
{
	const FSimpleReference& R = K_Simple[0];
	FTurnoutPartValues P = PartsOf(R);
	P.BladeTopDrop = {0.012, 1.5};
	P.FrogPointDrop = {0.004, 0.2};
	const auto L = Compile(PathsOf(R), P);
	Out.True("layout", L != nullptr);
	if (!L) return;
	for (const FBladeLayout& B : L->Blades)
	{
		Out.Near("tip", L->BladeTop(B.Path, B.TipStation), -0.012, 1e-15);
		Out.Near("middle", L->BladeTop(B.Path, B.TipStation + 0.75), -0.006, 1e-15);
		Out.Near("behind", L->BladeTop(B.Path, B.TipStation + 1.51), 0, 0);
		Out.True("outside the blade", std::isnan(L->BladeTop(B.Path, B.TipStation - 0.01)));
	}
	for (const ETurnoutPath Path : {ETurnoutPath::Through, ETurnoutPath::Diverging})
	{
		const double Real = L->Gaps[static_cast<std::size_t>(Path)].End;
		Out.Near("frog point", L->FrogTop(Path, Real), -0.004, 1e-15);
		Out.Near("frog, half way", L->FrogTop(Path, Real + 0.1), -0.002, 1e-14);
		Out.Near("frog, behind", L->FrogTop(Path, Real + 0.21), 0, 0);
		Out.True("no frog in front of its point", std::isnan(L->FrogTop(Path, Real - 0.01)));
	}
	const auto Plain = Compile(PathsOf(R), PartsOf(R));
	Out.Near("not lowered", Plain->BladeTop(ETurnoutPath::Through, Plain->Blades[0].TipStation), 0, 0);

	// Without thickness the tip lies where the arc begins. Allowed for geometry, refused for a mesh.
	P = PartsOf(R);
	P.TipThickness = 0;
	const auto Knife = Compile(PathsOf(R), P);
	Out.True("tip without thickness", Knife != nullptr);
	if (Knife) Out.Near("tip at the start of the arc", Knife->Blades[1].TipStation, R.Lead, 0);
}
}

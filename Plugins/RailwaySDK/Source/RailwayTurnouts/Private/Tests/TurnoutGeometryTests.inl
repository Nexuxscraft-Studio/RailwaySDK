#pragma once

#include "TurnoutTestSupport.h"

// Group A: paths, ports, ratio, mirror image, continuity.
namespace Railway::Turnouts::Tests
{
inline void PortsReference(FReporter& Out)
{
	for (const FSimpleReference& R : K_Simple)
		for (const ETurnoutHand Hand : {ETurnoutHand::Right, ETurnoutHand::Left})
		{
			const double Sign = HandSign(Hand);
			const std::string Name = std::string(R.Name) + (Sign > 0 ? " right " : " left ");
			const auto L = Compile(PathsOf(R), PartsOf(R), Hand);
			Out.True(Name + "layout", L != nullptr);
			if (!L) continue;
			const auto& Toe = L->Ports[0];
			const auto& Through = L->Ports[1];
			const auto& Diverging = L->Ports[2];
			Out.True(Name + "port order", Toe.Port == ETurnoutPort::Toe && Through.Port == ETurnoutPort::Through && Diverging.Port == ETurnoutPort::Diverging);
			Out.Near(Name + "Toe", Length(Toe.Position), 0, 0);
			Out.Near(Name + "Toe.heading", Toe.Heading, 0, 0);
			Out.Near(Name + "Through.x", Through.Position.X, R.Through, K_PlaceLimit);
			Out.Near(Name + "Through.y", Through.Position.Y, 0, K_PlaceLimit);
			Out.Near(Name + "Through.heading", Through.Heading, 0, K_ClosedAngleLimit);
			Out.Near(Name + "Diverging.x", Diverging.Position.X, R.PortX, K_PlaceLimit);
			Out.Near(Name + "Diverging.y", Diverging.Position.Y, Sign * R.PortY, K_PlaceLimit);
			Out.Near(Name + "Diverging.heading", Diverging.Heading, Sign * R.Angle, K_ClosedAngleLimit);
			Out.Near(Name + "turnout angle", L->TurnoutAngle, R.Angle, K_ClosedAngleLimit);
			// The tangents of both legs meet in W.
			const double W = Diverging.Position.X - Diverging.Position.Y / std::tan(Diverging.Heading);
			Out.Near(Name + "x_W", W, R.Lead + R.Radius * std::tan(R.Angle / 2), K_PlaceLimit);
		}
}

inline void RatioTangent(FReporter& Out)
{
	Out.Near("1:7", AngleFromRatio(7), K_Simple[2].Angle, K_ClosedAngleLimit);
	Out.Near("1:1", AngleFromRatio(1), 0.785398163397448309616, K_ClosedAngleLimit);
	for (double N : {0.5, 3.0, 9.0, 18.5, 500.0}) Out.Near("n back", RatioFromAngle(AngleFromRatio(N)) / N, 1, K_ClosedAngleLimit);
	for (double N : {0.0, -7.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
		Out.True("impossible ratio", std::isnan(AngleFromRatio(N)));
}

// Every joint of the paths, evaluated from both elements.
inline void ContinuityG1(FReporter& Out)
{
	for (const FSimpleReference& R : K_Simple)
	{
		const auto L = Compile(PathsOf(R), PartsOf(R), ETurnoutHand::Left);
		if (!L) { Out.True(R.Name, false); continue; }
		const auto Segments = L->Plan.Diverging.GetSegments();
		for (std::size_t I = 0; I + 1 < Segments.size(); ++I)
		{
			const FPlanPose Before = EvaluateSegment(Segments[I], Segments[I].Length);
			const FPlanPose After = L->Plan.Diverging.Evaluate(Segments[I + 1].Station);
			Out.Near(std::string(R.Name) + " position at a joint", Length(After.Position - Before.Position), 0, K_PlaceLimit);
			Out.Near(std::string(R.Name) + " heading at a joint", After.Heading, Before.Heading, K_ClosedAngleLimit);
			Out.Near(std::string(R.Name) + " step of curvature", std::abs(After.Curvature - Before.Curvature), 1 / R.Radius, 1e-15);
		}
		Out.True("one or two joints", Segments.size() == (R.Lead > 0 ? 3u : 2u));
	}
}

inline void GaugesFree(FReporter& Out)
{
	for (double G : {0.4, 0.6, 0.75, 1.0, 1.067, 1.435, 1.52, 1.676, 3.0})
	{
		FTurnoutPathValues V = PathsOf(K_Simple[0]);
		V.Gauge = G;
		V.ThroughLength = V.DivergingLeg = 60;
		FTurnoutPartValues P = PartsOf(K_Simple[0]);
		const auto L = Compile(V, P);
		Out.True("gauge accepted", L != nullptr);
		if (!L) continue;
		const FClosedPoint F = ClosedRailAt(V, G / 2, G / 2);
		Out.Near("frog for a free gauge", L->Frog.Point.X, F.X, K_PlaceLimit);
		Out.Near("frog angle for a free gauge", L->Frog.Angle, F.Heading, K_SearchAngleLimit);
	}
}

struct FSeededCase { FTurnoutPathValues V; FTurnoutPartValues P; FClosedPoint Frog; };

// Valid turnouts from a fixed seed. Lengths follow from the closed formulas.
inline std::vector<FSeededCase> SeededCases(int Count)
{
	std::mt19937_64 Engine(702);
	const auto Pick = [&](double Low, double High)
	{
		// Not uniform_real_distribution: its result is not the same in every standard library.
		return Low + (High - Low) * (static_cast<double>(Engine() >> 11) * 0x1p-53);
	};
	std::vector<FSeededCase> Cases;
	while (static_cast<int>(Cases.size()) < Count)
	{
		FSeededCase C;
		C.V = {Pick(0.6, 1.7), Cases.size() % 10 ? Pick(0.01, 3) : 0.0, Pick(30, 500), Pick(0.04, 0.3), 0, 0};
		const double H = C.V.Gauge / 2;
		C.P.HeadWidth = Pick(0.03, 0.08);
		C.P.TipThickness = Pick(0.001, 0.01);
		C.P.Throw = Pick(0.05, 0.2);
		C.P.FrogFlangeway = Pick(0.03, 0.06);
		C.P.CheckFlangeway = Pick(0.03, 0.06);
		C.P.FrogBluntWidth = Pick(0.005, 0.02);
		C.Frog = ClosedRailAt(C.V, H, H);
		const double ArcEnd = C.V.LeadLength + C.V.Radius * C.V.Angle;
		C.V.ThroughLength = C.Frog.X + Pick(1, 5);
		C.V.DivergingLeg = (std::max)(0.01, C.Frog.Station - ArcEnd) + Pick(1, 5);
		const double Tip = ClosedRailAt(C.V, H, C.P.TipThickness - H).Station;
		const double Full = ClosedRailAt(C.V, H, C.P.HeadWidth - H).Station;
		const double Knee = ClosedRailAt(C.V, H, H - C.P.FrogFlangeway).Station;
		C.P.BladeLength = Full - Tip + Pick(0.1, 0.9) * (Knee - Full);
		C.P.Heel = Cases.size() % 2 ? EHeelType::Flexible : EHeelType::Pivoted;
		C.P.HeelLength = C.P.BladeLength * Pick(0.05, 1);
		Cases.push_back(C);
	}
	return Cases;
}

// T-TO-G01. Left layout against the right one, value by value.
inline void MirrorImage(FReporter& Out)
{
	int Built = 0;
	double Worst = 0;
	const auto Same = [&](double Left, double Right) { Worst = (std::max)(Worst, std::isfinite(Left) && std::isfinite(Right) ? std::abs(Left - Right) : 1); };
	const auto SamePoint = [&](Track::FTrackVec2 L, Track::FTrackVec2 R) { Same(L.X, R.X); Same(L.Y, -R.Y); };
	for (const FSeededCase& C : SeededCases(1000))
	{
		FTurnoutPartValues P = C.P;
		P.WingRail = FWingRailValues{0.3, 0.2, 0.03};
		P.CheckRailThrough = P.CheckRailDiverging = FCheckRailValues{0.8, 0.4, 0.2, 0.03};
		const FInclinedPlane Plane{3, 0.03, C.V.Gauge + 0.06};
		const auto R = Compile(C.V, P, ETurnoutHand::Right, {}, nullptr, Plane);
		const auto L = Compile(C.V, P, ETurnoutHand::Left, {}, nullptr, Plane);
		if (!R || !L) continue;
		++Built;
		for (std::size_t I = 0; I < 3; ++I)
		{
			Same(L->Ports[I].Position.X, R->Ports[I].Position.X);
			Same(L->Ports[I].Position.Y, -R->Ports[I].Position.Y);
			Same(L->Ports[I].Position.Z, R->Ports[I].Position.Z);
			Same(L->Ports[I].Heading, -R->Ports[I].Heading);
			Same(L->Ports[I].Grade, R->Ports[I].Grade);
			Same(L->Ports[I].CantAngle, -R->Ports[I].CantAngle);
			Same(L->Ports[I].CantHeight, -R->Ports[I].CantHeight);
		}
		SamePoint(L->Frog.Point, R->Frog.Point);
		SamePoint(L->Frog.RealPointDiverging, R->Frog.RealPointDiverging);
		SamePoint(L->Frog.RealPointThrough, R->Frog.RealPointThrough);
		Same(L->Frog.Angle, R->Frog.Angle);
		Same(L->Frog.RealPointDistance, R->Frog.RealPointDistance);
		Same(L->Frog.StationDiverging, R->Frog.StationDiverging);
		Same(L->CheckGauge, R->CheckGauge);
		Same(L->GuardFaceWidth, R->GuardFaceWidth);
		for (std::size_t I = 0; I < 2; ++I)
		{
			const FBladeLayout& A = L->Blades[I];
			const FBladeLayout& B = R->Blades[I];
			Out.True("rails change roles", A.Side != B.Side && A.GaugeOffset == -B.GaugeOffset && A.OpeningSign == -B.OpeningSign);
			SamePoint(A.TipPoint, B.TipPoint);
			SamePoint(A.HeelPoint, B.HeelPoint);
			SamePoint(A.PivotPoint, B.PivotPoint);
			Same(A.TipStation, B.TipStation);
			Same(A.FullHeadStation, B.FullHeadStation);
			Same(A.HeelOffset, B.HeelOffset);
			Same(A.SmallestFlangeway, B.SmallestFlangeway);
			SamePoint(L->BladePoint(A.Path, (A.TipStation + A.HeelStation) / 2, 0.3), R->BladePoint(B.Path, (B.TipStation + B.HeelStation) / 2, 0.3));
			Same(L->BladeRotationOf(A.Path, 0.3).Angle, -R->BladeRotationOf(B.Path, 0.3).Angle);
			SamePoint(L->Knees[I].Point, R->Knees[I].Point);
			Same(L->Gaps[I].Length(), R->Gaps[I].Length());
			Same(L->CheckRails[I]->FaceOffset, -R->CheckRails[I]->FaceOffset);
			Same(L->CheckRails[I]->FaceAt(L->CheckRails[I]->Start), -R->CheckRails[I]->FaceAt(R->CheckRails[I]->Start));
			Same(L->WingRails[I]->FaceOffset, -R->WingRails[I]->FaceOffset);
			Same(L->WingRails[I]->Start, R->WingRails[I]->Start);
		}
		Out.True("same number of rails", L->Rails.size() == R->Rails.size());
		for (std::size_t I = 0; I < L->Rails.size() && I < R->Rails.size(); ++I)
		{
			Out.True("rail sides", L->Rails[I].Side != R->Rails[I].Side && L->Rails[I].Offset == -R->Rails[I].Offset);
			Same(L->Rails[I].Start, R->Rails[I].Start);
			Same(L->Rails[I].End, R->Rails[I].End);
		}
	}
	Out.Near("seeded turnouts built", Built, 1000, 0);
	Out.Near("largest difference left - right", Worst, 0, K_MirrorLimit);
}
}

#pragma once

#include "AlignmentBuilderTests.inl"
#include <numbers>
#include <limits>

namespace Railway::Track::Tests
{
template<class Report>
void ProjectionReference(Report Near)
{
	using T = EHorizontalElementType;
	using Status = ETrackStatus;
	constexpr double Pi = std::numbers::pi;
	auto D = BuilderFixture(370);
	D.Horizontal = {{{1,5},T::Straight,100,0,0,{},0},{{1,4},T::Clothoid,60,0,.005,{100,0},0},
		{{1,3},T::Arc,50,.005,.005,{159.865140552005603,2.995182021777425},.15},
		{{1,2},T::Clothoid,60,.005,0,{207.861182519015857,16.537198808408865},.40},
		{{1,1},T::Straight,100,0,0,{260.463226247245340,45.274477111484083},.55}};
	FTrackBuildReport R;
	auto A = FTrackAlignmentBuilder::Build(D, {}, R);
	Near("J1 projection build", bool(A), 1, 0);
	if (!A) return;
	std::array<FTrackProjection,8> P{};
	std::int32_t N = 0;
	auto Query = [&](const char* Label, FTrackVec3 Q, FTrackProjectionOptions Opt, int Expected)
	{
		const auto Result = A->ProjectPoint(Q, Opt, P, N);
		Near(Label, Result == (Expected ? Status::Ok : Status::NoCandidate) && N == Expected, 1, 0);
	};
	// Independent composite Simpson integral of cos/sin(heading), 10000 panels per segment.
	struct FPose
	{
		double S,X,Y,H;
		FTrackVec3 Point(double Offset, double Z = 0) const
		{
			return {X-Offset*std::sin(H),Y+Offset*std::cos(H),Z};
		}
	};
	constexpr FPose Poses[] = {
		{50,50,0,0},
		{110,109.9999826389028,0.01388887166557389,0.004166666666666667},
		{130,129.9957815246493,0.3749623342746469,0.0375},
		{150,149.9457737750215,1.734766003353337,0.1041666666666667},
		{185,184.2869014485083,8.264358083338292,0.275},
		{220,216.9764892956671,20.64738957811441,0.4458333333333334},
		{240,234.6950989156869,29.91572977157349,0.5125},
		{260,251.9307362915675,40.05945450027989,0.5458333333333334},
		{320,303.0894523502206,71.40883855801704,0.55}};
	for (const auto& Pose : Poses)
	for (double Offset : {-5.,-.5,0.,.5,5.})
	for (double Z : {0.,2.})
	{
		Query("P1 convergence", Pose.Point(Offset,Z), {}, 1);
		Near("P1 station", P[0].Station.Value, Pose.S, 1e-9);
		Near("P1 foot", Length(P[0].FootPoint-Pose.Point(0)), 0, 1e-9);
		Near("P1 lateral", P[0].LateralOffset, Offset, 1e-9);
		Near("P1 vertical", P[0].VerticalOffset, Z, 1e-9);
		Near("P1 distance", P[0].Distance3D, std::hypot(Offset,Z), 1e-9);
	}
	Query("P2", {-20,3,0}, {150}, 1);
	Near("P2 start", P[0].Station.Value == 0 && (P[0].Flags & EProjectionFlags::AtStart), 1, 0);
	Query("end", {350,100,0}, {}, 1);
	Near("end flag", P[0].Station.Value == 370 && (P[0].Flags & EProjectionFlags::AtEnd), 1, 0);
	Query("P5", {50,30,0}, {}, 0);
	FPose Joint{160,159.865140552005603,2.995182021777425,.15};
	for (double Offset : {0.,-3.})
	{
		Query("P7", Joint.Point(Offset), {}, 1);
		Near("P7 ownership", P[0].HorizontalElement == 2 && P[0].ElementId == D.Horizontal[2].Id &&
			P[0].Station.Value == 160 && !(P[0].Flags & EProjectionFlags::Ambiguous), 1, 0);
	}
	const auto Q = Poses[4].Point(-5);
	Query("P9", Q, {150}, 1);
	Near("P9 station", P[0].Station.Value, 185, 1e-9);
	const auto Global = P[0];
	FTrackCursor Cursor;
	Near("P8 hinted", A->ProjectPointNear(Q,FStation(180),10,{150},P,N,&Cursor) == Status::Ok &&
		N == 1 && P[0].Station.Value == Global.Station.Value && P[0].Distance3D == Global.Distance3D, 1, 0);
	Near("P8 outside", A->ProjectPointNear(Q,FStation(180),4,{150},P,N,&Cursor) == Status::NoCandidate && N == 0, 1, 0);
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	for (auto Opt : {FTrackProjectionOptions{0}, {NaN}, {10,-1}, {10,NaN}, {10,5,0}})
		Near("bad options", A->ProjectPoint(Q,Opt,P,N) == Status::InvalidInput, 1, 0);
	Near("invalid Q", A->ProjectPoint({0,NaN,0},{},P,N) == Status::InvalidInput, 1, 0);
	Near("empty span", A->ProjectPoint(Q,{},{},N) == Status::InvalidInput, 1, 0);
	Near("invalid window", A->ProjectPointNear(Q,FStation(0),0,{},P,N) == Status::InvalidInput, 1, 0);

	auto Build = [&]()
	{
		A = FTrackAlignmentBuilder::Build(D, {}, R);
		Near("projection fixture build", bool(A), 1, 0);
		return bool(A);
	};
	D.Profile = {{0,100,0},{200,104,80},{370,100.6,0}};
	if (!Build()) return;
	Query("P6 rejected", {50,0,109}, {10,5}, 0);
	Query("P6 accepted", {50,0,109}, {10,10}, 1);
	Near("P6 vertical", P[0].VerticalOffset, 8, 1e-9);
	D.bDeriveStartPoses = false;
	for (int I = 2; I < 5; ++I)
	{
		auto& E = D.Horizontal[I];
		E.StartHeading -= 5e-10;
		E.StartPosition.X += 5e-10*(E.StartPosition.Y-Joint.Y);
		E.StartPosition.Y -= 5e-10*(E.StartPosition.X-Joint.X);
	}
	Joint.H -= 5e-10;
	if (!Build()) return;
	Query("P10", Joint.Point(2,103.2), {}, 1);
	Near("P10 joint", P[0].Station.Value, 160, 0);

	D = BuilderFixture(200+20*Pi);
	D.Horizontal = {{{1,1},T::Straight,100,0,0,{},0},{{1,2},T::Arc,20*Pi,.05,.05,{},0},
		{{1,3},T::Straight,100,0,0,{},0}};
	if (!Build()) return;
	for (double Y : {20.,10.})
	{
		Query("P3/P11 hairpin", {50,Y,0}, {150}, 2);
		for (int I = 0; I < 2; ++I)
		{
			Near("hairpin order", P[I].Station.Value, I ? 212.831853071795865 : 50, 1e-9);
			Near("hairpin lateral", P[I].LateralOffset, I ? 40-Y : Y, 1e-9);
			Near("hairpin distance", P[I].Distance3D, I ? 40-Y : Y, 1e-9);
		}
	}
	Near("curvature jump status", A->ProjectPointNear({100,30,0}, FStation(100), 1, {50}, P, N) == Status::Ok, 1, 0);
	Near("opposite derivatives", N == 1 && P[0].HorizontalElement == 1 && (P[0].Flags & EProjectionFlags::Ambiguous), 1, 0);
	Query("late winner", {50,30,0}, {150,10,1}, 1);
	Near("late winner retained", P[0].Station.Value, 212.831853071795865, 1e-9);
	D = BuilderFixture(50);
	D.Horizontal = {{{1,1},T::Arc,50,.01,.01,{},0}};
	if (!Build()) return;
	Query("P4 centre", {0,100,0}, {150}, 1);
	Near("P4 ambiguous", (P[0].Flags & EProjectionFlags::Ambiguous) != 0, 1, 0);
	D.StartPosition = {90000,-90000};
	D.Horizontal[0].StartCurvature = D.Horizontal[0].EndCurvature = -1e-9;
	if (!Build()) return;
	Query("small negative arc", {90025,-90000.0000003125,0}, {}, 1);
	Near("small arc Newton", P[0].Station.Value, 25, 1e-9);

	D = BuilderFixture(500*Pi);
	D.Horizontal = {{{1,1},T::Arc,500*Pi,.01,.01,{},0}};
	D.Profile[1].Elevation = 10*Pi;
	if (!Build()) return;
	const FTrackVec3 Helix{88.354453404829130,43.268257883845322,2};
	Query("multi-turn centre", {0,100,0}, {150}, 3);
	for (int I = 0; I < 3; ++I)
	{
		Near("centre station", P[I].Station.Value, 200*Pi*I, 1e-9);
		Near("centre ambiguous", (P[I].Flags & EProjectionFlags::Ambiguous) != 0, 1, 0);
	}
	Query("P12", Helix, {}, 3);
	constexpr double Distances[] = {5,13.524558048876,25.625274275014};
	for (int I = 0; I < 3; ++I)
	{
		Near("P12 station", P[I].Station.Value, 100+200*Pi*I, 1e-9);
		Near("P12 lateral", P[I].LateralOffset, -5, 1e-9);
		Near("P12 vertical", P[I].VerticalOffset, -4*Pi*I, 1e-9);
		Near("P12 distance", P[I].Distance3D, Distances[I], 1e-9);
	}
	Query("P12 height", Helix, {10,5}, 1);
	Near("P12 first", P[0].Station.Value, 100, 1e-9);
	Query("P12 truncation", Helix, {10,30,2}, 2);
	Near("P12 flagged", (P[0].Flags & P[1].Flags & EProjectionFlags::Truncated) != 0, 1, 0);
	Near("P12 second", P[1].Station.Value, 100+200*Pi, 1e-9);

	// Independent 60-digit series and bisection references, BUILD003_08_REVIEW.
	D = BuilderFixture(10);
	D.Horizontal = {{{1,1},T::Clothoid,10,0,.2,{},0}};
	if (!Build()) return;
	const FTrackVec3 Fold{2.9900221750781664,8.504703336781633,0};
	Query("H1 paired crossings", Fold, {}, 2);
	Near("H1 endpoint", P[0].Station.Value, 10, 0);
	Near("H1 minimum", P[1].Station.Value, 6, 1e-9);
	Near("H1 hinted", A->ProjectPointNear(Fold,FStation(6),.001,{},P,N) == Status::Ok && N == 1, 1, 0);
	Near("H1 isolated", P[0].Station.Value, 6, 1e-9);
	D.Horizontal[0].EndCurvature = -.2;
	if (!Build()) return;
	Query("H1 mirrored", {Fold.X,-Fold.Y,0}, {}, 2);
	Near("H1 mirrored minimum", P[1].Station.Value, 6, 1e-9);

	D = BuilderFixture(50);
	D.Horizontal = {{{1,1},T::Arc,50,.01,.01,{},0}};
	if (!Build()) return;
	Query("M1 stationary maximum", {0,150,0}, {151}, 1);
	Near("M1 end only", P[0].Station.Value, 50, 0);
	Query("M1 outside snap band", {1.5e-9,90,0}, {100}, 1);
	Near("M1 true minimum", P[0].Station.Value, 1.5e-8, 1e-15);
	Query("M1 inside snap band", {5e-11,90,0}, {100}, 1);
	Near("M1 snapped", P[0].Station.Value, 0, 0);

	D = BuilderFixture(60);
	D.Horizontal = {{{1,1},T::Straight,10,0,0,{},0},{{1,2},T::Arc,50,.01,.01,{},0}};
	if (!Build()) return;
	Query("M1 joint outside snap band", {10+1.5e-9,90,0}, {100}, 1);
	Near("M1 joint true minimum", P[0].Station.Value, 10+1.5e-8, 1e-12);
	Query("M1 joint inside snap band", {10+5e-11,90,0}, {100}, 1);
	Near("M1 joint ownership", P[0].Station.Value == 10 && P[0].HorizontalElement == 1, 1, 0);

	D = BuilderFixture(2.5);
	D.Horizontal = {{{1,1},T::Arc,2.5,.2,.2,{},0}};
	if (!Build()) return;
	Query("M2 near centre", {1e-8,4.99999997,0}, {}, 1);
	Near("M2 binary curvature", P[0].Station.Value, 1.6087527949772055, 1e-9);
	Near("M2 unambiguous", P[0].Flags, 0, 0);

	D = BuilderFixture(1e8);
	D.Horizontal = {{{1,1},T::Clothoid,1e8,0,2e-8,{},0}};
	if (!Build()) return;
	const FTrackVec3 Large{59227052.133103833,7133623.9705907116,0};
	Near("M3 iteration cap", A->ProjectPoint(Large,{},P,N) == Status::NotConverged && N == 1, 1, 0);
	Near("M3 closest representable station", P[0].Station.Value, 60000000.846101038, 0);
	Near("M3 finite estimate", std::isfinite(P[0].Distance3D) && std::isfinite(P[0].LateralOffset)
		&& std::isfinite(P[0].FootPoint.X) && std::isfinite(P[0].FootPoint.Y), 1, 0);
}
}

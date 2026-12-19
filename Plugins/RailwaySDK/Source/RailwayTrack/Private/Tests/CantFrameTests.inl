#pragma once

#include "TrackStraightCases.h"
#include "TrackCore/TrackProjection.h"
#include <limits>
#include <type_traits>

namespace Railway::Track::Tests
{
static_assert(std::is_default_constructible_v<FTrackFrame>);
static_assert(std::is_default_constructible_v<TTrackResult<FTrackFrame>>);
static_assert(std::is_default_constructible_v<FTrackProjection>);

inline auto CantFixture(const std::vector<FCantPointDesc>& Points, FTrackGaugeDesc Gauge = {1, 1.1, 0.014},
	ECantPivot Pivot = ECantPivot::Centerline, double Heading = 0, double Grade = 0, double K = 0)
{
	auto Plan = StraightInputs(1, 360);
	Plan.front().StartHeading = Heading;
	if (K != 0) Plan.front() = {{1,1}, EHorizontalElementType::Arc, 360, K, K, {}, Heading};
	const std::vector<FProfilePointDesc> Profile{{0,10,0}, {360,10 + 360 * Grade,0}};
	return FTrackAlignmentBuilder::BuildWithCant(Plan, Profile, Points, Gauge, Pivot);
}

template<class Report>
void CantFrameReference(Report Near)
{
	const auto A = CantFixture({{0,0},{50,0},{110,0.066},{300,0.066},{360,0}});
	Near("C2 build", bool(A), 1, 0);
	if (!A) return;
	struct FRow { double S, H, Angle, Before, After; };
	constexpr FRow Rows[] = {
		{0,0,0,0,0}, {50,0,0,0,0.0011}, {80,0.033,0.030004501823477,0.0011,0.0011},
		{110,0.066,0.060036058445278,0.0011,0}, {200,0.066,0.060036058445278,0,0},
		{330,0.033,0.030004501823477,-0.0011,-0.0011}, {360,0,0,-0.0011,-0.0011}};
	FTrackCursor Cursor;
	for (const auto& Row : Rows)
		for (auto Side : {ETrackSide::After, ETrackSide::Before})
		{
			const auto C = A->EvaluateCant(FStation(Row.S), Side, EOutOfRangePolicy::Reject, &Cursor);
			Near("C2 status", C.IsOk(), 1, 0);
			Near("C2 height", C.Value.Height, Row.H, 1e-15);
			Near("C2 angle", C.Value.Angle, Row.Angle, 1e-15);
			Near("C2 gradient", C.Value.Gradient, Side == ETrackSide::After ? Row.After : Row.Before, 1e-15);
			Near("C2 frame", A->EvaluateTrackFrame(FStation(Row.S), Side).Value.Cant.Gradient, C.Value.Gradient, 0);
		}

	const FStation S(10);
	for (double H : {0.055, 0.11, -0.055, 1e-18})
	{
		const auto B = CantFixture({{0,H},{360,H}});
		Near("C1 build", bool(B), 1, 0);
		if (!B) return;
		const double Angle = H == 0.11 ? 0.100167421161560 : std::copysign(0.050020856805770,H);
		Near("C1 angle", B->EvaluateCant(S).Value.Angle, H == 1e-18 ? H / 1.1 : Angle, H == 1e-18 ? 1e-33 : 1e-15);
	}
	for (bool Low : {false,true})
	{
		const auto B = CantFixture({{0,0.055},{360,0.055}}, {1,1.1,0.014},
			Low ? ECantPivot::LowRail : ECantPivot::Centerline, 0.3, 0.02);
		Near("F1 build", bool(B), 1, 0);
		if (!B) return;
		const auto F = B->EvaluateTrackFrame(S).Value;
		const auto L = B->EvaluateLeftRail(S).Value;
		const auto R = B->EvaluateRightRail(S).Value;
		const FTrackVec3 P{9.553364891256059,2.955202066613396,10.2};
		Near("F1 pitch", F.Pitch, 0.019997333973151, 1e-15);
		Near("F1 roll", F.Cant.Angle, 0.050020856805770, 1e-15);
		Near("F1 P", Length(F.ReferencePoint - P), 0, 1e-11);
		Near("F1 T", Length(F.Basis.T - FTrackVec3{0.955145479128870,0.295461120345311,0.019996001199600}), 0, 1e-14);
		Near("F1 R", Length(F.Basis.R - FTrackVec3{-0.294195429759677,0.954437032343506,-0.049990002999000}), 0, 1e-14);
		Near("F1 U", Length(F.Basis.U - FTrackVec3{-0.033855026335834,0.041864993199742,0.998549527833340}), 0, 1e-14);
		Near("F1 C", Length(F.Origin - (Low ? FTrackVec3{9.552839561242539,2.955039562997205,10.227494501649449} : P)), 0, 1e-11);
		Near("F1 left", Length(L - (Low ? FTrackVec3{9.714647047610361,2.430099195208277,10.254989003298899}
			: FTrackVec3{9.715172377623881,2.430261698824467,10.227494501649449})), 0, 1e-11);
		Near("F1 right", Length(R - (Low ? FTrackVec3{9.391032074874717,3.479979930786134,10.2}
			: FTrackVec3{9.391557404888237,3.480142434402324,10.172505498350549})), 0, 1e-11);
		const FTrackVec3 U0{-0.02 * std::cos(0.3), -0.02 * std::sin(0.3), 1};
		Near("F1 normal", Dot(L-R, Normalize(U0)), 0.055, 1e-14);
		for (auto Side : {ERailSide::Left, ERailSide::Right})
		{
			const auto Gauge = B->EvaluateRail(S, Side, ERailReference::GaugePoint);
			Near("F1 gauge status", Gauge.IsOk(), 1, 0);
			const auto Offset = Gauge.Value - F.Origin;
			Near("F1 gauge lateral", Dot(Offset, F.Basis.R), Side == ERailSide::Left ? -0.5 : 0.5, 1e-14);
			Near("F1 gauge depth", Dot(Offset, F.Basis.U), -0.014, 1e-14);
			Near("F1 gauge longitudinal", Dot(Offset, F.Basis.T), 0, 1e-14);
		}
		Near("F1 vertical", L.Z-R.Z, 0.054989003298900, 1e-14);
	}
}

template<class Report>
void CantFrameSweep(Report Near)
{
	// J1 explicit reference poses. Extend final tangent and zero cant to cover V4.
	using E = EHorizontalElementType;
	const std::vector<FHorizontalElementDesc> Plan{
		{{1,1}, E::Straight,100,0,0,{},0},
		{{1,2}, E::Clothoid,60,0,0.005,{100,0},0},
		{{1,3}, E::Arc,50,0.005,0.005,{159.865140552005603,2.995182021777425},0.15},
		{{1,4}, E::Clothoid,60,0.005,0,{207.861182519015857,16.537198808408865},0.4},
		{{1,5}, E::Straight,530,0,0,{260.463226247245340,45.274477111484083},0.55}};
	const std::vector<FProfilePointDesc> Profile{{0,100,0},{200,104,80},{500,98,120},{800,98,0}};
	const std::vector<FCantPointDesc> Cant{{0,0},{50,0},{110,0.066},{300,0.066},{360,0},{800,0}};
	const auto A = FTrackAlignmentBuilder::BuildWithCant(Plan, Profile, Cant, {1,1.1,0.014}, ECantPivot::LowRail);
	Near("J1 V4 C2 build", bool(A), 1, 0);
	if (!A) return;
	std::uint32_t Seed = 36;
	for (int I = 0; I < 1000; ++I)
	{
		Seed = 1664525u * Seed + 1013904223u;
		const FStation S(370.0 * Seed / 4294967296.0);
		const auto F = A->EvaluateTrackFrame(S);
		Near("frame status", F.IsOk(), 1, 0);
		const auto& B = F.Value.Basis;
		for (auto Axis : {B.T,B.R,B.U}) Near("unit", Length(Axis), 1, 1e-14);
		Near("TR", Dot(B.T,B.R), 0, 1e-14);
		Near("RU", Dot(B.R,B.U), 0, 1e-14);
		Near("UT", Dot(B.U,B.T), 0, 1e-14);
		Near("TRU", Length(Cross(B.T,B.R)-B.U), 0, 1e-14);
		Near("RUT", Length(Cross(B.R,B.U)-B.T), 0, 1e-14);
		Near("up", B.U.Z > 0, 1, 0);
		Near("distance", F.Value.Distance.Value, A->StationToDistance(S).Value.Value, 0);
	}
	for (int I = 0; I < 50; ++I)
	{
		const double S = 7.4 * I + 0.5;
		const auto F = A->EvaluateTrackFrame(FStation(S)).Value;
		const auto Plus = A->EvaluateTrackFrame(FStation(S+0.001)).Value;
		const auto Minus = A->EvaluateTrackFrame(FStation(S-0.001)).Value;
		const auto Rates = A->EvaluateFrameRates(FStation(S)).Value;
		for (auto Axis : {&FTrackBasis::T, &FTrackBasis::R, &FTrackBasis::U})
			Near("T-F-OMEGA", Length((Plus.Basis.*Axis - Minus.Basis.*Axis)*500 -
				Cross(Rates.AngularVelocity,F.Basis.*Axis)), 0, 1e-6);
		const FTrackVec3 Rh{-std::sin(F.Heading),std::cos(F.Heading),0};
		const double Q = std::hypot(1., F.Grade);
		const double PitchRate = S > 160 && S < 240 ? -0.0005/(Q*Q) : 0;
		const double H = F.Cant.Height;
		Near("pitch rate", Rates.PitchRate, PitchRate, 1e-15);
		Near("yaw rate", Rates.HeadingRate, F.Curvature.Horizontal, 1e-15);
		Near("roll rate", Rates.CantRate, F.Cant.Gradient/std::sqrt(1.21-H*H), 1e-15);
		const auto DC = F.Basis.T*(Q-H*PitchRate/2) + Cross(F.Basis.T,Rh)*(F.Cant.Gradient/2)
			- Rh*(H*F.Curvature.Horizontal*F.Grade/(2*Q));
		Near("T-F-LOWRAIL-SLOPE", Length((Plus.Origin-Minus.Origin)*500-DC), 0, 1e-6);
	}
}

template<class Report>
void CantFrameValidation(Report Near)
{
	const double Bad = std::numeric_limits<double>::quiet_NaN();
	const double Inf = std::numeric_limits<double>::infinity();
	double Angle = 0;
	Near("C3 width", CantHeightToAngle(0,0,Angle) == ETrackStatus::InvalidInput, 1, 0);
	Near("C3 height", CantHeightToAngle(1,1,Angle) == ETrackStatus::InvalidInput, 1, 0);
	const std::vector<FCantPointDesc> Zero{{0,0},{360,0}};
	for (double Grade : {0., 0.02})
	{
		const auto Flat = CantFixture(Zero,{1,1.1,0},ECantPivot::Centerline,0,Grade);
		Near("uncanted build", bool(Flat), 1, 0);
		if (!Flat) return;
		const auto F = Flat->EvaluateTrackFrame(FStation(100)).Value;
		Near("uncanted R", Length(F.Basis.R - FTrackVec3{0,1,0}), 0, 1e-14);
		Near("uncanted T", Length(F.Basis.T - Normalize({1,0,Grade})), 0, 1e-14);
		Near("uncanted C", F.Origin.Z, 10+100*Grade, 1e-13);
	}
	std::vector<FCantInterval> Intervals;
	const std::vector<FCantPointDesc> Limit{{0,0},{360,1.1}};
	Near("C3 build error", BuildCant(Limit,FStation(360),{1,1.1,0},ECantPivot::Centerline,Intervals) ==
		ECantError::CantExceedsWidth, 1, 0);
	for (auto G : {FTrackGaugeDesc{0,1,0}, {1,0,0}, {1,0.9,0}, {1,1.1,-1}, {Bad,1,0}, {1,Inf,0}, {1,1.1,Bad}})
		Near("invalid gauge", !CantFixture(Zero,G), 1, 0);
	Near("invalid pivot", !CantFixture(Zero,{1,1.1,0},static_cast<ECantPivot>(255)), 1, 0);
	for (const auto& Points : std::vector<std::vector<FCantPointDesc>>{
		{}, {{0,0}}, {{0,0},{359,0}}, {{1,0},{360,0}}, {{0,0},{0,1},{360,0}},
		{{0,0},{Bad,0}}, {{0,Inf},{360,0}}, {{0,1.1},{360,0}}, {{0,0},{360,-1.2}},
		{{0,0,static_cast<ECantRampShape>(255)},{360,0}}})
		Near("invalid points", !CantFixture(Points), 1, 0);
	for (double K : {-0.005, 0.005})
	{
		const std::vector<FHorizontalElementDesc> Plan{{{1,1},EHorizontalElementType::Arc,360,K,K,{1e8,-1e8},0}};
		const std::vector<FProfilePointDesc> Profile{{0,10,0},{360,10,0}};
		bool Warning = false;
		const std::vector<FCantPointDesc> Cant{{0,0.055},{360,0.055}};
		const auto B = FTrackAlignmentBuilder::BuildWithCant(Plan,Profile,Cant,{1,1.1,0},
			ECantPivot::Centerline,nullptr,0,&Warning);
		Near("C4 build", bool(B), 1, 0);
		if (!B) return;
		Near("C4 warning", Warning, K < 0, 0);
		const double X = 1e8 + std::sin(K*100)/K;
		Near("large coordinate", B->EvaluateTrackFrame(FStation(100)).Value.ReferencePoint.X, X,
			2*(std::nextafter(X,Inf)-X));
	}
	for (double G : {1.,1.435})
	{
		const auto B = CantFixture({{0,-0.1},{360,0.1}}, {G,G+0.1,0.014}, ECantPivot::LowRail);
		Near("reverse ramp build", bool(B), 1, 0);
		if (!B) return;
		const FStation S(180);
		for (double D : {0.01,1e-4,1e-6})
			Near("continuous centre", Length(B->EvaluateTrackFrame(FStation(180+D)).Value.Origin -
				B->EvaluateTrackFrame(FStation(180-D)).Value.Origin), 2*D, 1e-12);
		Near("negative low", B->EvaluateLeftRail(FStation(0)).Value.Z, 10, 1e-14);
		Near("positive low", B->EvaluateRightRail(FStation(360)).Value.Z, 10, 1e-14);
		const auto Left = B->EvaluateRail(S,ERailSide::Left,ERailReference::GaugePoint).Value;
		Near("gauge", Left.Y, -G/2, 1e-14);
		Near("depth", Left.Z, 9.986, 1e-14);
		Near("running width", B->EvaluateRightRail(S).Value.Y, (G+0.1)/2, 1e-14);
		Near("reject", B->EvaluateCant(FStation(-1)).Status == ETrackStatus::OutOfRange, 1, 0);
		Near("clamp", B->EvaluateTrackFrame(FStation(361),ETrackSide::After,EOutOfRangePolicy::Clamp).Status ==
			ETrackStatus::Clamped, 1, 0);
		Near("NaN", B->EvaluateTrackFrame(FStation(Bad)).Status == ETrackStatus::InvalidInput, 1, 0);
		Near("Inf", B->EvaluateCant(FStation(Inf)).Status == ETrackStatus::InvalidInput, 1, 0);
	}
}
}

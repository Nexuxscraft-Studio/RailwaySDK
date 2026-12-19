#pragma once

#include "TrackCore/TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <array>
#include <cmath>

namespace Railway::Track::Tests
{
inline FHorizontalElementDesc Spiral(double A, double B, double L)
{
	return {{1, 1}, EHorizontalElementType::Clothoid, L, A, B, {}, 0};
}

template<class Report>
void ClothoidReference(Report Near)
{
	// track_reference.py d_eval_element, SI units, zero start pose.
	auto Sample = [&](const char* Id, FHorizontalElementDesc D, double U, double X, double Y, double Heading, double K)
	{
		const auto A = FTrackConstruction::BuildHorizontal(std::array{D});
		Near(Id, bool(A), 1, 0);
		if (!A) return;
		const FStation S(U);
		const auto P = A->EvaluatePlanPosition(S);
		const auto H = A->EvaluateHeading(S);
		const auto T = A->EvaluateTangent(S);
		const auto C = A->EvaluateCurvature(S);
		Near(Id, P.IsOk() && H.IsOk() && T.IsOk() && C.IsOk(), 1, 0);
		Near(Id, Length(P.Value - FTrackVec2{X, Y}), 0, D.Length > 1000 ? 1e-10 : 1e-11);
		Near(Id, H.Value, Heading, 1e-13);
		Near(Id, Length(T.Value - FTrackVec3{std::cos(Heading), std::sin(Heading), 0}), 0, 1e-13);
		Near(Id, C.Value.Horizontal, K, 1e-15);
		Near(Id, C.Value.HorizontalRate, (D.EndCurvature - D.StartCurvature) / D.Length, 1e-15);
	};
	Sample("H5", Spiral(0, .005, 60), 60, 59.865140552005603, 2.995182021777425, .15, .005);
	Sample("H5m", Spiral(0, .005, 60), 30, 29.995781524649290, .374962334274647, .0375, .0025);
	Sample("H5L", Spiral(0, -.005, 60), 60, 59.865140552005603, -2.995182021777425, -.15, -.005);
	Sample("H6", Spiral(1./300, 1./150, 40), 40, 39.775244800786971, 3.544620869092234, .2, 1./150);
	Sample("H7", Spiral(-.005, .005, 80), 80, 79.786802078520021, -5.327240557455447, 0, .005);
	Sample("H8", Spiral(.005, 0, 60), 60, 59.640513962152175, 5.984585448073732, .15, 0);
	Sample("H9", Spiral(.002, .002 + 1e-12, 100), 100, 99.334665397281717, 9.966711081025899, .20000000005, .002000000001);
	Sample("H10", Spiral(0, .05, 200), 200, 36.819929947006837, 52.231959934603653, 5 - 2*K_Pi, .05);
	const auto Long = Spiral(.0001, 1./9000, 5000);
	Sample("5000 off-grid", Long, 375.123456789, 375.03493464892477, 7.054597635302518, .03766869857649259, .00010083360768175333);
	Sample("5000 end", Long, 5000, 4777.021210039955, 1266.89171223581, 19./36, 1./9000);
}

template<class Report>
void ClothoidContinuity(Report Near)
{
	auto D = Spiral(.002, .002, 100);
	D.Type = EHorizontalElementType::Arc;
	const auto Arc = FTrackConstruction::BuildHorizontal(std::array{D});
	Near("Arc build", bool(Arc), 1, 0);
	if (!Arc) return;
	const auto P = Arc->EvaluatePlanPosition(FStation(100)).Value;
	for (double Delta : {1e-6, 1e-9, 1e-12, 1e-15, 0.})
	{
		const auto A = FTrackConstruction::BuildHorizontal(std::array{Spiral(.002, .002 + Delta, 100)});
		Near("T-H-9 build", bool(A), 1, 0);
		if (!A) return;
		const double Error = Length(A->EvaluatePlanPosition(FStation(100)).Value - P);
		const double Expected = Delta * 10000 / 6;
		if (Delta >= 1e-12) Near("T-H-9", Error, Expected, .002 * Expected);
		else Near("T-H-9 limit", Error, 0, 1e-11);
	}

	const auto A = FTrackConstruction::BuildHorizontal(std::array{Spiral(0, .05, 200)});
	Near("H10 build", bool(A), 1, 0);
	if (!A) return;
	Near("Past-end knot access", FTrackConstruction::GetKnots(*A, 1).empty(), 1, 0);
	const auto Knots = FTrackConstruction::GetKnots(*A, 0);
	Near("H10 ten pieces plus origin", static_cast<double>(Knots.size()), 11, 0);
	for (std::size_t I = 0; I < Knots.size(); ++I)
	{
		const double U = 20. * I;
		for (double S : {std::nextafter(U, 0.), U, std::nextafter(U, 200.)})
		{
			Near("T-H-KNOTS", Length(A->EvaluatePlanPosition(FStation(S)).Value - Knots[I].LocalPosition), 0, 1e-12);
		}
	}
}

template<class Report>
void ClothoidIntegration(Report Near)
{
	for (auto Type : {EHorizontalElementType::Straight, EHorizontalElementType::Arc, EHorizontalElementType::Clothoid})
	{
		auto D = Spiral(0, 0, 200);
		D.Type = Type;
		if (Type != EHorizontalElementType::Straight) D.StartCurvature = D.EndCurvature = -.03;
		if (Type == EHorizontalElementType::Clothoid) D.EndCurvature = .05;
		D.StartPosition = {37, -19};
		D.StartHeading = 2.9;
		const auto A = FTrackConstruction::BuildHorizontal(std::array{D});
		Near("Unsplit", bool(A), 1, 0);
		if (!A) return;
		const FStation S(73.125);
		D.StartPosition = A->EvaluatePlanPosition(S).Value;
		D.StartHeading = A->EvaluateHeading(S).Value;
		D.StartCurvature = A->EvaluateCurvature(S).Value.Horizontal;
		D.Length -= S.Value;
		const auto B = FTrackConstruction::BuildHorizontal(std::array{D});
		Near("Split", bool(B), 1, 0);
		if (!B) return;
		Near("T-H-SUBSTATION", Length(B->EvaluatePlanPosition(FStation(D.Length)).Value
			- A->EvaluatePlanPosition(FStation(200)).Value), 0, 1e-11);
	}
	auto Validate = [&](FHorizontalElementDesc D, EHorizontalError Expected)
	{
		EHorizontalError Error{};
		const auto A = FTrackConstruction::BuildHorizontal(std::array{D}, &Error);
		Near("Clothoid validation", bool(A), Expected == EHorizontalError::None, 0);
		Near("Clothoid diagnostic", Error == Expected, 1, 0);
	};
	Validate(Spiral(-1, 1, 64), EHorizontalError::None);
	Validate(Spiral(0, -1, std::nextafter(64., 65.)), EHorizontalError::ClothoidTooLong);
	Validate(Spiral(-1, 0, std::nextafter(64., 65.)), EHorizontalError::ClothoidTooLong);
	Validate(Spiral(0, 1.01, 1), EHorizontalError::CurvatureSanity);
	Validate(Spiral(0, std::numeric_limits<double>::quiet_NaN(), 1), EHorizontalError::NonFinite);
	Validate(Spiral(0, .1, 0), EHorizontalError::NonPositiveLength);
}
}

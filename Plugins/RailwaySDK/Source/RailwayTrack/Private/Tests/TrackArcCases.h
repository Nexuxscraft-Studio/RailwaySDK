#pragma once

#include "TrackCore/TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <array>
#include <cmath>
#include <limits>

namespace Railway::Track::Tests
{
inline FHorizontalElementDesc ArcInput(double K, double L)
{
	return {{1, 1}, EHorizontalElementType::Arc, L, K, K, {}, 0};
}

template<class Report>
void ArcReference(Report Near)
{
	for (double Sign : {1., -1.})
	{
		const auto A = FTrackAlignmentBuilder::BuildHorizontal(std::array{ArcInput(Sign * 0.01, 50)});
		Near("H2/H3 build", bool(A), 1, 0);
		if (!A) return;
		Near("Arc length", A->GetHorizontalLength(), 50, 0);
		Near("Radius", A->GetArcRadius(0).Value, 100, 0);
		const auto Centre = A->GetArcCentre(0);
		Near("Centre", Length(Centre.Value - FTrackVec2{0, Sign * 100}), 0, 1e-11);
		for (int I = 0; I <= 10; ++I)
		{
			const FStation S(5. * I);
			const auto P = A->EvaluatePlanPosition(S);
			Near("T-H-ARC-CENTRE", Length(P.Value - Centre.Value), 100, 1e-11);
			const double Angle = Sign * 0.05 * I;
			Near("Heading", A->EvaluateHeading(S).Value, Angle, 1e-13);
			Near("Tangent", Length(A->EvaluateTangent(S).Value
				- FTrackVec3{std::cos(Angle), std::sin(Angle), 0}), 0, 1e-13);
			Near("Signed curvature", A->EvaluateCurvature(S).Value.Horizontal, Sign * 0.01, 0);
		}
		const auto End = A->EvaluatePlanPosition(FStation(50));
		Near("H2/H3 mirrored X", End.Value.X, 47.942553860420300, 1e-11);
		Near("H2/H3 mirrored Y", End.Value.Y, Sign * 12.241743810962728, 1e-11);
	}
	const FStation End(50 * K_Pi);
	const auto A = FTrackAlignmentBuilder::BuildHorizontal(std::array{ArcInput(0.01, End.Value)});
	Near("H4 build", bool(A), 1, 0);
	if (!A) return;
	Near("H4 position", Length(A->EvaluatePlanPosition(End).Value - FTrackVec2{100, 100}), 0, 1e-11);
	Near("H4 heading", A->EvaluateHeading(End).Value, K_Pi / 2, 1e-13);
}

template<class Report>
void ArcSmall(Report Near)
{
	for (double K : {1e-6, 1e-9, 1e-12, 1e-15})
	{
		const auto A = FTrackAlignmentBuilder::BuildHorizontal(std::array{ArcInput(K, 100)});
		Near("Small arc build", bool(A), 1, 0);
		if (!A) return;
		const FStation End(100);
		const auto P = A->EvaluatePlanPosition(End);
		Near("T-H-ARC-SMALL", P.Value.Y / (K * 5000), 1, 1e-6);
		if (K == 1e-12)
		{
			Near("H11 X", P.Value.X, 100, 1e-12);
			Near("H11 Y", P.Value.Y, 5e-9, 5e-15);
			Near("H11 heading", A->EvaluateHeading(End).Value, 1e-10, 1e-13);
		}
	}
}

template<class Report>
void ArcIntegration(Report Near)
{
	const FHorizontalElementDesc Line{{1, 2}, EHorizontalElementType::Straight, 10, 0, 0, {}, K_Pi / 2};
	auto Arc = ArcInput(1, K_Pi);
	Arc.StartPosition = {0, 10};
	Arc.StartHeading = K_Pi / 2;
	const auto A = FTrackAlignmentBuilder::BuildHorizontal(std::array{Line, Arc});
	Near("Mixed build", bool(A), 1, 0);
	if (!A) return;
	FTrackCursor Cursor;
	Near("Before", A->EvaluateCurvature(FStation(10), ETrackSide::Before,
		EOutOfRangePolicy::Reject, &Cursor).Value.Horizontal, 0, 0);
	Near("After", A->EvaluateCurvature(FStation(10), ETrackSide::After,
		EOutOfRangePolicy::Reject, &Cursor).Value.Horizontal, 1, 0);
	Near("Rotated centre", Length(A->GetArcCentre(1).Value - FTrackVec2{-1, 10}), 0, 1e-11);
	Near("Local station", Length(A->EvaluatePlanPosition(FStation(10 + K_Pi)).Value
		- FTrackVec2{-2, 10}), 0, 1e-11);
	Near("Wrapped", A->EvaluateHeading(FStation(10 + K_Pi)).Value, -K_Pi / 2, 1e-13);
	Near("Line radius", A->GetArcRadius(0).IsOk(), 0, 0);
	Near("Bad index", A->GetArcCentre(-1).IsOk(), 0, 0);
	const auto T = A->EvaluateTangent(FStation(20), ETrackSide::After, EOutOfRangePolicy::Clamp);
	Near("Clamp", T.Status == ETrackStatus::Clamped, 1, 0);
	Near("Clamp tangent", T.Value.Y, -1, 1e-13);
	Near("Reject", A->EvaluateCurvature(FStation(-1)).Status == ETrackStatus::OutOfRange, 1, 0);

	auto Reject = [&](FHorizontalElementDesc D, EHorizontalError Expected)
	{
		EHorizontalError Error{};
		Near("Invalid descriptor", bool(FTrackAlignmentBuilder::BuildHorizontal(std::array{D}, &Error)), 0, 0);
		Near("Diagnostic", Error == Expected, 1, 0);
	};
	Reject(ArcInput(0, 1), EHorizontalError::TypeCurvatureMismatch);
	Arc.EndCurvature = std::nextafter(1., 0.);
	Reject(Arc, EHorizontalError::TypeCurvatureMismatch);
	Arc.Type = EHorizontalElementType::Straight;
	Arc.EndCurvature = 1;
	Reject(Arc, EHorizontalError::TypeCurvatureMismatch);
	Reject(ArcInput(-1.01, 1), EHorizontalError::CurvatureSanity);
	Reject(ArcInput(std::numeric_limits<double>::infinity(), 1), EHorizontalError::NonFinite);
}
}

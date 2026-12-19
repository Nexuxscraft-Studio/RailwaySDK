#pragma once
#include "TrackCore/TrackAlignmentBuilder.h"
#include <cmath>
#include <limits>

namespace Railway::Track::Tests
{
template<class TNear>
void BuilderExtremeGrades(TNear Near)
{
	// Decimal evaluation of L * [g sqrt(1+g^2) + asinh(g)] / (2 delta_g).
	// Bias is the independently evaluated single GL-6 panel minus this integral.
	struct FCase { double L, A, B, Integral, Bias; };
	constexpr FCase Cases[] = {
		{1000, -.2225, .2225, 1008.1908279259218453, 9.846769214736226e-11},
		{1000, .223, -.223, 1008.2274145424456362, 1.0110078224550039e-10},
		{1000, -.24, .24, 1009.5187160214642867, 2.3947724939812983e-10},
		{1000, -.10, .38, 1019.0066998245758580, 2.9774388400564627e-12},
		{1000, -.49, .49, 1038.6863487649581234, 8.246698614651533e-7},
		{100, .49, -.49, 103.8686348764958123, 8.246698614651533e-8},
		{10, -.49, .49, 10.3868634876495812, 8.246698614651533e-9}
	};
	FTrackAlignmentDesc D;
	D.GaugeParams = {1.435, 1.5, .014};
	FTrackBuildReport Report;
	for (const auto& C : Cases)
	{
		D.Horizontal = {{{1, 1}, EHorizontalElementType::Straight, C.L}};
		D.Cant = {{0, 0}, {C.L, 0}};
		D.Profile = {{0, 0}, {C.L/2, C.A*C.L/2, C.L}, {C.L, (C.A+C.B)*C.L/2}};
		const auto Track = FTrackAlignmentBuilder::Build(D, {}, Report);
		Near("Extreme grade accepted", Track != nullptr, 1, 0);
		if (!Track) continue;
		const double Error = Track->GetLength3D().Value - C.Integral;
		Near("GL6 bias", Error, C.Bias, 2 * (std::nextafter(C.Integral, 2000.) - C.Integral));
		Near("Analytic distance budget classification", std::abs(Error) <= 1e-10, C.Bias <= 1e-10, 0);
		double Previous = -1;
		for (int I = 0; I <= 50; ++I)
		{
			const FStation S(C.L * I / 50);
			const auto Distance = Track->StationToDistance(S);
			const auto Inverse = Track->DistanceToStation(Distance.Value);
			Near("Monotone extreme profile", Distance.IsOk() && Distance.Value.Value > Previous, 1, 0);
			Near("Extreme inverse status", Inverse.IsOk(), 1, 0);
			Near("Extreme inverse", Inverse.Value.Value, S.Value, 1e-10);
			Previous = Distance.Value.Value;
		}
	}
	for (double Grade : {-.51, -.5, .5, .51})
	{
		D.Profile = {{0, 0}, {10, 10 * Grade}};
		Near("Grade limit", FTrackAlignmentBuilder::Build(D, {}, Report) == nullptr, 1, 0);
	}
}

template<class TNear>
void BuilderNonFinite(TNear Near)
{
	FTrackAlignmentDesc D;
	D.GaugeParams = {1.435, 1.5, .014};
	D.Horizontal = {{{1, 1}, EHorizontalElementType::Straight, 10}};
	D.Cant = {{0, 0}, {10, 0}};
	D.Profile = {{0, 0}, {10, 0}};
	FTrackValidationPolicy Policy;
	auto Verify = [&](double& Field, bool Optional = false)
	{
		const double Saved = Field;
		constexpr double Inf = std::numeric_limits<double>::infinity();
		for (double Value : {Inf, -Inf, std::numeric_limits<double>::quiet_NaN()})
		{
			if (Optional && std::isnan(Value)) continue;
			Field = Value;
			FTrackBuildReport Report;
			const auto Track = FTrackAlignmentBuilder::Build(D, Policy, Report);
			bool Found = false;
			for (const auto& Issue : Report.Issues)
				Found |= Issue.Code == ETrackIssueCode::NonFinite && Issue.Severity == ETrackIssueSeverity::Error && !Issue.Field.empty();
			Near("Nonfinite field rejected", !Track && Found, 1, 0);
		}
		Field = Saved;
	};
	Verify(D.StartPosition.X);
	Verify(D.StartPosition.Y);
	Verify(D.StartHeading);
	D.bDeriveStartPoses = false;
	auto& H = D.Horizontal.front();
	Verify(H.StartPosition.X);
	Verify(H.StartPosition.Y);
	Verify(H.StartHeading);
	Verify(H.StartCurvature);
	Verify(H.EndCurvature);
	Verify(H.Length);
	Verify(D.GaugeParams.Gauge);
	Verify(D.GaugeParams.CantReferenceWidth);
	Verify(D.GaugeParams.GaugeMeasurementDepth);
	for (auto& P : D.Profile)
	{
		Verify(P.Station);
		Verify(P.Elevation);
		Verify(P.VerticalCurveLength);
	}
	for (auto& P : D.Cant)
	{
		Verify(P.Station);
		Verify(P.Cant);
	}
	Verify(Policy.MaxPositionGap);
	Verify(Policy.MaxHeadingKink);
	Verify(Policy.MaxCurvatureJump);
	Verify(Policy.MaxGradeBreak);
	Verify(Policy.MaxRampTransitionOffset);
	Verify(Policy.MinRadius, true);
	Verify(Policy.MaxGrade, true);
	Verify(Policy.MaxCant, true);
	Verify(Policy.ExpectedGauge, true);
}
}

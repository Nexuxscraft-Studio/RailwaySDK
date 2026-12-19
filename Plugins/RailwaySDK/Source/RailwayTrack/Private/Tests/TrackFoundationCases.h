#pragma once

#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include "TrackCore/TrackProjection.h"
#include <cmath>

namespace Railway::Track::Tests
{
// T-F-STATIC. Negative compile example: FStation{} + FStation{} must not compile.
static_assert(std::is_default_constructible_v<FTrackFrame>);
static_assert(std::is_default_constructible_v<TTrackResult<FTrackFrame>>);
static_assert(std::is_default_constructible_v<FTrackProjection>);
static_assert(!std::is_convertible_v<FStation, FTrackDistance>);
static_assert(!std::is_convertible_v<double, FStation>);
static_assert(FStation(5) + 2.0 - FStation(3) == 4.0);
static_assert(!FTrackElementId{}.IsValid() && FTrackElementId{0, 1}.IsValid());
static_assert(FTrackElementId{1, 0} > FTrackElementId{0, 1});

template<class Report>
void Cant(Report Near)
{
	// C1
	for (double H : {0.055, 0.11, -0.055})
	{
		double Angle = 0, Height = 0;
		Near("Height status", CantHeightToAngle(H, 1.1, Angle) == ETrackStatus::Ok, 1, 0);
		Near("Cant angle", Angle, H == 0.11 ? 0.100167421161560 : std::copysign(0.050020856805770, H), 1e-15);
		Near("Angle status", CantAngleToHeight(Angle, 1.1, Height) == ETrackStatus::Ok, 1, 0);
		Near("Round trip", Height, H, 1e-15);
	}
	for (double Sign : {-1., 1.})
	{
		double Out = 1;
		Near("Height limit", CantHeightToAngle(Sign, 1, Out) == ETrackStatus::InvalidInput, 1, 0);
		Near("Angle limit", CantAngleToHeight(Sign * K_Pi / 2, 1, Out) == ETrackStatus::InvalidInput, 1, 0);
		Near("Half turn", WrapAngle(Sign * K_Pi), K_Pi, 0);
		Near("Multiple turns", WrapAngle(Sign * 8 * K_Pi), 0, 0);
		Near("Wrapped", WrapAngle(Sign * 1.5 * K_Pi), -Sign * K_Pi / 2, 1e-15);
	}
}

template<class Report>
void Basis(Report Near)
{
	// F1
	const auto B = MakeTrackBasis(0.3, std::atan(0.02), std::asin(0.055 / 1.1));
	Near("F1 T", Length(B.T - FTrackVec3{0.955145479128870, 0.295461120345311, 0.019996001199600}), 0, 1e-14);
	Near("F1 R", Length(B.R - FTrackVec3{-0.294195429759677, 0.954437032343506, -0.049990002999000}), 0, 1e-14);
	Near("F1 U", Length(B.U - FTrackVec3{-0.033855026335834, 0.041864993199742, 0.998549527833340}), 0, 1e-14);
	Near("Plan cross", Cross(FTrackVec2{1, 0}, FTrackVec2{0, 1}), 1, 0);
	Near("Plan unit", Length(Normalize(FTrackVec2{3, 4})), 1, 1e-14);
	Near("Large unit", Length(Normalize(FTrackVec3{1e308, 1e308, 1e308})), 1, 1e-14);

	std::uint32_t Seed = 31;
	auto Next = [&Seed]() { Seed = 1664525u * Seed + 1013904223u; return Seed / 2147483648.0 - 1; };
	for (int I = 0; I < 1000; ++I)
	{
		const double Heading = K_Pi * Next();
		const double Pitch = std::atan(0.2 * Next());
		const auto [T, R, U] = MakeTrackBasis(Heading, Pitch, 0.3 * Next());
		Near("T unit", Length(T), 1, 1e-14);
		Near("R unit", Length(R), 1, 1e-14);
		Near("U unit", Length(U), 1, 1e-14);
		Near("TR", Dot(T, R), 0, 1e-14);
		Near("RU", Dot(R, U), 0, 1e-14);
		Near("UT", Dot(U, T), 0, 1e-14);
		Near("TxR", Length(Cross(T, R) - U), 0, 1e-14);
		Near("RxU", Length(Cross(R, U) - T), 0, 1e-14);
		Near("Up", U.Z > 0, 1, 0);
	}
}

template<class Report>
void Reverse(Report Near)
{
	// T-R-1, synthetic frames until J1 exists.
	for (int I = 0; I < 20; ++I)
	{
		FTrackFrame F{};
		F.Station = FStation(I);
		F.Distance = FTrackDistance(I * 1.01);
		F.Heading = (I - 10) * 0.3;
		F.Grade = 0.05;
		F.Pitch = std::atan(F.Grade);
		F.Cant = {0.055, std::asin(0.05), 0.002};
		F.Curvature = {0.01, -0.001, 0.0001};
		F.Basis = MakeTrackBasis(F.Heading, F.Pitch, F.Cant.Angle);
		const auto G = OrientFrame(F, ETrackDirection::Reverse);
		Near("Reverse T", Length(G.Basis.T + F.Basis.T), 0, 0);
		Near("Reverse R", Length(G.Basis.R + F.Basis.R), 0, 0);
		Near("Reverse U", Length(G.Basis.U - F.Basis.U), 0, 0);
		Near("Reverse cross", Length(Cross(G.Basis.T, G.Basis.R) - G.Basis.U), 0, 1e-14);
		Near("Heading", G.Heading, F.Heading + (I > 10 ? -K_Pi : K_Pi), 1e-13);
		Near("Grade", G.Grade, -F.Grade, 0);
		Near("Pitch", G.Pitch, -F.Pitch, 0);
		Near("Horizontal", G.Curvature.Horizontal, -F.Curvature.Horizontal, 0);
		Near("Rate", G.Curvature.HorizontalRate, F.Curvature.HorizontalRate, 0);
		Near("Vertical", G.Curvature.Vertical, F.Curvature.Vertical, 0);
		Near("Height", G.Cant.Height, -F.Cant.Height, 0);
		Near("Angle", G.Cant.Angle, -F.Cant.Angle, 0);
		Near("Gradient", G.Cant.Gradient, F.Cant.Gradient, 0);
		Near("Station", G.Station.Value, I, 0);
		Near("Distance", G.Distance.Value, F.Distance.Value, 0);
	}
}

template<class Report>
void Quadrature(Report Near)
{
	// T-H-GL. Pair symmetric terms so odd moments cancel exactly.
	auto Moments = [&](const auto& X, const auto& W)
	{
		for (size_t K = 0; K < 2 * X.size(); ++K)
		{
			double Sum = 0;
			auto Term = [&](size_t J) { return W[J] * std::pow(X[J], static_cast<int>(K)); };
			for (size_t I = 0; I < X.size() / 2; ++I)
			{
				Sum += Term(I) + Term(X.size() - 1 - I);
			}
			const double Expected = K % 2 ? 0 : 2.0 / (K + 1);
			Near("GL moment", Sum, Expected, K ? Expected * 1e-15 : 4 * std::numeric_limits<double>::epsilon());
		}
	};
	Moments(K_GL8Nodes, K_GL8Weights);
	Moments(K_GL6Nodes, K_GL6Weights);
}

template<class Report>
void Invalid(Report Near)
{
	FTrackFrame Initial;
	FTrackProjection Projection;
	Near("Default frame", OrientFrame(Initial, ETrackDirection::Forward).Grade, 0, 0);
	Near("Default projection", Projection.HorizontalElement, -1, 0);
	Near("Zero vector", Length(Normalize(FTrackVec3{})), 0, 0);
	using Limits = std::numeric_limits<double>;
	for (double X : {Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity()})
	{
		Near("Wrap invalid", std::isnan(WrapAngle(X)), 1, 0);
		Near("Heading invalid", Length(MakeTrackBasis(X, 0, 0).T), 0, 0);
		Near("Pitch invalid", Length(MakeTrackBasis(0, X, 0).R), 0, 0);
		Near("Roll invalid", Length(MakeTrackBasis(0, 0, X).U), 0, 0);
		Near("Normalize plan", Length(Normalize(FTrackVec2{1, X})), 0, 0);
		Near("Normalize spatial", Length(Normalize(FTrackVec3{1, 2, X})), 0, 0);
		FTrackFrame F{};
		F.Grade = X;
		F.Heading = 1;
		Near("Invalid frame", OrientFrame(F, ETrackDirection::Reverse).Heading, 0, 0);
		for (auto Convert : {CantHeightToAngle, CantAngleToHeight})
		{
			double Out = 1;
			Near("Invalid cant", Convert(X, 1, Out) == ETrackStatus::InvalidInput, 1, 0);
			Near("Reset", Out, 0, 0);
			for (double Width : {X, 0., -1.})
			{
				Near("Invalid width", Convert(0, Width, Out) == ETrackStatus::InvalidInput, 1, 0);
			}
		}
	}
}
}

#pragma once

#include "TrackStraightCases.h"
#include "TrackCore/TrackProfileMath.h"
#include <limits>

namespace Railway::Track::Tests
{
inline auto ProfileFixture(double LengthM, const std::vector<FProfilePointDesc>& Points,
	double Limit = 0, EProfileError* Error = nullptr)
{
	auto Plan = StraightInputs(1, LengthM);
	Plan.front().StartPosition = {90000, -90000};
	return FTrackAlignmentBuilder::BuildWithProfile(Plan, Points, Limit, Error);
}

inline auto ProfileV4()
{
	return ProfileFixture(800, {{0, 100, 0}, {200, 104, 80}, {500, 98, 120}, {800, 98, 0}});
}

template<class Report>
void ProfileReference(Report Near)
{
	const auto Up = ProfileFixture(100, {{0, 0, 0}, {100, 2.5, 0}});
	const auto Break = ProfileFixture(200, {{0, 0, 0}, {100, 2, 0}, {200, 0, 0}}, 0.04);
	const auto Sag = ProfileFixture(80, {{0, 0, 0}, {40, -0.8, 80}, {80, 0, 0}});
	Near("V1-V3 build", Up && Break && Sag, 1, 0);
	if (!Up || !Break || !Sag) return;

	Near("V1 length", Up->GetLength3D().Value, 100.031245118712783, 1e-10);
	Near("V1 pitch", Up->EvaluatePitch(FStation(50)).Value, std::atan(0.025), 1e-13);
	Near("V1 tangent", Up->EvaluateTangent(FStation(50)).Value.Z, std::sin(std::atan(0.025)), 1e-14);
	Near("V2 before", Break->EvaluateGradient(FStation(100), ETrackSide::Before).Value, 0.02, 1e-14);
	Near("V2 after", Break->EvaluateGradient(FStation(100)).Value, -0.02, 1e-14);
	Near("V2 downhill", Break->EvaluatePitch(FStation(150)).Value, -std::atan(0.02), 1e-13);
	Near("V3 length", Sag->GetLength3D().Value, 80.005333013379039, 1e-10);
	Near("V3 sag", Sag->EvaluateCurvature(FStation(40)).Value.Vertical, 0.0005, 1e-15);
}

template<class Report>
void ProfileTable(Report Near)
{
	// VALIDATION_AND_TESTS §3.2, V4. The table gives z'', not geometric curvature.
	struct FRow { double S, Z, G, Before, After; };
	constexpr double Crest = -0.0005, Sag = 1.0 / 6000;
	constexpr FRow Rows[] = {
		{0, 100, 0.02, 0, 0},
		{100, 102, 0.02, 0, 0},
		{160, 103.2, 0.02, 0, Crest},
		{180, 103.5, 0.01, Crest, Crest},
		{200, 103.6, 0, Crest, Crest},
		{220, 103.5, -0.01, Crest, Crest},
		{240, 103.2, -0.02, Crest, 0},
		{300, 102, -0.02, 0, 0},
		{440, 99.2, -0.02, 0, Sag},
		{500, 98.3, -0.01, Sag, Sag},
		{560, 98, 0, Sag, 0},
		{700, 98, 0, 0, 0},
		{800, 98, 0, 0, 0}
	};
	const auto A = ProfileV4();
	Near("V4 build", bool(A), 1, 0);
	if (!A) return;
	FTrackCursor Cursor;
	for (const auto& Row : Rows)
	{
		const FStation S(Row.S);
		const auto Z = A->EvaluateElevation(S);
		Near("V4 elevation status", Z.IsOk(), 1, 0);
		Near("V4 elevation", Z.Value, Row.Z, 1e-11);
		for (auto Side : {ETrackSide::Before, ETrackSide::After})
		{
			const auto Grade = A->EvaluateGradient(S, Side, EOutOfRangePolicy::Reject, &Cursor);
			const auto K = A->EvaluateCurvature(S, Side, EOutOfRangePolicy::Reject, &Cursor);
			Near("V4 side status", Grade.IsOk() && K.IsOk(), 1, 0);
			Near("V4 grade", Grade.Value, Row.G, 1e-14);
			const double Rate = Side == ETrackSide::Before ? Row.Before : Row.After;
			Near("T-V-KAPPA", K.Value.Vertical, Rate / std::pow(1 + Row.G * Row.G, 1.5), 1e-15);
		}
	}
	Near("V4 d(800)", A->StationToDistance(FStation(800)).Value.Value, 800.085325334887, 1e-10);
}

template<class Report>
void ProfileInverse(Report Near)
{
	const auto A = ProfileV4();
	Near("Inverse build", bool(A), 1, 0);
	if (!A) return;
	FTrackCursor Cursor;
	double Previous = -1;
	for (int I = 0; I < 50; ++I)
	{
		const FStation S(800.0 * I / 49);
		const auto D = A->StationToDistance(S, EOutOfRangePolicy::Reject, &Cursor);
		const auto Back = A->DistanceToStation(D.Value, EOutOfRangePolicy::Reject, &Cursor);
		Near("T-V-INVERSE status", D.IsOk() && Back.IsOk(), 1, 0);
		Near("Strict monotonicity", D.Value.Value > Previous, 1, 0);
		Near("T-V-INVERSE station", Back.Value.Value, S.Value, 1e-10);
		Previous = D.Value.Value;
	}

	// The horizontal joint lies inside the crest. Reuse a cursor from the straight plan.
	auto Plan = StraightInputs(2, 200);
	Plan[1].Length = 600;
	Plan[1].Type = EHorizontalElementType::Arc;
	Plan[1].StartCurvature = Plan[1].EndCurvature = 0.001;
	const FProfilePointDesc Points[] = {{0, 100, 0}, {200, 104, 80}, {500, 98, 120}, {800, 98, 0}};
	const auto Mixed = FTrackAlignmentBuilder::BuildWithProfile(Plan, Points);
	Near("Mixed build", bool(Mixed), 1, 0);
	if (!Mixed) return;
	for (double X : {560., 440., 240., 200., 160.})
	{
		const FStation S(X);
		const auto D = Mixed->StationToDistance(S, EOutOfRangePolicy::Reject, &Cursor);
		Near("Plan-independent distance", D.Value.Value, A->StationToDistance(S).Value.Value, 0);
		const auto Back = Mixed->DistanceToStation(D.Value, EOutOfRangePolicy::Reject, &Cursor);
		Near("Mixed status", D.IsOk() && Back.IsOk(), 1, 0);
		Near("Profile prefix inverse", Back.Value.Value, X, X == 200 ? 1e-10 : 0);
	}
	for (auto Side : {ETrackSide::Before, ETrackSide::After})
	{
		const auto K = Mixed->EvaluateCurvature(FStation(200), Side, EOutOfRangePolicy::Reject, &Cursor);
		Near("Plan joint", K.Value.Horizontal, Side == ETrackSide::Before ? 0 : 0.001, 0);
		Near("Crest across joint", K.Value.Vertical, -0.0005, 1e-15);
	}

	FProfileElement Curve{};
	Curve.Length = 80;
	Curve.StartGrade = -0.02;
	Curve.GradeRate = 0.0005;
	const auto Limited = ProfileMath::InverseForTest(Curve, 40, 1);
	Near("Newton cap", Limited.Status == ETrackStatus::NotConverged, 1, 0);
	Near("Newton estimate", Limited.Value, 40 - 0.0026665066895195, 1e-6);
	const auto Mid = ProfileMath::Inverse(Curve, 80.005333013379039 / 2);
	Near("Newton converged", Mid.IsOk(), 1, 0);
	Near("Newton midpoint", Mid.Value, 40, 1e-10);
}

template<class Report>
void ProfileValidation(Report Near)
{
	using E = EProfileError;
	auto Reject = [&](const char* Label, const std::vector<FProfilePointDesc>& Points, E Expected, double Limit = 0)
	{
		E Error = E::None;
		const auto A = ProfileFixture(800, Points, Limit, &Error);
		Near(Label, !A && Error == Expected, 1, 0);
	};
	E BreakError = E::None;
	const auto Break = ProfileFixture(200, {{0, 0, 0}, {100, 2, 0}, {200, 0, 0}}, 0, &BreakError);
	Near("V2 break", !Break && BreakError == E::GradeBreak, 1, 0);
	Reject("V5 overlap", {{0, 100, 0}, {200, 104, 240}, {500, 98, 400}, {800, 98, 0}}, E::VerticalCurveOverlap);
	Reject("V6 end", {{0, 100, 0}, {200, 104, 80}, {500, 98, 120}, {790, 98, 0}}, E::ProfileCoverage);
	Reject("Missing", {{0, 0, 0}}, E::MissingData);
	Reject("Coverage start", {{1, 0, 0}, {800, 0, 0}}, E::ProfileCoverage);
	Reject("Duplicate", {{0, 0, 0}, {0, 0, 0}, {800, 0, 0}}, E::NonMonotonicStations);
	Reject("Decreasing", {{0, 0, 0}, {300, 0, 0}, {200, 0, 0}, {800, 0, 0}}, E::NonMonotonicStations);
	Reject("Grade limit", {{0, 0, 0}, {800, -400, 0}}, E::GradeSanity);
	Reject("Negative length", {{0, 0, 0}, {100, 0, -1}, {800, 0, 0}}, E::InvalidCurveLength);
	Reject("Endpoint curve", {{0, 0, 1}, {800, 0, 0}}, E::InvalidCurveLength);
	Reject("Overrun", {{0, 0, 0}, {700, 0, 201}, {800, 0, 0}}, E::VerticalCurveOverlap);
	Reject("Break policy", {{0, 0, 0}, {800, 0, 0}}, E::InvalidPolicy, -1);
	for (double X : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
	{
		Reject("Station", {{0, 0, 0}, {X, 0, 0}}, E::NonFinite);
		Reject("Elevation", {{0, X, 0}, {800, 0, 0}}, E::NonFinite);
		Reject("Length", {{0, 0, 0}, {100, 0, X}, {800, 0, 0}}, E::NonFinite);
		Reject("Policy", {{0, 0, 0}, {800, 0, 0}}, E::NonFinite, X);
	}
}

template<class Report>
void ProfileRange(Report Near)
{
	const auto A = ProfileV4();
	Near("Range build", bool(A), 1, 0);
	if (!A) return;
	using E = ETrackStatus;
	constexpr auto Clamp = EOutOfRangePolicy::Clamp;
	for (double X : {-1., 801.})
	{
		Near("Reject station", A->StationToDistance(FStation(X)).Status == E::OutOfRange, 1, 0);
		Near("Reject distance", A->DistanceToStation(FTrackDistance(X)).Status == E::OutOfRange, 1, 0);
		const auto D = A->StationToDistance(FStation(X), Clamp);
		const auto S = A->DistanceToStation(FTrackDistance(X), Clamp);
		Near("Clamp status", D.Status == E::Clamped && S.Status == E::Clamped, 1, 0);
		Near("Clamp distance", D.Value.Value, X < 0 ? 0 : A->GetLength3D().Value, 0);
		Near("Clamp station", S.Value.Value, X < 0 ? 0 : 800, 0);
	}
	for (double X : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
	{
		Near("Invalid elevation", A->EvaluateElevation(FStation(X), Clamp).Status == E::InvalidInput, 1, 0);
		Near("Invalid gradient", A->EvaluateGradient(FStation(X)).Status == E::InvalidInput, 1, 0);
		Near("Invalid station", A->StationToDistance(FStation(X), Clamp).Status == E::InvalidInput, 1, 0);
		Near("Invalid distance", A->DistanceToStation(FTrackDistance(X), Clamp).Status == E::InvalidInput, 1, 0);
	}
	Near("Station tolerance", A->StationToDistance(FStation(-1e-12)).IsOk(), 1, 0);
	Near("Distance tolerance", A->DistanceToStation(A->GetLength3D() + 1e-12).IsOk(), 1, 0);
}

template<class Report>
void ProfilePrecision(Report Near)
{
	// 10,000 constant grades of ±0.025. Each 20 m interval is one fifth of V1.
	std::vector<FProfilePointDesc> Points;
	for (int I = 0; I <= 10000; ++I)
		Points.push_back({20.0 * I, 90000.0 + 0.5 * (I % 2), 0});
	const auto A = ProfileFixture(200000, Points, 0.05);
	const auto Tiny = ProfileFixture(100, {{0, 0, 0}, {50, 1.25, 100}, {100, 2.500000000001, 0}});
	Near("Precision build", A && Tiny, 1, 0);
	if (!A || !Tiny) return;
	const double Expected = 2000 * 100.031245118712783;
	Near("Compensated distance", A->GetLength3D().Value, Expected, 4 * (std::nextafter(Expected, 1e6) - Expected));
	const double Height = 90000.1925;
	Near("Large elevation", A->EvaluateElevation(FStation(199992.3)).Value, Height,
		4 * (std::nextafter(Height, 1e6) - Height));
	Near("Long inverse", A->DistanceToStation(FTrackDistance(Expected * 0.99995)).Value.Value, 199990, 1e-10);
	// The height perturbation changes the arc length by less than 1e-12 m.
	Near("Near-constant parabola", Tiny->GetLength3D().Value, 100.031245118712783, 1e-10);
}
}

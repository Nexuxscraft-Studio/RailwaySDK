#pragma once

#include "TrackCore/TrackAlignmentBuilder.h"
#include "TrackCore/TrackHorizontalBuilder.h"
#include <array>
#include <bit>
#include <cmath>

namespace Railway::Track::Tests
{
inline FTrackAlignmentDesc BuilderFixture(double L = 200)
{
	FTrackAlignmentDesc D;
	D.Id = "synthetic";
	D.GaugeParams = {1,1.1,0.014};
	D.Profile = {{0,0,0},{L,0,0}};
	D.Cant = {{0,0},{L,0}};
	D.Horizontal = {{{1,2},EHorizontalElementType::Straight,L/2,0,0,{},0},
		{{1,1},EHorizontalElementType::Straight,L/2,0,0,{L/2,0},0}};
	return D;
}

template<class Report>
void BuilderReference(Report Near)
{
	using T = EHorizontalElementType;
	auto D = BuilderFixture(370);
	D.Horizontal = {{{1,5},T::Straight,100,0,0,{},0},{{1,4},T::Clothoid,60,0,.005,{},0},
		{{1,3},T::Arc,50,.005,.005,{},0},{{1,2},T::Clothoid,60,.005,0,{},0},{{1,1},T::Straight,100,0,0,{},0}};
	D.Profile = {{0,10,0},{370,17.4,0}};
	D.Cant = {{0,0},{100,0},{160,.055},{210,.055},{270,0},{370,0}};
	FTrackBuildReport R;
	FTrackValidationPolicy Policy;
	Policy.bRequireCurvatureContinuity = true;
	const auto A = FTrackAlignmentBuilder::Build(D, Policy, R);
	Near("J1 G2 chain", A && R.Issues.empty() && A->GetCurvatureJumps().empty(), 1, 0);
	if (!A) return;
	Near("J1 length", A->GetLength3D().Value, 370*std::hypot(1.,.02), 1e-11);
	Near("unknown ID", A->FindElementById({2,1}).Status == ETrackStatus::InvalidInput, 1, 0);
	// VALIDATION_AND_TESTS 3.5, independent 50-digit integration.
	struct FEnd { double S, X, Y, Heading, K; };
	constexpr FEnd Ends[] = {{100,100,0,0,0},{160,159.865140552005603,2.995182021777425,.15,.005},
		{210,207.861182519015857,16.537198808408865,.40,.005},{270,260.463226247245340,45.274477111484083,.55,0},
		{370,345.715678453195915,97.543200004549999,.55,0}};
	int I = 0;
	for (auto E : Ends)
	{
		const FStation S(E.S);
		const auto B = A->EvaluateTrackFrame(S,ETrackSide::Before);
		const auto C = A->EvaluateTrackFrame(S);
		Near("J1 status", B.IsOk() && C.IsOk(), 1, 0);
		Near("J1 ID", A->FindElementById(D.Horizontal[I].Id).Value.Index, I, 0);
		Near("J1 before", B.Value.HorizontalElement, I, 0);
		Near("J1 after", C.Value.HorizontalElement, I == 4 ? I : I+1, 0);
		++I;
		const FTrackVec3 Expected{E.X,E.Y,10+.02*E.S};
		Near("J1 reference", Length(B.Value.ReferencePoint-Expected), 0, 1e-11);
		Near("J1 heading", B.Value.Heading, E.Heading, 1e-13);
		Near("join position", Length(B.Value.ReferencePoint-C.Value.ReferencePoint), 0, 1e-9);
		Near("join heading", B.Value.Heading, C.Value.Heading, 1e-12);
		Near("join tangent", Length(B.Value.Basis.T-C.Value.Basis.T), 0, 1e-12);
		Near("unit tangent", Length(C.Value.Basis.T), 1, 1e-14);
		Near("join curvature before", B.Value.Curvature.Horizontal, E.K, 0);
		Near("join curvature after", C.Value.Curvature.Horizontal, E.K, 0);
		Near("join cant", B.Value.Cant.Height, C.Value.Cant.Height, 1e-14);
		const auto Rails = A->EvaluateLeftRail(S).Value - A->EvaluateRightRail(S).Value;
		Near("rail width", Length(Rails), 1.1, 1e-13);
		Near("rail height", Rails.Z, E.K == 0 ? 0 : .055/std::hypot(1.,.02), 1e-13);
	}
	FTrackCursor Cursor;
	auto Bits = [](double X) { return std::bit_cast<std::uint64_t>(X); };
	auto Fields = [](const FTrackFrame& F)
	{
		return std::array{F.Origin.X,F.Origin.Y,F.Origin.Z,F.ReferencePoint.X,F.ReferencePoint.Y,F.ReferencePoint.Z,
			F.Basis.T.X,F.Basis.T.Y,F.Basis.T.Z,F.Basis.R.X,F.Basis.R.Y,F.Basis.R.Z,F.Basis.U.X,F.Basis.U.Y,F.Basis.U.Z,
			F.Heading,F.Pitch,F.Grade,F.Curvature.Horizontal,F.Curvature.HorizontalRate,F.Curvature.Vertical,
			F.Cant.Height,F.Cant.Angle,F.Cant.Gradient,F.Distance.Value,F.Station.Value};
	};
	bool Same = true;
	for (int J = 1000; J >= 0; --J)
	{
		const FStation S(.37*J);
		const auto B = A->EvaluateTrackFrame(S);
		const auto C = A->EvaluateTrackFrame(S,ETrackSide::After,EOutOfRangePolicy::Reject,&Cursor);
		Same = Same && B.IsOk() && C.IsOk() && B.Value.HorizontalElement == C.Value.HorizontalElement &&
			B.Value.ProfileElement == C.Value.ProfileElement && B.Value.CantInterval == C.Value.CantInterval;
		const auto X = Fields(B.Value), Y = Fields(C.Value);
		for (std::size_t N = 0; N < X.size(); ++N) Same = Same && Bits(X[N]) == Bits(Y[N]);
	}
	Near("T-R-2 reverse cursor", Same, 1, 0);
	auto SampleDesc = D;
	SampleDesc.Profile = {{0,0,0},{180,1,40},{370,0,0}};
	SampleDesc.Cant = {{0,0},{95,0},{155,.055},{215,.055},{275,0},{370,0}};
	const auto Sample = FTrackAlignmentBuilder::Build(SampleDesc, Policy, R);
	Near("sampling fixture", bool(Sample), 1, 0);
	if (!Sample) return;
	std::vector<FStation> Stations;
	Near("T-API-3 sample", Sample->SampleStations(FStation(10),FStation(360),.001,10,Stations) == ETrackStatus::Ok,1,0);
	for (double Joint : {10.,95.,100.,155.,160.,200.,210.,215.,270.,275.,360.})
	{
		bool Found = false;
		for (auto S : Stations) Found |= S == FStation(Joint);
		Near("sample boundary",Found,1,0);
	}
	for (std::size_t J = 1; J < Stations.size(); ++J)
	{
		const auto L = Stations[J-1], H = Stations[J];
		auto Point = [&](FStation S){ return Sample->EvaluateReferencePosition(S).Value; };
		const auto Error = Length(Point(L+(H-L)*.5) - (Point(L)+Point(H))*.5);
		Near("sample chord",H > L && H-L <= 10 && Error <= .001,1,0);
	}
	std::vector<FTrackFrame> Frames(Stations.size());
	std::vector<ETrackStatus> Status(Stations.size());
	std::vector<ETrackSide> Sides(Stations.size(),ETrackSide::After);
	for (int Pass = 0; Pass < 2; ++Pass)
	{
		if (Pass)
		{
			for (std::size_t J = 0; J < Stations.size(); ++J)
			{
				std::swap(Stations[J], Stations[(J*37+7)%Stations.size()]);
				if (J%2) Sides[J] = ETrackSide::Before;
			}
		}
		Near("batch status", Sample->EvaluateTrackFrames(Stations,Sides,Frames,Status) == ETrackStatus::Ok,1,0);
		bool Equal = true;
		for (std::size_t J = 0; J < Stations.size(); ++J)
		{
			const auto S = Stations[J];
			const auto Side = Sides[J];
			auto Single = Sample->EvaluateTrackFrame(S,Side).Value;
			const auto X = Fields(Frames[J]), Y = Fields(Single);
			Equal &= Status[J] == ETrackStatus::Ok && Single.HorizontalElement == Frames[J].HorizontalElement
				&& Single.ProfileElement == Frames[J].ProfileElement && Single.CantInterval == Frames[J].CantInterval;
			Single.Origin = Sample->EvaluatePosition(S).Value;
			Single.ReferencePoint = Sample->EvaluateReferencePosition(S).Value;
			Single.Basis = Sample->EvaluateOrientation(S,Side).Value;
			Single.Cant = Sample->EvaluateCant(S,Side).Value;
			Single.Curvature = Sample->EvaluateCurvature(S,Side).Value;
			Single.Heading = Sample->EvaluateHeading(S,Side).Value;
			Single.Pitch = Sample->EvaluatePitch(S,Side).Value;
			Single.Grade = Sample->EvaluateGradient(S,Side).Value;
			Single.Distance = Sample->StationToDistance(S).Value;
			const auto Z = Fields(Single);
			for (std::size_t N = 0; N < X.size(); ++N)
				Equal &= Bits(X[N]) == Bits(Y[N]) && Bits(Y[N]) == Bits(Z[N]);
		}
		Near("T-API-2/4/6 frame equivalence",Equal,1,0);
	}
	Near("batch mismatch",Sample->EvaluateTrackFrames(Stations,{},{},Status) == ETrackStatus::InvalidInput,1,0);
	Near("invalid spacing",Sample->SampleStations(FStation(),FStation(1),.01,0,Stations) == ETrackStatus::InvalidInput,1,0);
	D.StartPosition = {200000,-200000};
	D.StartHeading = .7;
	const auto Offset = FTrackAlignmentBuilder::Build(D, Policy, R);
	Near("offset chain", bool(Offset), 1, 0);
	if (!Offset) return;
	const auto E = Ends[4];
	const FTrackVec2 P{200000+(E.X*std::cos(.7)-E.Y*std::sin(.7)),-200000+(E.X*std::sin(.7)+E.Y*std::cos(.7))};
	const auto F = Offset->EvaluateTrackFrame(FStation(370),ETrackSide::After,EOutOfRangePolicy::Reject,&Cursor);
	Near("offset XY", Length(FTrackVec2{F.Value.Origin.X,F.Value.Origin.Y}-P), 0, 4*std::ldexp(1.,-35));
	Near("offset heading", F.Value.Heading, 1.25, 1e-13);
}

template<class Report>
void BuilderLongChain(Report Near)
{
	auto D = BuilderFixture(56250);
	D.Horizontal.clear();
	constexpr double Lengths[] = {80,100,120,150};
	constexpr double Curves[] = {.0025,0,-.004,.00125,-.0025,0};
	using T = EHorizontalElementType;
	double K = 0;
	for (std::uint64_t I = 0; I < 600; ++I)
	{
		const double End = I%3 == 0 ? Curves[I/3%6] : K;
		const T Type = I%3 == 0 ? T::Clothoid : (K == 0 ? T::Straight : T::Arc);
		D.Horizontal.push_back({{2,I},Type,Lengths[I%4]/(I%3 == 2 ? 2 : 1),K,End,{},0});
		K = End;
	}
	FTrackBuildReport R;
	const auto A = FTrackAlignmentBuilder::Build(D, {}, R);
	Near("T-LONG-1 build", bool(A), 1, 0);
	if (!A) return;
	Near("T-LONG-1 length", A->GetHorizontalLength(), 56250, 0);
	const auto F = A->EvaluateTrackFrame(FStation(56250)).Value;
	Near("T-LONG-1 endpoint", Length(F.Origin-FTrackVec3{2604.525576327,-1429.937919030,0}), 0, 1e-8);
	Near("T-LONG-1 heading", F.Heading, -.7610087712816541, 1e-12);
	std::uint32_t Seed = 38;
	std::array<FTrackProjection,8> Results{};
	std::int32_t Count = 0;
	for (int I = 0; I < 1000; ++I)
	{
		Seed = 1664525u*Seed + 1013904223u;
		const double S = 56250. * Seed / 4294967296.;
		const auto Q = A->EvaluateReferencePosition(FStation(S));
		const auto Status = A->ProjectPoint(Q.Value, {}, Results, Count);
		Near("T-LONG-1 global projection", Q.IsOk() && Status == ETrackStatus::Ok && Count > 0, 1, 0);
		Near("T-LONG-1 station", Results[0].Station.Value, S, 1e-9);
	}
	D = BuilderFixture(100000);
	D.Horizontal.clear();
	for (std::uint64_t I = 0; I < 10000; ++I) D.Horizontal.push_back({{1,I},T::Straight,10,0,0,{},0});
	const auto Long = FTrackAlignmentBuilder::Build(D, {}, R);
	Near("T-LONG-2 build", bool(Long), 1, 0);
	if (!Long) return;
	Near("T-LONG-2 endpoint", Long->EvaluatePlanPosition(FStation(100000)).Value.X, 100000, 1e-8);
	for (int I = 0; I < 10000; ++I)
		Near("T-LONG-2 prefix", Long->GetElement(I).Value.StartStation.Value, 10.*I, 1e-9);
	Near("T-LONG-3 projected", Long->ProjectPoint({99995,-4,1}, {}, Results, Count) == ETrackStatus::Ok && Count == 1, 1, 0);
	Near("T-LONG-3 station", Results[0].Station.Value, 99995, 1e-9);
	// Identical summands give an independent, single-rounded prefix reference.
	D = BuilderFixture(100);
	D.Horizontal.clear();
	for (std::uint64_t I = 0; I < 1000; ++I) D.Horizontal.push_back({{1,I},T::Straight,.1,0,0,{},0});
	const auto B = FTrackAlignmentBuilder::Build(D, {}, R);
	Near("fractional build", bool(B), 1, 0);
	if (!B) return;
	bool Exact = B->GetHorizontalLength() == 100;
	for (int I = 0; I < 1000; ++I) Exact = Exact && B->GetElement(I).Value.StartStation.Value == .1*I;
	Near("T-J-STATIONS compensated prefixes", Exact, 1, 0);
}

template<class Report>
void BuilderValidation(Report Near)
{
	using T = EHorizontalElementType;
	using Code = ETrackIssueCode;
	using Severity = ETrackIssueSeverity;
	FTrackBuildReport R;
	FTrackValidationPolicy Policy;
	auto D = BuilderFixture();
	auto Build = [&]() { return FTrackAlignmentBuilder::Build(D, Policy, R); };
	auto Has = [&](Code C, double S, Severity Level)
	{
		for (const auto& Issue : R.Issues)
			if (Issue.Code == C && (S < 0 || Issue.Station == S) && Issue.Severity == Level) return true;
		return false;
	};
	auto Reject = [&](const char* Name, Code C, double S = -1)
	{
		Near(Name, !Build() && R.HasErrors() && Has(C,S,Severity::Error), 1, 0);
		D = BuilderFixture();
	};
	D.bDeriveStartPoses = false;
	D.Horizontal[1].Id = D.Horizontal[0].Id;
	D.Horizontal.push_back({{1,3},T::Straight,100,0,0,{200,.001},1e-6});
	D.Profile.back().Station = D.Cant.back().Station = 300;
	Near("ID error preserves next join diagnostics", !Build() && R.Issues.size() == 3 &&
		Has(Code::ElementId,100,Severity::Error) && Has(Code::PositionGap,200,Severity::Error) &&
		Has(Code::HeadingKink,200,Severity::Error), 1, 0);

	FHorizontalElement Spiral;
	Spiral.Type = T::Clothoid;
	Spiral.Length = 10;
	Near("missing knots", std::isnan(PlanPosition(Spiral,0).X), 1, 0);
	BuildClothoidKnots(Spiral);
	for (double U : {-1.,11.,std::numeric_limits<double>::quiet_NaN(),-HUGE_VAL,HUGE_VAL})
		Near("invalid local station", std::isnan(PlanPosition(Spiral,U).X), 1, 0);

	D = BuilderFixture();
	D.bDeriveStartPoses = false;
	D.Horizontal[1].StartPosition.Y = 1e-7;
	Near("sub-tolerance explicit gap", bool(Build()), 1, 0);
	D.Horizontal[1].StartPosition.Y = .001;
	Reject("position gap", Code::PositionGap, 100);
	D.bDeriveStartPoses = false;
	D.Horizontal[1].StartHeading = 1e-6;
	Reject("heading kink", Code::HeadingKink, 100);
	D.bDeriveStartPoses = false;
	D.Horizontal[1].StartHeading = 6.283185307179586;
	Near("heading modulo turn", bool(Build()), 1, 0);
	D = BuilderFixture();
	D.Horizontal[1] = {{1,1},T::Arc,100,-.005,-.005,{},0};
	const auto A = Build();
	Near("default permits jump", A && R.Issues.empty() && A->GetCurvatureJumps().size() == 1, 1, 0);
	if (A && !A->GetCurvatureJumps().empty())
	{
		Near("jump station", A->GetCurvatureJumps()[0].Station.Value, 100, 0);
		Near("signed jump", A->GetCurvatureJumps()[0].Delta, -.005, 0);
		Near("before jump", A->EvaluateCurvature(FStation(100),ETrackSide::Before).Value.Horizontal, 0, 0);
		Near("after jump", A->EvaluateCurvature(FStation(100)).Value.Horizontal, -.005, 0);
	}
	Policy.bRequireCurvatureContinuity = true;
	Near("optional G2", Build() && Has(Code::CurvatureJump,100,Severity::Warning), 1, 0);
	Policy.MaxCurvatureJump = .005;
	Near("G2 threshold", Build() && R.Issues.empty(), 1, 0);
	Policy = {};
	D.Horizontal[0] = {{1,2},T::Arc,100,.005,.005,{},0};
	const auto B = Build();
	Near("opposing curves", bool(B), 1, 0);
	if (B)
	{
		const auto F = B->EvaluateTrackFrame(FStation(200)).Value;
		Near("opposing arcs X", F.Origin.X, 400*std::sin(.5), 1e-11);
		Near("opposing arcs Y", F.Origin.Y, 400*(1-std::cos(.5)), 1e-11);
		Near("opposing arcs heading", F.Heading, 0, 1e-13);
	}
	D = BuilderFixture();
	D.Profile = {{0,0,0},{100,1,0},{200,0,0}};
	Reject("grade break", Code::GradeBreak, 100);
	D.Profile = {{0,0,0},{100,1,0},{200,0,0}};
	Policy.MaxGradeBreak = .02;
	const auto C = Build();
	Near("allowed grade break", bool(C), 1, 0);
	if (C)
	{
		Near("incoming grade", C->EvaluateGradient(FStation(100),ETrackSide::Before).Value, .01, 0);
		Near("outgoing grade", C->EvaluateGradient(FStation(100)).Value, -.01, 0);
	}
	Policy = {};
	D.Profile[1].VerticalCurveLength = 100;
	D.Cant = {{0,0},{100,.05},{200,0}};
	Policy.bCheckCantGradientContinuity = true;
	const auto Curve = Build();
	Near("continuous crest and cant ramp", Curve && Has(Code::CantGradientJump,100,Severity::Warning), 1, 0);
	if (Curve)
	{
		for (auto Side : {ETrackSide::Before,ETrackSide::After})
		{
			for (double S : {50.,100.,150.})
			{
				const auto F = Curve->EvaluateTrackFrame(FStation(S),Side).Value;
				Near("crest elevation", F.Origin.Z, S == 100 ? .75 : .5, 1e-14);
				Near("crest grade", F.Grade, .0002*(100-S), 1e-14);
				Near("continuous cant", F.Cant.Height, S == 100 ? .05 : .025, 1e-14);
			}
		}
	}
	Policy = {};
	D.Profile = {{0,0,0},{100,1,0},{100,2,0},{200,3,0}};
	Reject("elevation step", Code::NonMonotonicStations, 100);
	D.Cant = {{0,0},{100,0},{100,.05},{200,.05}};
	Reject("cant step", Code::NonMonotonicStations, 100);
	D.Profile.back().Station = 190;
	Reject("profile ends early", Code::ProfileCoverage, 190);
	D.Cant.front().Station = 10;
	Reject("cant starts late", Code::CantCoverage, 10);
	D.Profile = {{0,0,0},{80,1,100},{120,1,100},{200,0,0}};
	Reject("overlap", Code::VerticalCurveOverlap);
	D.Cant[1].Cant = 1.1;
	Reject("cant width", Code::CantExceedsWidth, 200);
	D.Profile.back().Elevation = -100;
	Reject("grade sanity", Code::GradeSanity);
	for (auto Gauge : {FTrackGaugeDesc{1,1,0},FTrackGaugeDesc{0,1,0},FTrackGaugeDesc{1,1.1,-.01}})
	{
		D.GaugeParams = Gauge;
		Reject("gauge parameters", Code::GaugeParameters);
	}
	D.StartPosition = {1e8,0};
	Reject("position plausibility", Code::PoseSanity, 0);
	D.StartHeading = 1e18;
	Reject("heading plausibility", Code::PoseSanity, 0);
	D.Horizontal[1].Type = T::Clothoid;
	Near("constant spiral", Build() && Has(Code::EqualCurvatureClothoid,100,Severity::Warning), 1, 0);
	D = BuilderFixture();
	D.Horizontal.clear();
	Reject("no geometry", Code::MissingData);
	D.Profile.resize(1);
	Reject("one PVI", Code::MissingData);
	D.Cant.clear();
	Reject("missing cant", Code::MissingData);
	D.Horizontal[1].Id = {};
	Reject("invalid ID", Code::ElementId, 100);
	D.Horizontal[1].Id = D.Horizontal[0].Id;
	Reject("duplicate ID", Code::ElementId, 100);
	for (double L : {0.,-1.})
	{
		D.Horizontal[1].Length = L;
		Reject("invalid length", Code::NonPositiveLength, 100);
	}
	D.Horizontal[0].EndCurvature = .01;
	Reject("curved straight", Code::TypeCurvatureMismatch, 0);
	D.Horizontal[0].Type = T::Arc;
	Reject("zero arc", Code::TypeCurvatureMismatch, 0);
	D.Horizontal[0] = {{1,2},T::Arc,100,.01,.02,{},0};
	Reject("varying arc", Code::TypeCurvatureMismatch, 0);
	D.Horizontal[0] = {{1,2},T::Arc,100,2,2,{},0};
	Reject("curvature sanity", Code::CurvatureSanity, 0);
	D.Horizontal[0] = {{1,2},T::Clothoid,100,0,.65,{},0};
	Reject("spiral bound", Code::ClothoidTooLong, 0);

	D.Horizontal[1].Id = D.Horizontal[0].Id;
	D.Profile.front().Station = 10;
	D.Cant.back().Station = 190;
	Near("three independent errors", !Build() && R.Issues.size() == 3 &&
		R.Issues[0].Code == Code::ProfileCoverage && R.Issues[1].Code == Code::ElementId &&
		R.Issues[2].Code == Code::CantCoverage, 1, 0);

	D = BuilderFixture();
	D.Horizontal[1] = {{1,1},T::Arc,100,.005,.005,{},0};
	D.Profile[1].Elevation = 4;
	D.Cant = {{0,0},{80,0},{150,-.05},{200,-.05}};
	Policy.MinRadius = 250;
	Policy.MaxGrade = .01;
	Policy.MaxCant = .04;
	Policy.bWarnCantRampTransitionMismatch = true;
	Near("operational warnings permit build", bool(Build()), 1, 0);
	for (Code Rule : {Code::RadiusBelowRule,Code::GradeAboveRule,Code::CantAboveRule,
		Code::CantSignMismatch,Code::CantRampTransitionMismatch})
		Near("operational rule", Has(Rule,-1,Severity::Warning), 1, 0);
	Policy.ExpectedGauge = 1.435;
	Reject("gauge rule", Code::GaugeMismatchRule);
}
}

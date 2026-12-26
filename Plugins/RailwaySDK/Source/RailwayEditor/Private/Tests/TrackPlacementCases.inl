#pragma once

// Cases for EditCore/TrackPlacement without engine types, so that they also run in a small program.
// References: closed formulas, and an integration of the curvature with Simpson's rule that shares no code with the product.

#include "EditCore/TrackPlacement.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

namespace Railway::Edit::Tests
{
struct FCheck
{
	std::function<void(const std::string&, double, double, double)> Near;
	void True(const std::string& Label, bool bValue) const { Near(Label, bValue ? 1 : 0, 1, 0); }
};

struct FReferencePose { double X = 0, Y = 0, H = 0; };

/** Position at the arc length S of a chain of elements. */
inline FReferencePose Integrate(FReferencePose P, const std::vector<FHorizontalElementDesc>& Elements, double S = 1e300)
{
	for (const auto& E : Elements)
	{
		const double L = (std::min)(E.Length, S), Rate = (E.EndCurvature - E.StartCurvature) / E.Length;
		if (L <= 0) break;
		const int N = 400;
		const double D = L / N;
		const auto Heading = [&](double T) { return P.H + E.StartCurvature * T + Rate * T * T / 2; };
		double X = 0, Y = 0;
		for (int I = 0; I <= 2 * N; ++I)
		{
			const double W = I == 0 || I == 2 * N ? 1 : I % 2 ? 4 : 2, A = Heading(I * D / 2);
			X += W * std::cos(A);
			Y += W * std::sin(A);
		}
		P = {P.X + X * D / 6, P.Y + Y * D / 6, Heading(L)};
		S -= L;
	}
	return P;
}
inline double LengthOf(const FPart& P) { double L = 0; for (const auto& E : P.Elements) L += E.Length; return L; }

inline FPlanRequest Request(EMode Mode, FTrackVec2 Target)
{
	FPlanRequest Q;
	Q.Mode = Mode;
	Q.Target = Target;
	Q.Start.Position = {100, 50};
	Q.Start.Heading = 0;
	return Q;
}
inline bool Has(const FPart& P, EIssue Code) { return std::any_of(P.Issues.begin(), P.Issues.end(), [Code](const FIssue& I) { return I.Code == Code; }); }

/** Builds the part with the real builder of RailwayTrack. */
inline std::shared_ptr<const FTrackAlignment> BuildPart(const FTrackAlignmentDesc& Desc)
{
	FTrackBuildReport Report;
	return FTrackAlignmentBuilder::Build(Desc, {}, Report);
}
inline FNewId Ids() { return [N = 0]() mutable { return FTrackElementId{1, std::uint64_t(++N)}; }; }
inline const FTrackGaugeDesc Narrow{1.0, 1.065, 0.014};

inline void Ends(const FCheck& C, const std::string& Label, const FPart& P)
{
	const auto R = Integrate({P.Start.Position.X, P.Start.Position.Y, P.Start.Heading}, P.Elements);
	C.Near(Label + " end x", P.End.Position.X, R.X, 1e-7);
	C.Near(Label + " end y", P.End.Position.Y, R.Y, 1e-7);
	C.Near(Label + " end heading", WrapAngle(P.End.Heading - R.H), 0, 1e-11);
	C.Near(Label + " length", P.Length, LengthOf(P), 1e-9);
}

inline void Straights(const FCheck& C)
{
	auto Q = Request(EMode::Straight, {160, 80});
	Q.bHasDirection = false;
	auto P = MakePlan(Q); // free start: 60 / 30
	C.True("Free straight", P.IsValid() && P.Elements.size() == 1);
	C.Near("Free straight length", P.Length, std::sqrt(4500.), 1e-9);
	C.Near("Free straight heading", P.End.Heading, std::atan(0.5), 1e-12);
	C.Near("Free straight end", P.End.Position.X, 160, 1e-9);
	Q.Length = 25;
	C.Near("Numeric length", MakePlan(Q).Length, 25, 0);
	Q = Request(EMode::Straight, {160, 80});
	C.Near("With direction the target is projected", MakePlan(Q).Length, 60, 1e-9);
	C.Near("Direction stays", MakePlan(Q).End.Position.Y, 50, 1e-9);
	Q.LengthStep = 25;
	C.Near("Rounded length", MakePlan(Q).Length, 50, 1e-9);
	Q.Target = {20, 50};
	C.True("Behind", Has(MakePlan(Q), EIssue::Behind) && !MakePlan(Q).IsValid());
	Q.Length = std::nan("");
	C.True("Not finite", !MakePlan(Q).IsValid());
	Q.Length = -4;
	C.True("Negative length", Has(MakePlan(Q), EIssue::TooShort));

	// Behind a curve: the transition returns to zero first.
	Q = Request(EMode::Straight, {});
	Q.Start.Curvature = 1. / 200;
	Q.Length = 40;
	P = MakePlan(Q);
	C.True("Transition before straight", P.IsValid() && P.Elements.size() == 2 && P.Elements[0].Type == EHorizontalElementType::Clothoid);
	C.Near("Straight keeps its length", P.Length, 70, 1e-9);
	Ends(C, "Curve to straight", P);
	Q.bAutoTransitions = false;
	P = MakePlan(Q);
	C.True("Without transitions the step is reported", P.IsValid() && P.Elements.size() == 1 && Has(P, EIssue::CurvatureJump));
}

inline void Curves(const FCheck& C)
{
	for (const double Side : {-1., 1.})
	{
		auto Q = Request(EMode::Curve, {});
		Q.bAutoTransitions = false;
		Q.Radius = 250;
		Q.Side = Side < 0 ? ESide::Left : ESide::Right;
		Q.Angle = K_Pi / 3;
		auto P = MakePlan(Q);
		C.True("Arc", P.IsValid() && P.Elements.size() == 1);
		C.Near("Arc x", P.End.Position.X, 100 + 250 * std::sin(K_Pi / 3), 1e-9);
		C.Near("Arc y", P.End.Position.Y, 50 + Side * 250 * (1 - std::cos(K_Pi / 3)), 1e-9);
		C.Near("Arc curvature", P.End.Curvature, Side / 250, 1e-15);
		C.Near("Arc length", P.Length, 250 * K_Pi / 3, 1e-10);
		// The target decides side and length.
		Q.Side = ESide::FromTarget;
		Q.Angle = {};
		Q.Target = {100 + 260 * std::sin(0.4), 50 + Side * (250 - 260 * std::cos(0.4))}; // outside the circle, same angle
		P = MakePlan(Q);
		C.Near("Length from the target", P.Length, 100, 1e-9);
		// The arc through a point: R = (x² + y²) / 2y
		Q.bRadiusFromTarget = true;
		Q.Target = {180, 50 + Side * 20};
		P = MakePlan(Q);
		C.Near("Radius through the target", 1 / std::abs(P.End.Curvature), (80. * 80 + 20 * 20) / 40, 1e-6);
		C.Near("Ends in the target x", P.End.Position.X, 180, 1e-6);
		C.Near("Ends in the target y", P.End.Position.Y, 50 + Side * 20, 1e-6);
		// The same with a transition in front.
		Q.bAutoTransitions = true;
		P = MakePlan(Q);
		C.True("Transition and arc", P.IsValid() && P.Elements.size() == 2);
		Ends(C, "Transition and arc", P);
		C.Near("Also ends in the target x", P.End.Position.X, 180, 1e-6);
		C.Near("Also ends in the target y", P.End.Position.Y, 50 + Side * 20, 1e-6);
	}
	auto Q = Request(EMode::Curve, {150, 50});
	C.True("Target on the tangent", Has(MakePlan(Q), EIssue::NoSide));
	Q.Target = {150, 60};
	Q.bHasDirection = false;
	C.True("Curve without direction", Has(MakePlan(Q), EIssue::NeedsDirection));
	Q.bHasDirection = true;
	Q.Length = Q.Angle = 1;
	C.True("Length and angle", Has(MakePlan(Q), EIssue::Contradiction));
	Q.Angle = {};
	Q.Length = 2000;
	C.True("More than a circle", Has(MakePlan(Q), EIssue::FullCircle));
	Q.Length = 10;
	Q.Radius = 0.5;
	C.True("Radius below 1 m", Has(MakePlan(Q), EIssue::Radius));
	Q.Radius = 0;
	C.True("No radius", !MakePlan(Q).IsValid());
	Q.Radius = 300;
	Q.TransitionLength = 0;
	C.True("Transition length", Has(MakePlan(Q), EIssue::Transition));

	// Curve to counter-curve: two transitions in one, same rate.
	Q = Request(EMode::Curve, {});
	Q.Start.Curvature = 1. / 300;
	Q.Side = ESide::Left;
	Q.Length = 50;
	auto P = MakePlan(Q);
	C.Near("Transition to the counter-curve", P.Elements[0].Length, 60, 1e-9);
	Ends(C, "Counter-curve", P);
	// Compound curve
	Q.Side = ESide::Right;
	Q.Radius = 150;
	P = MakePlan(Q);
	C.Near("Transition between two curves", P.Elements[0].Length, 15, 1e-9);
	Q.Radius = 300;
	C.True("Same curve goes on without transition", MakePlan(Q).Elements.size() == 1);
}

inline void Transitions(const FCheck& C)
{
	auto Q = Request(EMode::Transition, {});
	Q.Side = ESide::Right;
	Q.Radius = 200;
	Q.Length = 40;
	auto P = MakePlan(Q);
	C.True("Clothoid", P.IsValid() && P.Elements.size() == 1 && P.Elements[0].Type == EHorizontalElementType::Clothoid);
	Ends(C, "Clothoid", P);
	// Series of the clothoid: y = L²/6R (1 - (L/2R)²/14 ...), heading L/2R
	C.Near("Clothoid heading", P.End.Heading, 0.1, 1e-14);
	C.Near("Clothoid series y", P.End.Position.Y - 50, 40 * (0.1 / 3 - std::pow(0.1, 3) / 42 + std::pow(0.1, 5) / 1320), 1e-9);
	C.Near("Clothoid series x", P.End.Position.X - 100, 40 * (1 - 0.01 / 10 + 0.0001 / 216), 1e-8);
	Q.Start = P.End;
	Q.bToStraight = true;
	P = MakePlan(Q);
	C.Near("Back to straight", P.End.Curvature, 0, 0);
	Q.Start.Curvature = 0;
	C.True("Nothing to change", Has(MakePlan(Q), EIssue::SameCurvature));
}

inline void Joins(const FCheck& C)
{
	const auto Meets = [&C](const std::string& Label, const FPlanRequest& Q, const FPart& P)
	{
		C.True(Label + " valid", P.IsValid());
		if (!P.IsValid()) return;
		const auto R = Integrate({Q.Start.Position.X, Q.Start.Position.Y, Q.Start.Heading}, P.Elements);
		C.Near(Label + " x", R.X, Q.Join->Position.X, 1e-6);
		C.Near(Label + " y", R.Y, Q.Join->Position.Y, 1e-6);
		C.Near(Label + " heading", WrapAngle(R.H - Q.Join->Heading), 0, 1e-9);
		C.Near(Label + " curvature", P.Elements.back().EndCurvature, Q.Join->Curvature, 1e-15);
		for (std::size_t I = 1; I < P.Elements.size(); ++I)
			C.Near(Label + " no step", P.Elements[I].StartCurvature, P.Elements[I - 1].EndCurvature, 1e-15);
	};
	auto Q = Request(EMode::Straight, {});
	Q.Join = FEnd{{180, 50}, 0};
	auto P = MakePlan(Q);
	Meets("In line", Q, P);
	C.Near("In line length", P.Length, 80, 1e-9);
	Q.Join->Position.Y = 50.01;
	C.True("Not in line", Has(MakePlan(Q), EIssue::JoinNotInLine));
	Q.Join = FEnd{{20, 50}, 0};
	C.True("Behind", Has(MakePlan(Q), EIssue::JoinBehind));

	for (const double Side : {-1., 1.})
	{
		Q = Request(EMode::Curve, {});
		Q.Radius = 100;
		Q.Join = FEnd{{300, 50 + Side * 200}, Side * K_Pi / 2};
		Meets("Quarter with transitions", Q, MakePlan(Q));
		C.True("Straight, transition, arc, transition, straight", MakePlan(Q).Elements.size() == 5);
		Q.bAutoTransitions = false;
		P = MakePlan(Q);
		C.True("Straight, arc, straight", P.IsValid() && P.Elements.size() == 3);
		if (P.Elements.size() == 3) C.Near("Tangent length R tan(a/2)", P.Elements[0].Length, 100, 1e-9);
		Q.bAutoTransitions = true;
		Q.bRadiusFromTarget = true;
		P = MakePlan(Q);
		Meets("Largest radius", Q, P);
		C.True("One straight is used up", P.Elements.size() == 3 || P.Elements.size() == 4);
		Q.bRadiusFromTarget = false;
		Q.Join->Curvature = Side / 150;
		Q.Join->Position.X += 30;
		Meets("Into a curve", Q, MakePlan(Q));
		Q.Start.Curvature = -Side / 180;
		Meets("From a curve into a curve", Q, MakePlan(Q));

		Q = Request(EMode::Curve, {});
		Q.Radius = 190;
		Q.TransitionLength = 10;
		Q.Join = FEnd{{260, 50 + Side * 4}, 0};
		Meets("Shift", Q, MakePlan(Q));
		C.True("Shift by curve and counter-curve", MakePlan(Q).Elements.size() == 7);
		Q.Join->Position.X = 120;
		C.True("Shift without space", Has(MakePlan(Q), EIssue::JoinNoSpace));
	}
	Q = Request(EMode::Curve, {});
	Q.Join = FEnd{{300, 80}, K_Pi};
	C.True("Opposite", Has(MakePlan(Q), EIssue::JoinOpposite));
	Q.Join = FEnd{{110, 60}, K_Pi / 2};
	C.True("Radius does not fit", !MakePlan(Q).IsValid());
	Q.Join = FEnd{{300, 60}, 1e-3};
	C.True("Angle too small for the transitions", !MakePlan(Q).IsValid());
	Q.Join = FEnd{{300, 250}, K_Pi / 2};
	Q.Length = 20;
	C.True("Length and end", Has(MakePlan(Q), EIssue::Contradiction));
}

/** Height by integrating the grade of the description, without the evaluation of RailwayTrack. */
inline double HeightAt(const std::vector<FProfilePointDesc>& P, double S)
{
	std::vector<double> G;
	for (std::size_t I = 1; I < P.size(); ++I) G.push_back((P[I].Elevation - P[I - 1].Elevation) / (P[I].Station - P[I - 1].Station));
	double Z = P[0].Elevation;
	const int N = 20000;
	for (int I = 0; I < N; ++I)
	{
		const double T = S * (I + 0.5) / N;
		double Grade = G[0];
		for (std::size_t J = 1; J + 1 < P.size(); ++J)
		{
			const double L = P[J].VerticalCurveLength, From = P[J].Station - L / 2;
			if (T >= From + L) Grade = G[J];
			else if (T > From) Grade = G[J - 1] + (G[J] - G[J - 1]) * (T - From) / L;
		}
		Z += Grade * S / N;
	}
	return Z;
}

inline void Heights(const FCheck& C)
{
	auto Q = Request(EMode::Straight, {200, 50});
	Q.Start.Elevation = 7;
	Q.Start.Grade = 0.01;
	const auto Plan = MakePlan(Q);
	const auto With = [&Plan](const FHeightRequest& H) { auto P = Plan; MakeProfile(P, H); return P; };
	const auto Check = [&](const std::string& Label, const FPart& P, double Z, double G)
	{
		C.True(Label + " valid", P.IsValid());
		if (!P.IsValid()) return;
		C.Near(Label + " height", HeightAt(P.Profile, P.Length), Z, 1e-6);
		C.Near(Label + " stated height", P.End.Elevation, Z, 1e-9);
		C.Near(Label + " grade", P.End.Grade, G, 1e-9);
		C.Near(Label + " first grade", (P.Profile[1].Elevation - 7) / P.Profile[1].Station, Q.Start.Grade, 1e-9);
		C.True(Label + " builds", BuildPart([&] { auto F = P; MakeCant(F, 0); return ToDesc(F, Narrow, ECantPivot::Centerline, Ids()); }()) != nullptr);
	};
	FHeightRequest H;
	auto P = With(H);
	Check("Same grade", P, 8, 0.01);
	C.True("Same grade needs no curve", P.Profile.size() == 2);
	H.EndGrade = 0.03; // Lv = 40: 7 + 0.01·20 + 0.03·80
	Check("New grade", With(H), 9.6, 0.03);
	H.EndGrade = 0.08;
	C.True("Vertical curve longer than the part", Has(With(H), EIssue::GradeTooShort));
	H.EndGrade = {};
	H.EndElevation = 9.6;
	Check("Grade from height", With(H), 9.6, 0.03);
	H.EndElevation = 8;
	Check("Height on the grade", With(H), 8, 0.01);
	H.EndElevation = 12;
	C.True("Height not reachable", Has(With(H), EIssue::HeightNotReachable));
	H.EndElevation = 7.5;
	H.EndGrade = 0;
	Check("Height and grade", With(H), 7.5, 0);
	H.EndElevation = 8;
	H.EndGrade = 0.01;
	C.True("Height and grade in line", With(H).Profile.size() == 2);
	H.EndElevation = 20;
	C.True("Height and grade not reachable", Has(With(H), EIssue::HeightNotReachable));
	H = {};
	H.VerticalRadius = 0;
	C.True("Vertical radius", !With(H).IsValid());

	// New track: no grade yet.
	Q.Start.Grade = 0;
	const auto Free = MakePlan(Q);
	P = Free;
	H = {};
	H.bHasGrade = false;
	H.EndElevation = 10;
	MakeProfile(P, H);
	C.True("First part has one grade", P.IsValid() && P.Profile.size() == 2);
	C.Near("First grade", P.End.Grade, 0.03, 1e-12);
	H.EndElevation = 80;
	P = Free;
	MakeProfile(P, H);
	C.True("Too steep for RailwayTrack", Has(P, EIssue::GradeLimit));
}

inline void Cants(const FCheck& C)
{
	auto Q = Request(EMode::Curve, {});
	Q.Side = ESide::Left;
	Q.Length = 60;
	auto P = MakePlan(Q);
	MakeCant(P, 0.05);
	C.True("Cant", P.IsValid() && P.Cant.size() == 3);
	C.Near("Sign follows the curve", P.End.Cant, -0.05, 0);
	C.Near("Ramp on the transition", P.Cant[1].Station, 30, 1e-12);
	Q.bAutoTransitions = false;
	P = MakePlan(Q);
	MakeCant(P, 0.05);
	C.True("Cant without transition", Has(P, EIssue::CantNeedsTransition));
	P = MakePlan(Q);
	MakeCant(P, 0);
	C.True("No cant without transition", P.IsValid());
}

/** Track made of several parts, with curve, counter-curve, grades and cant. */
inline FTrackAlignmentDesc Chain(const FCheck& C, std::vector<FPart>& Parts, const FNewId& NewId)
{
	FTrackAlignmentDesc Track;
	FEnd Now{{100, 50}, 0.3, 0, 12, 0, 0};
	const auto Lay = [&](EMode Mode, double Length, double Radius, ESide Side, double Grade)
	{
		FPlanRequest Q;
		Q.Start = Now;
		Q.Mode = Mode;
		Q.Length = Length;
		Q.Radius = Radius;
		Q.Side = Side;
		auto P = MakePlan(Q);
		FHeightRequest H;
		H.bHasGrade = !Parts.empty();
		H.EndGrade = Grade;
		MakeProfile(P, H);
		MakeCant(P, 0.06);
		C.True("Part of the chain", P.IsValid());
		if (Parts.empty()) Track = ToDesc(P, Narrow, ECantPivot::LowRail, NewId);
		else Append(Track, P, NewId);
		Parts.push_back(P);
		Now = P.End;
	};
	Lay(EMode::Straight, 80, 0, ESide::Right, 0.01);
	Lay(EMode::Curve, 120, 200, ESide::Right, 0.025);
	Lay(EMode::Curve, 90, 150, ESide::Left, -0.005);
	Lay(EMode::Straight, 70, 0, ESide::Left, 0);
	return Track;
}

inline void Appends(const FCheck& C)
{
	std::vector<FPart> Parts;
	const auto NewId = Ids();
	const auto Desc = Chain(C, Parts, NewId);
	const auto Track = BuildPart(Desc);
	C.True("Chain builds", Track != nullptr);
	if (!Track) return;
	double S = 0;
	for (const auto& P : Parts)
	{
		S += P.Length;
		const auto F = Track->EvaluateTrackFrame(FStation((std::min)(S, Track->GetHorizontalLength())), ETrackSide::Before).Value;
		C.Near("Joint x", F.ReferencePoint.X, P.End.Position.X, 1e-6);
		C.Near("Joint y", F.ReferencePoint.Y, P.End.Position.Y, 1e-6);
		C.Near("Joint height", F.ReferencePoint.Z, P.End.Elevation, 1e-6);
		C.Near("Joint grade", F.Grade, P.End.Grade, 1e-9);
		C.Near("Joint cant", F.Cant.Height, P.End.Cant, 1e-9);
	}
	// What was confirmed keeps its place and height when more follows: compare the first part with the whole.
	FPart First = Parts[0];
	const auto Alone = BuildPart(ToDesc(First, Narrow, ECantPivot::LowRail, Ids()));
	for (double T = 0; T <= First.Length; T += 7.3)
		C.Near("Height of the first part", Track->EvaluateElevation(FStation(T)).Value, Alone->EvaluateElevation(FStation(T)).Value, 1e-9);

	// Every range cut out of the chain lies where it was.
	for (std::size_t A = 0; A < Desc.Horizontal.size(); ++A)
		for (std::size_t B = A; B < Desc.Horizontal.size(); ++B)
		{
			const auto Cut = BuildPart(Extract(Desc, *Track, A, B));
			C.True("Cut builds " + std::to_string(A) + "-" + std::to_string(B), Cut != nullptr);
			if (!Cut) continue;
			const double S0 = Track->GetElement(std::int32_t(A)).Value.StartStation.Value;
			for (int I = 0; I <= 20; ++I)
			{
				const double T = Cut->GetHorizontalLength() * I / 20;
				const auto X = Cut->EvaluateTrackFrame(FStation(T)).Value, Y = Track->EvaluateTrackFrame(FStation((std::min)(S0 + T, Track->GetHorizontalLength()))).Value;
				// A vertical curve that is cut ends 1 mm before the edge, which changes heights by less than 0.02 mm.
				C.Near("Cut plan position", std::hypot(X.ReferencePoint.X - Y.ReferencePoint.X, X.ReferencePoint.Y - Y.ReferencePoint.Y), 0, 2e-6);
				C.Near("Cut height", X.ReferencePoint.Z, Y.ReferencePoint.Z, 2e-5);
				C.Near("Cut cant", X.Cant.Height, Y.Cant.Height, 1e-8);
			}
		}
}

inline void Parallels(const FCheck& C)
{
	for (const double A : {-8., -4., 4., 8.})
	{
		std::vector<FPart> Parts;
		Chain(C, Parts, Ids());
		FEnd Now = Beside(Parts[0].Start, A);
		FTrackAlignmentDesc Track;
		const auto NewId = Ids();
		std::vector<FHorizontalElementDesc> Middle, Side;
		for (std::size_t I = 0; I < Parts.size(); ++I)
		{
			double Error = -1;
			const auto P = MakeParallel(Parts[I], Now, A, I > 0, 2000, 1, &Error);
			C.True("Parallel valid", P.IsValid());
			if (!P.IsValid()) return;
			C.True("Measured error within the bound", Error >= 0 && Error <= K_ParallelTolerance);
			// Exact: same heading; length L - a·turn.
			const double Turn = Parts[I].End.Heading - Parts[I].Start.Heading;
			C.Near("Parallel length", P.Length, Parts[I].Length - A * Turn, 2e-4);
			C.Near("Parallel height at the end", P.End.Elevation, Parts[I].End.Elevation, 1e-9);
			if (I == 0) Track = ToDesc(P, Narrow, ECantPivot::LowRail, NewId);
			else Append(Track, P, NewId);
			Now = P.End;
			Middle.insert(Middle.end(), Parts[I].Elements.begin(), Parts[I].Elements.end());
			Side.insert(Side.end(), P.Elements.begin(), P.Elements.end());
		}
		C.True("Parallel builds", BuildPart(Track) != nullptr);
		for (std::size_t I = 1; I < Side.size(); ++I) C.Near("Parallel curvature has no step", Side[I].StartCurvature, Side[I - 1].EndCurvature, 1e-15);
		// Distance of the whole track from the exact offset of the reference, by the independent integration.
		double Total = 0, Worst = 0;
		for (const auto& E : Side) Total += E.Length;
		std::vector<FReferencePose> Points;
		for (int I = 0; I <= 4000; ++I)
		{
			auto P = Integrate({100, 50, 0.3}, Middle, 1e-9 + 480. * I / 4000);
			Points.push_back({P.X - A * std::sin(P.H), P.Y + A * std::cos(P.H), P.H});
		}
		for (int I = 0; I <= 97; ++I)
		{
			const double S = 1e-9 + (Total - 30) * I / 97;
			if (S > 440) break;
			const auto P = Integrate({100 - A * std::sin(0.3), 50 + A * std::cos(0.3), 0.3}, Side, S);
			double Best = 1e9, Lateral = 0;
			for (const auto& R : Points)
			{
				const double D = std::hypot(P.X - R.X, P.Y - R.Y);
				if (D < Best) { Best = D; Lateral = std::abs(-(P.X - R.X) * std::sin(R.H) + (P.Y - R.Y) * std::cos(R.H)); }
			}
			Worst = (std::max)(Worst, Lateral);
		}
		C.True("Lateral error against the independent offset " + std::to_string(Worst), Worst <= K_ParallelTolerance + 2e-5);
	}
	// Inner radius: 10 m radius, 9.5 m offset to the inside
	auto Q = Request(EMode::Curve, {});
	Q.Side = ESide::Right;
	Q.Radius = 10;
	Q.Length = 5;
	Q.TransitionLength = 5;
	auto P = MakePlan(Q);
	MakeProfile(P, {});
	MakeCant(P, 0);
	C.True("Inner radius too small", Has(MakeParallel(P, Beside(P.Start, 9.5), 9.5, false, 2000, 2), EIssue::ParallelRadius));
	C.True("Behind the centre", Has(MakeParallel(P, Beside(P.Start, 12), 12, false, 2000, 2), EIssue::ParallelRadius));
	C.True("Outside is fine", MakeParallel(P, Beside(P.Start, -4), -4, false, 2000, 1).IsValid());
	const auto Inner = MakeParallel(P, Beside(P.Start, 4), 4, false, 2000, 1);
	C.True("Tight inside: valid within the bound, or refused", Inner.IsValid() || Has(Inner, EIssue::ParallelAccuracy));
}

/** Findings of the review of Build 006.7. */
inline void Regressions(const FCheck& C)
{
	// Height and gradient at the end: a parallel of a straight has the same profile.
	auto Q = Request(EMode::Straight, {});
	Q.Length = 100;
	auto P = MakePlan(Q);
	FHeightRequest H;
	H.EndElevation = P.Start.Elevation + 1;
	H.EndGrade = 0;
	H.VerticalRadius = 1000;
	MakeProfile(P, H);
	MakeCant(P, 0);
	auto S = MakeParallel(P, Beside(P.Start, 4), 4, true, 1000, 1);
	C.True("Both values: valid", P.IsValid() && S.IsValid() && P.Profile.size() == S.Profile.size());
	for (std::size_t I = 0; I < P.Profile.size() && I < S.Profile.size(); ++I)
	{
		C.Near("Both values: station", S.Profile[I].Station, P.Profile[I].Station, 1e-6);
		C.Near("Both values: height", S.Profile[I].Elevation, P.Profile[I].Elevation, 1e-8);
	}
	C.Near("Both values: gradient", S.End.Grade, 0, 1e-9);
	// In a curve: the gradient of the same cross-section, 20 per mille / (1 - 4 / 200)
	auto R = Request(EMode::Curve, {});
	R.Side = ESide::Right;
	R.Radius = 200;
	R.Length = 60;
	auto B = MakePlan(R);
	H.EndElevation = B.Start.Elevation + 0.9;
	H.EndGrade = 0.02;
	MakeProfile(B, H);
	MakeCant(B, 0);
	S = MakeParallel(B, Beside(B.Start, 4), 4, true, 1000, 1);
	C.True("Curve with both values", B.IsValid() && S.IsValid());
	C.Near("Curve: gradient", S.End.Grade, 0.02 / 0.98, 1e-9);
	C.Near("Curve: height", S.End.Elevation, B.End.Elevation, 1e-9);
	// Limit that is named: 7 m, 30 per mille at both ends, 100 m, R 2000 reach 8.75 to 11.25 m.
	Q.Start.Elevation = 7;
	Q.Start.Grade = 0.03;
	P = MakePlan(Q);
	H.EndElevation = 8;
	H.EndGrade = 0.03;
	H.VerticalRadius = 2000;
	MakeProfile(P, H);
	C.True("Too low", Has(P, EIssue::HeightNotReachable));
	C.Near("Nearest height", P.Issues.back().Limit, 8.75, 1e-5);
	// Free start: the gradient is known afterwards.
	P = MakePlan(Q);
	FHeightRequest Free;
	Free.bHasGrade = false;
	Free.EndElevation = 9;
	MakeProfile(P, Free);
	C.Near("Free start gradient", P.Start.Grade, 0.02, 1e-12);
	Free.EndElevation = std::nan("");
	P = MakePlan(Q);
	MakeProfile(P, Free);
	C.True("No height", !P.IsValid());
	// Radii that are nearly equal
	for (const double Near : {300., 300.0000001, 300.001, 300.01, 299.9, 310.})
	{
		auto N = Request(EMode::Curve, {});
		N.Start.Curvature = 1 / 300.;
		N.Side = ESide::Right;
		N.Radius = Near;
		N.Length = 40;
		const auto Next = MakePlan(N);
		C.True("Nearly equal radius", Next.IsValid());
		for (const auto& E : Next.Elements) C.True("No tiny element", E.Length >= 0.0999);
		C.True("Transition only if needed", Next.Elements.size() == (std::abs(Near - 300) < 1e-6 ? 1u : 2u));
		if (Next.Elements.size() == 1) C.Near("Curvature goes on", Next.Elements[0].StartCurvature, 1 / 300., 0);
	}
	Q = Request(EMode::Curve, {});
	Q.Side = ESide::Right;
	Q.Radius = -200;
	Q.Length = 20;
	C.True("Negative radius", Has(MakePlan(Q), EIssue::Radius));
	// A vertical curve that ends exactly at the border between transition and arc: 30 per mille with 1000 m are 30 m.
	Q = Request(EMode::Curve, {});
	Q.Side = ESide::Right;
	Q.Radius = 200;
	Q.Length = 60;
	Q.bAutoTransitions = true;
	Q.TransitionLength = 30.001;
	P = MakePlan(Q);
	FHeightRequest Edge;
	Edge.EndGrade = P.Start.Grade + 0.03;
	Edge.VerticalRadius = 1000;
	MakeProfile(P, Edge);
	C.True("Vertical curve at a border", P.IsValid() && P.Profile.size() == 3);
	for (const auto& V : P.Profile) if (V.VerticalCurveLength > 0) C.True("keeps clear of it", std::abs(V.Station + V.VerticalCurveLength / 2 - 30.001) > 8e-4);
	// Only radii between about 134 and 143 m fit here.
	Q = Request(EMode::Curve, {});
	Q.bRadiusFromTarget = true;
	Q.bAutoTransitions = true;
	Q.TransitionLength = 20;
	Q.Start = {};
	Q.Join = FEnd{{82, 6}, 0};
	P = MakePlan(Q);
	C.True("Narrow range of radii", P.IsValid());
	C.Near("Narrow: X", P.End.Position.X, 82, 1e-6);
	C.Near("Narrow: Y", P.End.Position.Y, 6, 1e-6);
	double Longest = 0;
	for (const auto& E : P.Elements) if (E.Type == EHorizontalElementType::Straight) Longest = (std::max)(Longest, E.Length);
	C.True("Largest radius uses the whole length", Longest < 0.002);
	// Tangents that differ by less than the shortest element
	for (const double Differ : {2e-7, 1e-5, 3e-4, 9.9e-4})
	{
		Q.Join = FEnd{{100, 100 + Differ}, 1.5707963267948966};
		C.True("Nearly equal tangents " + std::to_string(Differ), MakePlan(Q).IsValid());
	}
	// Joins: side, and the largest radius between parallel ends
	auto J = Request(EMode::Curve, {});
	J.Start = {{0, 0}, 0, 0, 0, 0, 0};
	J.TransitionLength = 20;
	J.Join = FEnd{{200, 6}, 0, 0, 0, 0, 0};
	J.Side = ESide::Left;
	C.True("Shift to the wrong side", Has(MakePlan(J), EIssue::JoinSide));
	J.Side = ESide::Right;
	J.Radius = 300;
	C.True("Shift to the right side", MakePlan(J).IsValid());
	J.bRadiusFromTarget = true;
	const auto Largest = MakePlan(J);
	C.True("Largest radius of a shift", Largest.IsValid());
	if (Largest.IsValid())
	{
		C.Near("Shift x", Largest.End.Position.X, 200, 1e-6);
		C.Near("Shift y", Largest.End.Position.Y, 6, 1e-6);
		double Tight = 0;
		for (const auto& E : Largest.Elements) Tight = (std::max)(Tight, std::abs(E.EndCurvature));
		J.bRadiusFromTarget = false;
		J.Radius = 0.99 / Tight;
		C.True("A smaller radius fits", MakePlan(J).IsValid());
		J.Radius = 1.01 / Tight;
		C.True("A larger one does not", !MakePlan(J).IsValid());
	}
	// Tangents of 200 m and 200.0005 m that meet at 60 degrees
	J.bRadiusFromTarget = true;
	J.Join = FEnd{{200 + 200.0005 * std::cos(1.), 200.0005 * std::sin(1.)}, 1, 0, 0, 0, 0};
	const auto Even = MakePlan(J);
	C.True("Nearly equal tangents", Even.IsValid());
	C.Near("Nearly equal tangents: end", Length(Even.End.Position - J.Join->Position), 0, 1e-6);
	J.Side = ESide::Left;
	C.True("Tangents to the wrong side", Has(MakePlan(J), EIssue::JoinSide));
}

inline int Counts[3] = {};
/** Random chains: a part that calls itself valid must build, in the track and in its parallels. Fixed seed. */
inline void Fuzz(const FCheck& C, int Chains, double* OutWorst = nullptr)
{
	std::uint64_t State = 0x2545F4914F6CDD1Dull;
	const auto Random = [&State](double A, double B)
	{
		State ^= State << 13; State ^= State >> 7; State ^= State << 17;
		return A + (B - A) * double(State >> 11) / double(1ull << 53);
	};
	int Laid = 0, Beyond = 0, Refused = 0, Tried[2] = {}, Inexact[2] = {};
	double Worst = 0;
	for (int N = 0; N < Chains; ++N)
	{
		const auto NewId = Ids();
		const bool Far = Random(0, 1) < 0.3;
		const double Start = Far ? Random(-1e6, 1e6) : Random(-3000, 3000), Offset = Random(0, 1) < 0.5 ? Random(3, 12) : -Random(3, 12);
		FTrackAlignmentDesc Track, Side;
		FEnd Now{{Start, Start * 0.7}, Random(-3, 3), 0, Random(-50, 900), 0, 0}, NowSide = Beside(Now, Offset);
		bool bSide = true;
		for (int I = 0; I < 12; ++I)
		{
			FPlanRequest Q;
			Q.Start = Now;
			Q.Mode = static_cast<EMode>(int(Random(0, 2.99)));
			Q.Radius = std::exp(Random(std::log(25.), std::log(3000.)));
			Q.TransitionLength = Random(5, 80);
			Q.bToStraight = Random(0, 1) < 0.5;
			Q.Target = Now.Position + FTrackVec2{Random(-200, 200), Random(-200, 200)};
			if (Random(0, 1) < 0.3) Q.bRadiusFromTarget = true;
			auto P = MakePlan(Q);
			if (!P.IsValid()) continue;
			FHeightRequest H;
			H.bHasGrade = I > 0 && !Track.Horizontal.empty();
			H.VerticalRadius = Random(200, 5000);
			const double Given = Random(0, 1);
			if (Given < 0.6) H.EndGrade = Random(-0.02, 0.02);
			if (Given > 0.3) H.EndElevation = Now.Elevation + Random(-2, 2);
			MakeProfile(P, H);
			MakeCant(P, 0.04);
			if (!P.IsValid()) continue;
			if (Track.Horizontal.empty()) Track = ToDesc(P, Narrow, ECantPivot::Centerline, NewId);
			else Append(Track, P, NewId);
			++Laid;
			const auto Whole = BuildPart(Track);
			C.True("Fuzz: valid part builds", Whole != nullptr);
			// Single precision of a mesh: about 0.01 mm at 100 m.
			std::vector<FStation> At;
			if (Whole && Whole->SampleStations(FStation(0), FStation(Whole->GetHorizontalLength()), 0.001, 25, At) == ETrackStatus::Ok)
				for (std::size_t K = 1; K < At.size(); ++K)
					if (At[K].Value - At[K - 1].Value < 4e-4) C.True("Fuzz: stations " + std::to_string(At[K].Value) + " are too close for a mesh: " + std::to_string((At[K].Value - At[K - 1].Value) * 1e3) + " mm", false);
			if (Whole && Track.Horizontal.size() > 2)
			{
				const std::size_t First = std::size_t(Random(0, double(Track.Horizontal.size()) - 1.01));
				C.True("Fuzz: a piece of it builds", BuildPart(Extract(Track, *Whole, First, Track.Horizontal.size() - 1)) != nullptr);
				C.True("Fuzz: the piece before it builds", BuildPart(Extract(Track, *Whole, 0, First)) != nullptr);
			}
			if (bSide)
			{
				double Error = 0;
				const auto S = MakeParallel(P, NowSide, Offset, H.bHasGrade, H.VerticalRadius, 1, &Error);
				bSide = S.IsValid();
				++Tried[Far];
				if (Has(S, EIssue::ParallelAccuracy)) ++Inexact[Far];
				if (bSide && !Has(S, EIssue::ParallelGrade)) C.Near("Fuzz: parallel gradient", S.End.Grade, Beside(P.End, Offset).Grade, 1e-9);
				if (bSide)
				{
					++Beyond;
					Worst = (std::max)(Worst, Error);
					if (Side.Horizontal.empty()) Side = ToDesc(S, Narrow, ECantPivot::Centerline, NewId);
					else Append(Side, S, NewId);
					C.True("Fuzz: valid parallel builds", BuildPart(Side) != nullptr);
					const FEnd Exact = Beside(P.End, Offset);
					C.Near("Fuzz: parallel end", Length(S.End.Position - Exact.Position), 0, 1e-6);
					NowSide = S.End;
				}
				else ++Refused;
			}
			Now = P.End;
		}
	}
	C.True("Fuzz lays enough: " + std::to_string(Laid) + ", parallels " + std::to_string(Beyond) + ", refused " + std::to_string(Refused), Laid > Chains * 3 && Beyond > Chains * 2);
	for (const int I : {0, 1}) C.True((I ? "Fuzz: far away inexact " : "Fuzz: near inexact ") + std::to_string(Inexact[I]) + " of " + std::to_string(Tried[I]), Inexact[I] * 10 <= Tried[I]);
	if (OutWorst) *OutWorst = Worst;
	Counts[0] = Laid; Counts[1] = Beyond; Counts[2] = Refused;
}

inline void Fits(const FCheck& C)
{
	const FEnd A{{10, 20}, 1, 0.002, 5, 0.01, 0.03};
	C.True("An end meets its reverse", Compare(A, Reverse(A)).IsContinuous() && !Compare(A, Reverse(A)).HasCurvatureStep());
	C.True("Same direction is no connection", !Compare(A, A).IsContinuous());
	const auto With = [&](auto Change) { FEnd B = Reverse(A); Change(B); return Compare(A, B); };
	C.True("Gap", !With([](FEnd& B) { B.Position.X += 1e-3; }).IsContinuous());
	C.True("Height", !With([](FEnd& B) { B.Elevation += 1e-3; }).IsContinuous());
	C.True("Kink", !With([](FEnd& B) { B.Heading += 1e-4; }).IsContinuous());
	C.True("Grade", !With([](FEnd& B) { B.Grade += 1e-4; }).IsContinuous());
	C.True("Cant", !With([](FEnd& B) { B.Cant += 1e-3; }).IsContinuous());
	C.True("Curvature step is allowed but named", With([](FEnd& B) { B.Curvature = 0; }).IsContinuous() && With([](FEnd& B) { B.Curvature = 0; }).HasCurvatureStep());
}
}

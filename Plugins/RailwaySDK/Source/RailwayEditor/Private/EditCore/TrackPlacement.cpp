#include "EditCore/TrackPlacement.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Edit
{
namespace
{
using FPose = FTrackPlanPose;

FHorizontalElementDesc Element(double Length, double K0, double K1)
{
	using T = EHorizontalElementType;
	FHorizontalElementDesc E;
	E.Type = K0 != K1 ? T::Clothoid : K0 != 0 ? T::Arc : T::Straight;
	E.Length = Length;
	E.StartCurvature = K0;
	E.EndCurvature = K1;
	return E;
}

FPose Advance(const FPose& From, FHorizontalElementDesc E)
{
	E.StartPosition = From.Position;
	E.StartHeading = From.Heading;
	return EvaluateElementEnd(E);
}

FPose Advance(FPose From, const std::vector<FHorizontalElementDesc>& Elements)
{
	for (const auto& E : Elements) From = Advance(From, E);
	return From;
}

FTrackVec2 Direction(double Heading) { return {std::cos(Heading), std::sin(Heading)}; }
FTrackVec2 Right(double Heading) { return {-std::sin(Heading), std::cos(Heading)}; }

/** Place in the frame of a pose: X ahead, Y to the right. */
FTrackVec2 Local(const FPose& Frame, FTrackVec2 Point)
{
	const FTrackVec2 D = Point - Frame.Position;
	return {Dot(D, Direction(Frame.Heading)), Dot(D, Right(Frame.Heading))};
}

double Sign(double Value) { return Value < 0 ? -1. : 1.; }

/**
 * Vertical curves end 1 mm before their neighbours and are at least 1 cm long. So the rounding of stations never makes them
 * overlap, and no two stations of the track are so close that a mesh in single precision could not separate them.
 */
constexpr double K_ShortestCurve = 1e-2, K_CurveGap = 1e-3;
double Shorter(double Curve) { return Curve - 2 * K_CurveGap; }
/** Length of the vertical curve for a change of grade. */
double CurveFor(double Change, double Radius) { return std::abs(Change) <= K_Level ? 0 : (std::max)(Radius * std::abs(Change), K_ShortestCurve); }

/** Stations between the elements, summed as the builder does it. */
std::vector<double> Borders(const std::vector<FHorizontalElementDesc>& Elements)
{
	std::vector<double> Result{0};
	double Sum = 0, Correction = 0; // Neumaier
	for (const auto& E : Elements)
	{
		const double Next = Sum + E.Length;
		Correction += Sum >= E.Length ? (Sum - Next) + E.Length : (E.Length - Next) + Sum;
		Sum = Next;
		Result.push_back(Sum + Correction);
	}
	return Result;
}

struct FPlanner
{
	const FPlanRequest& Q;
	FPart Part;
	FPose Now;
	double Curvature;

	explicit FPlanner(const FPlanRequest& Request) : Q(Request), Now{Request.Start.Position, Request.Start.Heading}, Curvature(Request.Start.Curvature)
	{
		Part.Start = Part.End = Request.Start;
	}

	void Error(EIssue Code, double Value = 0, double Limit = 0) { Part.Issues.push_back({Code, true, Value, Limit}); }

	void Add(double Length, double K0, double K1)
	{
		Part.Elements.push_back(Element(Length, K0, K1));
		Now = Advance(Now, Part.Elements.back());
		Curvature = K1;
	}

	/** One rate for all transitions of a kind: from curve to counter-curve it takes the length of both transitions. */
	double TransitionLength(double K0, double K1) const
	{
		const double L = Q.TransitionLength * std::abs(K1 - K0) / (std::max)(std::abs(K0), std::abs(K1));
		return (std::max)(L, (std::min)(Q.TransitionLength, K_ShortestTransition));
	}

	/** Leads to the curvature with which the next element starts. A difference that is only rounding is taken over. */
	void Lead(double& Wanted)
	{
		if (Wanted != 0 && std::abs(Curvature - Wanted) <= K_SameCurvature) Wanted = Curvature;
		if (Curvature == Wanted) return;
		if (Q.bAutoTransitions) Add(TransitionLength(Curvature, Wanted), Curvature, Wanted);
		else Part.Issues.push_back({EIssue::CurvatureJump, false, Wanted - Curvature});
	}

	double Rounded(double Length) const { return Q.LengthStep > 0 ? std::round(Length / Q.LengthStep) * Q.LengthStep : Length; }

	bool Check(double Length)
	{
		if (std::isfinite(Length) && Length >= K_ShortestElement) return true;
		Error(EIssue::TooShort, Length, K_ShortestElement);
		return false;
	}

	void Straight()
	{
		if (!Q.bHasDirection)
		{
			const FTrackVec2 D = Q.Target - Now.Position;
			if (!Check(Track::Length(D))) return;
			Now.Heading = Part.Start.Heading = std::atan2(D.Y, D.X);
		}
		double Zero = 0;
		Lead(Zero);
		double L = Q.Length.value_or(0);
		if (!Q.Length)
		{
			L = Rounded(Local(Now, Q.Target).X);
			if (L < K_ShortestElement) return Error(L < 0 ? EIssue::Behind : EIssue::TooShort, L, K_ShortestElement);
		}
		if (Check(L)) Add(L, 0, 0);
	}

	/** Side of the target, or the chosen one. 0: on the tangent. */
	double SideOf(const FPose& From) const
	{
		if (Q.Side != ESide::FromTarget) return Q.Side == ESide::Left ? -1 : 1;
		const double Y = Local(From, Q.Target).Y;
		return std::abs(Y) < 1e-6 ? 0 : Sign(Y);
	}

	/** Distance of the target from the circle behind the transition; the root is the curve through the target. */
	double Miss(double K) const
	{
		FPose P = Now;
		if (Q.bAutoTransitions && K != Curvature) P = Advance(P, Element(TransitionLength(Curvature, K), Curvature, K));
		const FTrackVec2 Centre = P.Position + Right(P.Heading) * (1 / K);
		return Track::Length(Q.Target - Centre) - 1 / std::abs(K);
	}

	std::optional<double> CurvatureThroughTarget(double Side) const
	{
		// From flat to tight: the first sign change is the largest radius.
		double Lo = 1e-6, Flo = Miss(Lo * Side);
		for (double Hi = Lo * 1.15; Hi <= 1; Hi *= 1.15)
		{
			const double Fhi = Miss(Hi * Side);
			if (!std::isfinite(Fhi)) return {};
			if (Flo <= 0 && Fhi >= 0)
			{
				for (int I = 0; I < 100; ++I)
				{
					const double Mid = (Lo + Hi) / 2;
					(Miss(Mid * Side) < 0 ? Lo : Hi) = Mid;
				}
				return (Lo + Hi) / 2 * Side;
			}
			Lo = Hi;
			Flo = Fhi;
		}
		return {};
	}

	void Curve()
	{
		if (!Q.bHasDirection) return Error(EIssue::NeedsDirection);
		if (Q.Length && Q.Angle) return Error(EIssue::Contradiction);
		const double Side = SideOf(Now);
		if (Side == 0) return Error(EIssue::NoSide);
		if (!Q.bRadiusFromTarget && !(Q.Radius > 0)) return Error(EIssue::Radius, Q.Radius, 1);
		double K = Side / Q.Radius;
		if (Q.bRadiusFromTarget)
		{
			const auto Found = CurvatureThroughTarget(Side);
			if (!Found) return Error(EIssue::NoRadius);
			K = *Found;
		}
		if (!(std::abs(K) <= 1) || K == 0) return Error(EIssue::Radius, std::abs(1 / K), 1);
		Lead(K);
		const double R = 1 / std::abs(K);
		double L = Q.Length ? *Q.Length : Q.Angle ? *Q.Angle * R : 0;
		if (!Q.Length && !Q.Angle)
		{
			// Angle around the centre, from the start of the arc in the direction of travel.
			const FTrackVec2 P = Local(Now, Q.Target);
			double Turn = std::atan2(P.X, R - Side * P.Y);
			if (Turn < 0) Turn += 2 * K_Pi;
			if (Turn > 1.5 * K_Pi) return Error(EIssue::Behind, (Turn - 2 * K_Pi) * R);
			L = Rounded(Turn * R);
		}
		if (!Check(L)) return;
		if (L >= 2 * K_Pi * R) return Error(EIssue::FullCircle, L, 2 * K_Pi * R);
		Add(L, K, K);
	}

	void Transition()
	{
		if (!Q.bHasDirection) return Error(EIssue::NeedsDirection);
		double K = 0;
		if (!Q.bToStraight)
		{
			const double Side = SideOf(Now);
			if (Side == 0) return Error(EIssue::NoSide);
			K = Side / Q.Radius;
			if (!(Q.Radius >= 1)) return Error(EIssue::Radius, Q.Radius, 1);
		}
		if (std::abs(K - Curvature) <= K_SameCurvature) return Error(EIssue::SameCurvature);
		const double L = Q.Length ? *Q.Length : Rounded(Track::Length(Q.Target - Now.Position));
		if (Check(L)) Add(L, Curvature, K);
	}

	/** Adds first straight, curve and last straight. False if the space is too small. */
	bool AddWithStraights(double First, const std::vector<FHorizontalElementDesc>& Middle, double Last)
	{
		constexpr double Zero = 1e-7; // rounding of an exact fit: the straight is left out
		for (const double L : {First, Last})
			if (L < -Zero || (L > Zero && L < K_ShortestElement)) return Error(EIssue::JoinNoSpace, L), false;
		if (First > Zero) Add(First, 0, 0);
		for (const auto& E : Middle) Add(E.Length, E.StartCurvature, E.EndCurvature);
		if (Last > Zero) Add(Last, 0, 0);
		return true;
	}

	static std::vector<FHorizontalElementDesc> Bend(double R, double Ls, double Arc, double Side)
	{
		std::vector<FHorizontalElementDesc> E;
		const double K = Side / R;
		if (Ls > 0) E.push_back(Element(Ls, 0, K));
		if (Arc >= K_ShortestElement) E.push_back(Element(Arc, K, K));
		if (Ls > 0) E.push_back(Element(Ls, K, 0));
		return E;
	}

	/** Two tangents that meet: straight, transition, arc, transition, straight. */
	void TangentCurve(const FPose& B, double Turn, double Ls)
	{
		const FTrackVec2 D = Local(Now, B.Position);
		const double Tb = D.Y / std::sin(Turn), Ta = D.X - Tb * std::cos(Turn);
		if (Ta <= 0 || Tb <= 0) return Error(EIssue::JoinBehind);
		const double Side = Sign(Turn), Angle = std::abs(Turn);
		const auto Tangent = [&](double R, std::vector<FHorizontalElementDesc>& E, double& T1, double& T2)
		{
			const double Arc = Angle * R - Ls;
			if (Arc < 0 || (Arc > 0 && Arc < K_ShortestElement)) return false;
			E = Bend(R, Ls, Arc, Side);
			const FPose End = Advance(FPose{}, E);
			T2 = End.Position.Y / std::sin(Turn);
			T1 = End.Position.X - T2 * std::cos(Turn);
			return std::isfinite(T1) && std::isfinite(T2);
		};
		double R = Q.Radius, T1 = 0, T2 = 0;
		std::vector<FHorizontalElementDesc> E;
		if (Q.bRadiusFromTarget)
		{
			// The largest radius that fits uses up one of the straights.
			double Space = (std::min)(Ta, Tb);
			// Nearly equal tangents: the other straight would be too short to exist, so both keep a short one.
			if (const double Rest = std::abs(Ta - Tb); Rest > 1e-7 && Rest < K_ShortestElement) Space -= 1.1 * K_ShortestElement;
			double Lo = (std::max)(1., (Ls + K_ShortestElement) / Angle * (1 + 1e-9)), Hi = 2 * Space / std::tan(Angle / 2) + 2 * Lo;
			if (!Tangent(Lo, E, T1, T2) || (std::max)(T1, T2) > Space) return Error(EIssue::JoinNoSpace, Lo);
			for (int I = 0; I < 200; ++I)
			{
				const double Mid = (Lo + Hi) / 2;
				(Tangent(Mid, E, T1, T2) && (std::max)(T1, T2) <= Space ? Lo : Hi) = Mid;
			}
			R = Lo;
		}
		if (!(R >= 1)) return Error(EIssue::Radius, R, 1);
		if (!Tangent(R, E, T1, T2)) return Error(EIssue::JoinTransition, Ls, Angle * R);
		AddWithStraights(Ta - T1, E, Tb - T2);
	}

	/** Parallel ends: curve and equal counter-curve, then the remaining straight. */
	void ShiftCurve(const FPose& B, double Ls)
	{
		const FTrackVec2 D = Local(Now, B.Position);
		double Radius = Q.Radius;
		if (Q.bRadiusFromTarget)
		{
			// The curves become longer with the radius: the largest one uses up the whole length.
			const auto Fits = [&](double R) { const auto E = Shift(D.Y, R, Ls); return !E.empty() && Advance(FPose{}, E).Position.X <= D.X; };
			double Hi = D.X > 0 ? D.X * D.X / std::abs(D.Y) + D.X : 0, Lo = Hi;
			if (Hi < 1 || Shift(D.Y, Hi, Ls).empty()) return Error(EIssue::JoinNoSpace, D.X);
			// Below some radius the transitions alone lead too far. It is the shortest solution, so it must fit.
			if (double Tight = 1; !Shift(D.Y, Tight, Ls).empty()) Lo = Tight;
			else
				for (int I = 0; I < 100; ++I)
				{
					const double Mid = (Tight + Lo) / 2;
					(Shift(D.Y, Mid, Ls).empty() ? Tight : Lo) = Mid;
				}
			if (!Fits(Lo)) return Error(EIssue::JoinNoSpace, D.X);
			for (int I = 0; I < 60 && Hi - Lo > Lo * 1e-14; ++I)
			{
				const double Mid = (Lo + Hi) / 2;
				(Fits(Mid) ? Lo : Hi) = Mid;
			}
			Radius = Lo;
		}
		if (!(Radius >= 1)) return Error(EIssue::Radius, Radius, 1);
		const auto E = Shift(D.Y, Radius, Ls);
		if (E.empty()) return Error(EIssue::JoinShift, std::abs(D.Y));
		AddWithStraights(0, E, D.X - Advance(FPose{}, E).Position.X);
	}

	/** Curve and counter-curve that lead Y to the right. Empty: not possible with these values. */
	static std::vector<FHorizontalElementDesc> Shift(double Y, double Radius, double Ls)
	{
		const double Side = Sign(Y), Wanted = std::abs(Y);
		const auto Make = [&](double Arc)
		{
			auto E = Bend(Radius, Ls, Arc, Side);
			const auto Back = Bend(Radius, Ls, Arc, -Side);
			E.insert(E.end(), Back.begin(), Back.end());
			return E;
		};
		const auto Reach = [&](double Arc) { return std::abs(Advance(FPose{}, Make(Arc)).Position.Y); };
		double Lo = K_ShortestElement, Hi = Radius * K_Pi / 2 - Ls;
		if (Hi <= Lo || Reach(Lo) > Wanted || Reach(Hi) < Wanted) return {};
		for (int I = 0; I < 60; ++I)
		{
			const double Mid = (Lo + Hi) / 2;
			(Reach(Mid) < Wanted ? Lo : Hi) = Mid;
		}
		return Make((Lo + Hi) / 2);
	}

	void Join()
	{
		if (!Q.bHasDirection)
		{
			// Free start: only a straight can reach the end, and only along its direction.
			const FPose B{Q.Join->Position, Q.Join->Heading};
			const FTrackVec2 D = Local(B, Now.Position);
			if (Q.Mode != EMode::Straight) return Error(EIssue::NeedsDirection);
			if (std::abs(D.Y) > 1e-6 || D.X >= 0) return Error(EIssue::JoinNotInLine, std::abs(D.Y));
			Now.Heading = Part.Start.Heading = Q.Join->Heading;
		}
		if (Q.Length || Q.Angle) return Error(EIssue::Contradiction);
		if (Q.Mode == EMode::Transition) return Error(EIssue::JoinMode);
		double Zero = 0;
		Lead(Zero);
		// Leave the other end backwards until its curvature is gone; that piece comes last.
		FPose B{Q.Join->Position, Q.Join->Heading};
		const double K = Q.Join->Curvature;
		std::optional<FHorizontalElementDesc> Last;
		if (K != 0)
		{
			if (Q.bAutoTransitions)
			{
				Last = Element(Q.TransitionLength, 0, K);
				const FPose Back = Advance({B.Position, B.Heading + K_Pi}, Element(Q.TransitionLength, -K, 0));
				B = {Back.Position, Back.Heading - K_Pi};
			}
			else Part.Issues.push_back({EIssue::CurvatureJump, false, K});
		}
		const double Turn = WrapAngle(B.Heading - Now.Heading);
		const FTrackVec2 D = Local(Now, B.Position);
		const bool bParallel = std::abs(Turn) <= K_HeadingKink;
		const double Ls = Q.bAutoTransitions ? Q.TransitionLength : 0;
		if (bParallel && std::abs(D.Y) <= 1e-7)
		{
			if (D.X < K_ShortestElement) return Error(EIssue::JoinBehind);
			Add(D.X, 0, 0);
		}
		else if (Q.Mode == EMode::Straight) return Error(EIssue::JoinNotInLine, std::abs(D.Y));
		else if (Q.Side != ESide::FromTarget && (Q.Side == ESide::Left) != ((bParallel ? D.Y : Turn) < 0)) return Error(EIssue::JoinSide, bParallel ? D.Y : Turn);
		else if (bParallel) ShiftCurve(B, Ls);
		else if (std::abs(std::sin(Turn)) < 1e-6) return Error(EIssue::JoinOpposite);
		else TangentCurve(B, Turn, Ls);
		if (Last && !HasErrors(Part.Issues)) Add(Last->Length, 0, K);
	}

	FPart Run()
	{
		if (Q.bAutoTransitions && !(Q.TransitionLength >= K_ShortestElement && Q.TransitionLength <= 1e4)) Error(EIssue::Transition, Q.TransitionLength);
		else if (Q.Join) Join();
		else if (Q.Mode == EMode::Straight) Straight();
		else if (Q.Mode == EMode::Curve) Curve();
		else Transition();
		if (HasErrors(Part.Issues) || !std::isfinite(Now.Position.X + Now.Position.Y + Now.Heading))
		{
			if (!HasErrors(Part.Issues)) Error(EIssue::Build);
			Part.Elements.clear();
			return Part;
		}
		for (const auto& E : Part.Elements) Part.Bounds.push_back(Part.Length += E.Length);
		Part.End.Position = Now.Position;
		Part.End.Heading = Now.Heading;
		Part.End.Curvature = Curvature;
		return Part;
	}
};
}

bool HasErrors(const std::vector<FIssue>& Issues)
{
	return std::any_of(Issues.begin(), Issues.end(), [](const FIssue& I) { return I.bError; });
}

FEnd Reverse(const FEnd& End)
{
	return {End.Position, WrapAngle(End.Heading + K_Pi), -End.Curvature, End.Elevation, -End.Grade, -End.Cant};
}

FEnd EndOf(const FTrackAlignment& Track, bool bAtStart)
{
	const auto Frame = Track.EvaluateTrackFrame(FStation(bAtStart ? 0 : Track.GetHorizontalLength()), bAtStart ? ETrackSide::After : ETrackSide::Before).Value;
	return {{Frame.ReferencePoint.X, Frame.ReferencePoint.Y}, Frame.Heading, Frame.Curvature.Horizontal, Frame.ReferencePoint.Z, Frame.Grade, Frame.Cant.Height};
}

FPart MakePlan(const FPlanRequest& Request) { return FPlanner(Request).Run(); }

void MakeProfile(FPart& Part, const FHeightRequest& Q)
{
	if (!Part.IsValid()) return;
	const double L = Part.Length, Z = Part.Start.Elevation, Rv = Q.VerticalRadius, Fits = L * (1 - 1e-9);
	const auto Error = [&Part](EIssue Code, double Value, double Limit) { Part.Issues.push_back({Code, true, Value, Limit}); };
	if (!(Rv > 0) || !std::isfinite(Rv)) return Error(EIssue::GradeLimit, Rv, 0);
	for (const double Value : {Q.EndElevation.value_or(0), Q.EndGrade.value_or(0), Z})
		if (!std::isfinite(Value)) return Error(EIssue::Build, 0, 0);
	double G0 = Part.Start.Grade, Main = 0, End = 0;
	if (!Q.bHasGrade)
	{
		G0 = Main = Q.EndElevation ? (*Q.EndElevation - Z) / L : Q.EndGrade.value_or(0);
		End = Q.EndElevation && Q.EndGrade ? *Q.EndGrade : Main;
	}
	if (Q.EndElevation && Q.EndGrade)
	{
		End = *Q.EndGrade;
		const auto Height = [&](double G)
		{
			const double A = Q.bHasGrade ? CurveFor(G - G0, Rv) : 0, B = CurveFor(End - G, Rv);
			return Z + (Q.bHasGrade ? G0 : G) * A / 2 + G * (L - (A + B) / 2) + End * B / 2;
		};
		// Between these grades both vertical curves fit, and the height at the end grows with the grade.
		const double From = Q.bHasGrade ? G0 : End;
		const double Room = Q.bHasGrade ? (Fits / Rv - std::abs(End - G0)) / 2 : Fits / Rv;
		if (Room < 0) return Error(EIssue::GradeTooShort, Rv * std::abs(End - G0), L);
		double Lo = (std::min)(From, End) - Room, Hi = (std::max)(From, End) + Room;
		if (Height(Lo) > *Q.EndElevation || Height(Hi) < *Q.EndElevation) return Error(EIssue::HeightNotReachable, *Q.EndElevation, Height(Lo) > *Q.EndElevation ? Height(Lo) : Height(Hi));
		// A solution without vertical curves is exact; bisection would leave a tiny change of the grade.
		if (std::abs(Height(From) - *Q.EndElevation) <= 1e-9) Lo = Hi = From;
		for (int I = 0; I < 200 && Lo < Hi; ++I)
		{
			const double Mid = (Lo + Hi) / 2;
			(Height(Mid) < *Q.EndElevation ? Lo : Hi) = Mid;
			if (Mid == (Lo + Hi) / 2) break;
		}
		Main = (Lo + Hi) / 2;
		if (!Q.bHasGrade) G0 = Main;
	}
	else if (Q.bHasGrade)
	{
		if (Q.EndElevation)
		{
			// Rise above the continued grade: h = d (L - Rv |d| / 2)
			const double H = *Q.EndElevation - Z - G0 * L, Root = L * L - 2 * Rv * std::abs(H);
			if (Root < 0) return Error(EIssue::HeightNotReachable, *Q.EndElevation, Z + G0 * L + Sign(H) * L * L / (2 * Rv));
			Main = G0 + Sign(H) * 2 * std::abs(H) / (L + std::sqrt(Root));
			if (Rv * std::abs(Main - G0) < K_ShortestCurve && L > K_ShortestCurve) Main = G0 + H / (L - K_ShortestCurve / 2);
		}
		else Main = Q.EndGrade.value_or(G0);
		End = Main;
	}
	if (std::abs(Main - G0) <= K_Level) Main = G0;
	if (std::abs(End - Main) <= K_Level) End = Main;
	const double A = CurveFor(Main - G0, Rv), B = CurveFor(End - Main, Rv);
	if (A + B > Fits) return Error(EIssue::GradeTooShort, A + B, L);
	for (const double G : {Main, End})
		if (!(std::abs(G) < 0.5)) return Error(EIssue::GradeLimit, G, 0.5);
	Part.Start.Grade = G0;
	Part.Profile = {{0, Z, 0}};
	double S = 0, Now = Z;
	if (A > 0) Part.Profile.push_back({S = A / 2, Now = Z + G0 * A / 2, Shorter(A)});
	if (B > 0)
	{
		Now += Main * (L - B / 2 - S);
		S = L - B / 2;
		Part.Profile.push_back({S, Now, Shorter(B)});
	}
	// The ends of the curves keep clear of the borders between elements as well.
	const auto At = Borders(Part.Elements);
	for (auto& P : Part.Profile)
		for (int Round = 0; Round < 8 && P.VerticalCurveLength > 4 * K_CurveGap; ++Round)
		{
			const auto IsClose = [&](double Edge) { return std::any_of(At.begin(), At.end(), [Edge](double B) { return std::abs(B - Edge) < 0.9 * K_CurveGap; }); };
			if (!IsClose(P.Station - P.VerticalCurveLength / 2) && !IsClose(P.Station + P.VerticalCurveLength / 2)) break;
			P.VerticalCurveLength -= 2 * K_CurveGap;
		}
	Part.End.Elevation = Q.EndElevation ? *Q.EndElevation : Now + End * (L - S); // equal up to the rounding of the solution
	Part.End.Grade = End;
	Part.Profile.push_back({L, Part.End.Elevation, 0});
}

void MakeCant(FPart& Part, double CantInCurves, std::optional<double> Join)
{
	if (!Part.IsValid()) return;
	double Now = Part.Start.Cant;
	Part.Cant = {{0, Now}};
	for (std::size_t I = 0; I < Part.Elements.size(); ++I)
	{
		const auto& E = Part.Elements[I];
		double Wanted = E.EndCurvature == 0 ? 0 : Sign(E.EndCurvature) * CantInCurves;
		if (Join && I + 1 == Part.Elements.size() && E.Type == EHorizontalElementType::Clothoid) Wanted = *Join;
		if (E.Type != EHorizontalElementType::Clothoid && std::abs(Wanted - Now) > 1e-9)
		{
			Part.Issues.push_back({EIssue::CantNeedsTransition, true, Now, Wanted});
			return;
		}
		if (E.Type == EHorizontalElementType::Clothoid) Now = Wanted;
		Part.Cant.push_back({Part.Bounds[I], Now});
	}
	if (Join && std::abs(*Join - Now) > 1e-6) Part.Issues.push_back({EIssue::CantAtJoin, true, Now, *Join});
	Part.End.Cant = Now;
}

FEnd Beside(const FEnd& End, double Offset)
{
	FEnd Result = End;
	const double Scale = 1 - End.Curvature * Offset;
	Result.Position = End.Position + Right(End.Heading) * Offset;
	Result.Curvature = End.Curvature / Scale;
	Result.Grade = End.Grade / Scale; // same height on the same cross-section
	return Result;
}

namespace
{
/** Chain of clothoids along the parallel of one clothoid. Empty: not accurate enough. */
std::vector<FHorizontalElementDesc> ParallelTransition(const FHorizontalElementDesc& E, FPose Reference, FPose Start, double Offset, double& OutError)
{
	// Close to zero: far from the origin the rounding of the places would be larger than the gap that is closed here.
	Reference.Position = Reference.Position - Start.Position;
	Start.Position = {};
	const double K0 = E.StartCurvature, Rate = (E.EndCurvature - K0) / E.Length;
	const auto Turn = [&](double S) { return K0 * S + Rate * S * S / 2; };
	const auto Along = [&](double S) { return S - Offset * Turn(S); }; // exact length of the parallel
	const auto Bent = [&](double S) { const double K = K0 + Rate * S; return K / (1 - K * Offset); };
	const FPose ReferenceEnd = Advance(Reference, E);
	const FPose Goal{ReferenceEnd.Position + Right(ReferenceEnd.Heading) * Offset, ReferenceEnd.Heading};

	for (int N = 3; N <= 96; N *= 2)
	{
		// Exact curvature at the joints would leave a small gap at the end. Three small corrections close it:
		// the length, and a symmetric and an antisymmetric change of the inner curvatures.
		const auto Chain = [&](const double (&X)[3])
		{
			std::vector<FHorizontalElementDesc> C;
			double Before = 0, KBefore = Bent(0);
			for (int I = 1; I <= N; ++I)
			{
				const double T = double(I) / N, L = Along(E.Length * T);
				const double Bump = T * (1 - T);
				const double K = I == N ? Bent(E.Length) : Bent(E.Length * T) + X[1] * 4 * Bump + X[2] * 8 * Bump * (1 - 2 * T);
				auto Piece = Element((L - Before) * (1 + X[0]), KBefore, K);
				C.push_back(Piece);
				Before = L;
				KBefore = K;
			}
			return C;
		};
		const auto Gap = [&](const double (&X)[3], double (&F)[3])
		{
			const FPose End = Advance(Start, Chain(X));
			const FTrackVec2 D = Local(Goal, End.Position);
			F[0] = D.X;
			F[1] = D.Y;
			F[2] = WrapAngle(End.Heading - Goal.Heading) * E.Length;
		};
		double X[3] = {}, F[3];
		const double Step[3] = {1e-5, 1e-3 / E.Length, 1e-3 / E.Length};
		bool bClosed = false;
		for (int Round = 0; Round < 12; ++Round)
		{
			Gap(X, F);
			if (!std::isfinite(F[0] + F[1] + F[2])) break;
			bClosed = std::abs(F[0]) < 1e-10 && std::abs(F[1]) < 1e-10 && std::abs(F[2]) < 1e-11 * E.Length;
			if (bClosed) break;
			double J[3][3];
			for (int C = 0; C < 3; ++C)
			{
				double Up[3] = {X[0], X[1], X[2]}, Down[3] = {X[0], X[1], X[2]}, A[3], B[3];
				Up[C] += Step[C];
				Down[C] -= Step[C];
				Gap(Up, A);
				Gap(Down, B);
				for (int R = 0; R < 3; ++R) J[R][C] = (A[R] - B[R]) / 2; // unknowns in units of Step
			}
			const auto Det = [](const double (&M)[3][3])
			{
				return M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
			};
			const double D = Det(J);
			if (D == 0 || !std::isfinite(D)) break;
			for (int C = 0; C < 3; ++C)
			{
				double M[3][3];
				for (int R = 0; R < 3; ++R)
					for (int K = 0; K < 3; ++K) M[R][K] = K == C ? F[R] : J[R][K];
				X[C] -= Step[C] * Det(M) / D;
			}
		}
		if (!bClosed) continue;
		auto Result = Chain(X);
		// Lateral distance from the exact parallel, between and at the joints.
		constexpr int Samples = 8;
		OutError = 0;
		FPose P = Start;
		for (int I = 0; I < N; ++I)
		{
			for (int J = 1; J <= Samples; ++J)
			{
				const double S = E.Length * (I + double(J) / Samples) / N;
				const FPose Exact = Advance(Reference, Element(S, K0, K0 + Rate * S));
				auto Piece = Result[I];
				const double Part = (Along(S) - Along(E.Length * I / N)) / (Along(E.Length * (I + 1) / N) - Along(E.Length * I / N));
				const double KEnd = Piece.StartCurvature + (Piece.EndCurvature - Piece.StartCurvature) * Part;
				const FPose Q = Advance(P, Element(Piece.Length * Part, Piece.StartCurvature, KEnd));
				OutError = (std::max)(OutError, std::abs(Local(Exact, Q.Position).Y - Offset));
			}
			P = Advance(P, Result[I]);
		}
		if (OutError <= K_ParallelTolerance) return Result;
	}
	return {};
}
}

FPart MakeParallel(const FPart& Reference, const FEnd& Start, double Offset, bool bHasGrade, double VerticalRadius, int Track, double* OutLateralError)
{
	FPart Part;
	Part.Start = Part.End = Start;
	if (!Reference.IsValid() || Reference.Profile.empty() || Reference.Cant.empty()) return Part;
	const auto Error = [&](EIssue Code, double Value, double Limit) { Part.Elements.clear(); Part.Issues.push_back({Code, true, Value, Limit, Track}); return Part; };
	FPose Now{Start.Position, Start.Heading}, Middle{Reference.Start.Position, Reference.Start.Heading};
	double Worst = 0;
	for (const auto& E : Reference.Elements)
	{
		for (const double K : {E.StartCurvature, E.EndCurvature})
			// The parallel must keep a radius of 1 m, the limit of every track in RailwayTrack.
			if (1 - K * Offset <= 0 || std::abs(K) > 1 - K * Offset) return Error(EIssue::ParallelRadius, 1 / std::abs(K) - Sign(K) * Offset, 1);
		std::vector<FHorizontalElementDesc> New;
		if (E.Type == EHorizontalElementType::Clothoid)
		{
			double Lateral = 0;
			New = ParallelTransition(E, Middle, Now, Offset, Lateral);
			if (New.empty()) return Error(EIssue::ParallelAccuracy, Lateral, K_ParallelTolerance);
			Worst = (std::max)(Worst, Lateral);
		}
		else
		{
			const double Scale = 1 - E.StartCurvature * Offset;
			New = {Element(E.Length * Scale, E.StartCurvature / Scale, E.StartCurvature / Scale)};
		}
		for (const auto& Piece : New)
		{
			if (!(Piece.Length >= K_ShortestElement)) return Error(EIssue::TooShort, Piece.Length, K_ShortestElement);
			Now = Advance(Now, Piece);
			Part.Elements.push_back(Piece);
			Part.Length += Piece.Length;
		}
		Part.Bounds.push_back(Part.Length);
		Middle = Advance(Middle, E);
	}
	if (OutLateralError) *OutLateralError = Worst;
	Part.End.Position = Now.Position;
	Part.End.Heading = Now.Heading;
	Part.End.Curvature = Part.Elements.back().EndCurvature;
	FHeightRequest Height;
	Height.bHasGrade = bHasGrade;
	Height.EndElevation = Reference.End.Elevation;
	Height.VerticalRadius = VerticalRadius;
	Height.EndGrade = Beside(Reference.End, Offset).Grade;
	FPart Both = Part;
	MakeProfile(Both, Height);
	if (Both.IsValid()) Part = std::move(Both);
	else
	{
		const double Wanted = *Height.EndGrade;
		Height.EndGrade.reset();
		MakeProfile(Part, Height);
		if (Part.IsValid() && std::abs(Part.End.Grade - Wanted) > 1e-8) Part.Issues.push_back({EIssue::ParallelGrade, false, Part.End.Grade - Wanted});
	}
	for (auto& I : Part.Issues) I.Track = Track;
	// Same cant on the same cross-section.
	Part.Cant = {{0, Start.Cant}};
	for (std::size_t I = 1; I < Reference.Cant.size(); ++I) Part.Cant.push_back({Part.Bounds[I - 1], Reference.Cant[I].Cant});
	Part.End.Cant = Reference.End.Cant;
	return Part;
}

namespace
{
/** The border itself instead of a value beside it by rounding: two stations that close could not be separated in a mesh. */
double OnBorder(const std::vector<double>& Sorted, double Station)
{
	const auto Next = std::lower_bound(Sorted.begin(), Sorted.end(), Station - 1e-6);
	return Next != Sorted.end() && std::abs(*Next - Station) <= 1e-6 ? *Next : Station;
}
}

FTrackAlignmentDesc ToDesc(const FPart& Part, const FTrackGaugeDesc& Gauge, ECantPivot Pivot, const FNewId& NewId)
{
	FTrackAlignmentDesc D;
	D.Id = "New";
	D.GaugeParams = Gauge;
	D.CantPivot = Pivot;
	D.StartPosition = Part.Start.Position;
	D.StartHeading = WrapAngle(Part.Start.Heading);
	D.Horizontal = Part.Elements;
	for (auto& E : D.Horizontal) E.Id = NewId();
	D.Profile = Part.Profile;
	D.Cant = Part.Cant;
	const auto At = Borders(D.Horizontal);
	for (auto& P : D.Cant) P.Station = OnBorder(At, P.Station);
	D.Profile.back().Station = At.back();
	return D;
}

double LengthOf(const FTrackAlignmentDesc& Track)
{
	return Borders(Track.Horizontal).back();
}

void Append(FTrackAlignmentDesc& Track, const FPart& Part, const FNewId& NewId)
{
	const double Before = LengthOf(Track);
	for (auto E : Part.Elements)
	{
		E.Id = NewId();
		Track.Horizontal.push_back(E);
	}
	const auto At = Borders(Track.Horizontal);
	const double Total = At.back();
	// The old last point lies on the continued grade. It would be a joint without vertical curve, so it goes.
	Track.Profile.pop_back();
	for (std::size_t I = 1; I < Part.Profile.size(); ++I)
	{
		auto P = Part.Profile[I];
		P.Station = I + 1 == Part.Profile.size() ? Total : Before + P.Station;
		Track.Profile.push_back(P);
	}
	Track.Cant.back().Station = Before;
	for (std::size_t I = 1; I < Part.Cant.size(); ++I)
		Track.Cant.push_back({I + 1 == Part.Cant.size() ? Total : OnBorder(At, Before + Part.Cant[I].Station), Part.Cant[I].Cant, Part.Cant[I].RampToNext});
}

FTrackAlignmentDesc Extract(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, std::size_t First, std::size_t Last)
{
	FTrackAlignmentDesc D = Desc;
	const auto A = Track.GetElement(static_cast<std::int32_t>(First)).Value, B = Track.GetElement(static_cast<std::int32_t>(Last)).Value;
	const double S0 = A.StartStation.Value, S1 = Last + 1 == Desc.Horizontal.size() ? Track.GetHorizontalLength() : B.StartStation.Value + B.Length;
	D.Horizontal.assign(Desc.Horizontal.begin() + First, Desc.Horizontal.begin() + Last + 1);
	const FTrackFrame Start = Track.EvaluateTrackFrame(FStation(S0)).Value, End = Track.EvaluateTrackFrame(FStation(S1), ETrackSide::Before).Value;
	D.StartPosition = {Start.ReferencePoint.X, Start.ReferencePoint.Y};
	D.StartHeading = Start.Heading;
	const auto At = Borders(D.Horizontal);
	const double Total = At.back();

	D.Profile = {{0, Start.ReferencePoint.Z, 0}};
	for (const auto& P : Desc.Profile)
	{
		// The part of a parabola inside the cut is a parabola again, with its joint in the middle.
		const double From = (std::max)(P.Station - P.VerticalCurveLength / 2, S0), To = (std::min)(P.Station + P.VerticalCurveLength / 2, S1);
		if (P.VerticalCurveLength <= 0 || To - From <= K_ShortestCurve / 2) continue;
		const double Grade = Track.EvaluateGradient(FStation(From), ETrackSide::After).Value, Z = Track.EvaluateElevation(FStation(From)).Value;
		const double L = To - From;
		// Slightly shorter at a cut edge, as in MakeProfile.
		D.Profile.push_back({From - S0 + L / 2, Z + Grade * L / 2, From == S0 || To == S1 ? Shorter(L) : L});
	}
	D.Profile.push_back({Total, End.ReferencePoint.Z, 0});

	D.Cant = {{0, Start.Cant.Height}};
	for (const auto& C : Desc.Cant)
		if (C.Station > S0 + 1e-6 && C.Station < S1 - 1e-6) D.Cant.push_back({OnBorder(At, C.Station - S0), C.Cant, C.RampToNext});
	D.Cant.push_back({Total, End.Cant.Height});
	return D;
}

bool FFit::IsContinuous() const
{
	return Distance <= K_PositionGap && Height <= K_PositionGap && Heading <= K_HeadingKink * 10 && Grade <= 1e-8 && Cant <= 1e-6;
}

bool FFit::HasCurvatureStep() const { return Curvature > 1e-9; }

FFit Compare(const FEnd& A, const FEnd& B)
{
	const FEnd Back = Reverse(B);
	return {Track::Length(A.Position - B.Position), std::abs(A.Elevation - B.Elevation), std::abs(WrapAngle(A.Heading - Back.Heading)),
		std::abs(A.Grade - Back.Grade), std::abs(A.Curvature - Back.Curvature), std::abs(A.Cant - Back.Cant)};
}
}

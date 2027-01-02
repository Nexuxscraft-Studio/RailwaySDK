#include "EditCore/TrackGeometryEdit.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Edit
{
namespace
{
using FPose = FTrackPlanPose;
using FProfile = std::vector<FProfilePointDesc>;

constexpr double K_SamePlace = 1e-6; // m, stations closer than this are the same place
constexpr double K_Close = 0.9 * K_StationGap;
constexpr double K_SameGrade = 1e-8; // as in FFit::IsContinuous

FHorizontalElementDesc Shaped(FHorizontalElementDesc E)
{
	using T = EHorizontalElementType;
	E.Type = E.StartCurvature != E.EndCurvature ? T::Clothoid : E.StartCurvature != 0 ? T::Arc : T::Straight;
	return E;
}

FPose PoseAfter(const FPose& From, FHorizontalElementDesc E)
{
	E.StartPosition = From.Position;
	E.StartHeading = From.Heading;
	return EvaluateElementEnd(E);
}

FPose PoseAfter(FPose From, std::span<const FHorizontalElementDesc> Elements)
{
	for (const auto& E : Elements) From = PoseAfter(From, E);
	return From;
}

double TurnOf(const FHorizontalElementDesc& E) { return (E.StartCurvature + E.EndCurvature) / 2 * E.Length; }
double Next(double Value, int Steps)
{
	const double To = Steps < 0 ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
	for (int I = 0; I < std::abs(Steps); ++I) Value = std::nextafter(Value, To);
	return Value;
}
double Unsigned(double Value) { return Value == 0 ? 0 : Value; } // no negative zero

/** The value of a sorted list that is the same place as Station, or Station. */
double IsElementBorder(std::span<const double> Sorted, double Station)
{
	const auto Found = std::lower_bound(Sorted.begin(), Sorted.end(), Station - K_SamePlace);
	return Found != Sorted.end() && std::abs(*Found - Station) <= K_SamePlace ? *Found : Station;
}
/** Nearest value of a sorted list. */
double Nearest(std::span<const double> Sorted, double Station)
{
	const auto After = std::lower_bound(Sorted.begin(), Sorted.end(), Station);
	if (After == Sorted.begin()) return *After;
	if (After == Sorted.end() || Station - *(After - 1) < *After - Station) return *(After - 1);
	return *After;
}

double GradeOf(const FProfilePointDesc& A, const FProfilePointDesc& B) { return (B.Elevation - A.Elevation) / (B.Station - A.Station); }

/**
 * Chooses station and length of a vertical curve so that the edges the builder calculates from them are exactly the wanted ones.
 * Rounding would leave two stations a few nanometres apart, and a mesh in single precision cannot separate those.
 */
bool FitEdges(FProfilePointDesc& P, std::optional<double> Begin, std::optional<double> End)
{
	const double B = Begin.value_or(P.Station - P.VerticalCurveLength / 2), E = End.value_or(P.Station + P.VerticalCurveLength / 2);
	const double Middle = B + (E - B) / 2;
	for (int Step = 0; Step < 9; ++Step)
	{
		const double C = Next(Middle, Step % 2 ? (Step + 1) / 2 : -Step / 2);
		for (const double Base : {E - C, C - B})
			for (int Tick = -2; Tick <= 2; ++Tick)
			{
				const double Half = Next(Base, Tick);
				if ((Begin && C - Half != *Begin) || (End && C + Half != *End) || !(Half > 0)) continue;
				P.Station = C;
				P.VerticalCurveLength = 2 * Half;
				return true;
			}
	}
	return false;
}

/**
 * Last step of every change. Stations of the elements, the cant and the vertical curves are either exactly equal or at least
 * 0.9 mm apart. Where that is not possible the curve becomes 2 mm shorter, which changes heights by less than 0.02 mm.
 */
void Settle(FTrackAlignmentDesc& D, std::vector<FChangeIssue>* Issues = nullptr)
{
	const auto At = ElementBorders(D);
	const double Total = At.back();
	for (auto& P : D.Cant) P.Station = IsElementBorder(At, P.Station);
	D.Cant.front().Station = D.Profile.front().Station = 0;
	D.Cant.back().Station = D.Profile.back().Station = Total;
	std::vector<double> Fixed = At;
	for (const auto& P : D.Cant) Fixed.push_back(P.Station);
	std::sort(Fixed.begin(), Fixed.end());
	double Before = 0;
	for (std::size_t I = 1; I + 1 < D.Profile.size(); ++I)
	{
		auto& P = D.Profile[I];
		if (!(P.VerticalCurveLength > 0) || !std::isfinite(P.Station + P.VerticalCurveLength)) continue;
		const FProfilePointDesc Old = P;
		const auto Target = [&](double Edge, bool bBegin) -> std::optional<double>
		{
			if (bBegin && Before > 0 && std::abs(Edge - Before) <= K_SamePlace) return Before;
			if (const double Near = Nearest(Fixed, Edge); std::abs(Near - Edge) <= K_SamePlace) return Near;
			return {};
		};
		const auto Begin = Target(P.Station - P.VerticalCurveLength / 2, true), End = Target(P.Station + P.VerticalCurveLength / 2, false);
		bool bExact = (!Begin && !End) || FitEdges(P, Begin, End);
		for (int Round = 0; Round < 8 && P.VerticalCurveLength > 4 * K_StationGap; ++Round)
		{
			const auto Clear = [&](double Edge, bool bBegin)
			{
				const double D1 = std::abs(Nearest(Fixed, Edge) - Edge), D2 = bBegin && Before > 0 ? std::abs(Edge - Before) : 1;
				return (D1 == 0 || D1 >= K_Close) && (D2 == 0 || D2 >= K_Close);
			};
			if (bExact && Clear(P.Station - P.VerticalCurveLength / 2, true) && Clear(P.Station + P.VerticalCurveLength / 2, false)) break;
			P.VerticalCurveLength -= 2 * K_StationGap;
			bExact = true;
			if (Issues && Round == 0) Issues->push_back({EChange::CurveShortened, false, P.Station, Old.VerticalCurveLength, P.VerticalCurveLength});
		}
		// The joint moved by rounding: it stays on its tangents.
		if (P.Station != Old.Station) P.Elevation += (P.Station - Old.Station) * (GradeOf(D.Profile[I - 1], Old) + GradeOf(Old, D.Profile[I + 1])) / 2;
		Before = P.Station + P.VerticalCurveLength / 2;
	}
}

void Fail(FChanged& R, EChange Code, double Station = 0, double Value = 0, double Limit = 0) { R.Issues.push_back({Code, true, Station, Value, Limit}); }

/** Names the first place where the heights cannot be built. The builder would only give a code. Slack: before Settle, curves that touch may overlap by rounding. */
void CheckHeights(FChanged& R, double Slack = 0)
{
	const auto& P = R.Track.Profile;
	for (std::size_t I = 0; I + 1 < P.size(); ++I)
	{
		if (!std::isfinite(P[I + 1].Station + P[I + 1].Elevation + P[I + 1].VerticalCurveLength + P[I].Elevation)) return Fail(R, EChange::NotFinite, P[I].Station);
		if (!(P[I + 1].Station > P[I].Station)) return Fail(R, EChange::PointOrder, P[I + 1].Station);
		if (const double G = GradeOf(P[I], P[I + 1]); !(std::abs(G) < 0.5)) return Fail(R, EChange::GradeLimit, P[I].Station, G, 0.5);
		const double End = P[I].Station + P[I].VerticalCurveLength / 2, Begin = P[I + 1].Station - P[I + 1].VerticalCurveLength / 2;
		if (End > Begin + Slack) return Fail(R, EChange::CurveOverlap, P[I + 1].Station, End - Begin);
	}
}

FChanged Start(const FTrackAlignmentDesc& Track)
{
	FChanged R;
	R.Track = Track;
	Tidy(R.Track);
	return R;
}

/** Heights or cant changed, the plan did not. */
FChanged& Finish(FChanged& R)
{
	const double L = LengthOf(R.Track);
	R.Map = {{0, L, 0, L}};
	if (!R.IsValid()) return R;
	CheckHeights(R, K_SamePlace);
	if (!R.IsValid()) return R;
	Settle(R.Track, &R.Issues);
	CheckHeights(R);
	return R;
}

/** Takes a station along with its element. */
double Carry(std::span<const double> Old, std::span<const double> New, double Station)
{
	const auto After = std::upper_bound(Old.begin(), Old.end(), Station);
	const std::size_t I = (std::min)(std::size_t((std::max)(After - Old.begin(), std::ptrdiff_t(1)) - 1), Old.size() - 2);
	if (std::abs(Station - Old[I]) <= K_SamePlace) return New[I];
	if (std::abs(Station - Old[I + 1]) <= K_SamePlace) return New[I + 1];
	return New[I] + (Station - Old[I]) * ((New[I + 1] - New[I]) / (Old[I + 1] - Old[I]));
}
}

bool FChanged::IsValid() const
{
	return std::none_of(Issues.begin(), Issues.end(), [](const auto& I) { return I.bError; });
}
bool FSplit::IsValid() const
{
	return std::none_of(Issues.begin(), Issues.end(), [](const auto& I) { return I.bError; });
}

std::optional<double> MapStation(std::span<const FStationPiece> Map, double Station)
{
	std::optional<double> Found;
	for (const auto& M : Map)
	{
		if (Station < M.From0 - K_StationAbsoluteTolerance || Station > M.From1 + K_StationAbsoluteTolerance) continue;
		const double T = M.From1 > M.From0 ? std::clamp((Station - M.From0) / (M.From1 - M.From0), 0., 1.) : 0;
		Found = std::lerp(M.To0, M.To1, T);
	}
	return Found;
}

std::vector<FStationPiece> Chain(std::span<const FStationPiece> First, std::span<const FStationPiece> Second)
{
	std::vector<FStationPiece> Result;
	for (const auto& A : First)
	{
		const double Low = (std::min)(A.To0, A.To1), High = (std::max)(A.To0, A.To1), Length = A.To1 - A.To0;
		const auto Back = [&A, Length](double Now) { return Length != 0 ? A.From0 + (A.From1 - A.From0) * ((Now - A.To0) / Length) : A.From0; };
		const std::size_t From = Result.size();
		for (const auto& B : Second)
		{
			const double S0 = (std::max)(Low, B.From0), S1 = (std::min)(High, B.From1);
			if (S1 - S0 <= K_SamePlace) continue;
			const auto On = [&B](double S) { return B.To0 + (B.To1 - B.To0) * ((S - B.From0) / (B.From1 - B.From0)); };
			if (Length >= 0) Result.push_back({Back(S0), Back(S1), On(S0), On(S1)});
			else Result.push_back({Back(S1), Back(S0), On(S1), On(S0)});
		}
		if (Length < 0) std::reverse(Result.begin() + From, Result.end());
	}
	return Result;
}

void FinishHeights(FChanged& Changed) { Finish(Changed); }

std::vector<double> ElementBorders(const FTrackAlignmentDesc& Track)
{
	std::vector<double> Result{0};
	Result.reserve(Track.Horizontal.size() + 1);
	double Sum = 0, Correction = 0; // Neumaier, as in the builder
	for (const auto& E : Track.Horizontal)
	{
		const double Next = Sum + E.Length;
		Correction += Sum >= E.Length ? (Sum - Next) + E.Length : (E.Length - Next) + Sum;
		Sum = Next;
		Result.push_back(Sum + Correction);
	}
	return Result;
}

// ---- Plan

namespace
{
/** Both ends stay: the arc keeps the turn of the whole curve, the straights on both sides close the plan. */
void Close(FChanged& R, const std::vector<FHorizontalElementDesc>& Old, const FElementChange& C, bool bCurvatureIsFree, bool bBeforeFollows, bool bAfterFollows)
{
	auto& E = R.Track.Horizontal;
	const std::size_t I = C.Index;
	using T = EHorizontalElementType;
	if (Old[I].Type == T::Straight) return Fail(R, EChange::FixedStraight);
	std::size_t A = I, B = I;
	while (A > 0 && Old[A].Type != T::Straight) --A;
	while (B + 1 < Old.size() && Old[B].Type != T::Straight) ++B;
	if (Old[A].Type != T::Straight || Old[B].Type != T::Straight) return Fail(R, EChange::FixedNeighbours);
	double Turn = 0;
	for (std::size_t J = A + 1; J < B; ++J) Turn += TurnOf(Old[J]);
	if (std::abs(std::sin(Turn)) < 1e-6) return Fail(R, EChange::FixedParallel, 0, Turn);

	// The arc that takes up the difference: the changed one, or the one at the curved end of the changed transition.
	std::size_t Arc = I;
	if (Old[I].Type != T::Arc)
	{
		const auto IsArc = [&](std::size_t J) { return J > A && J < B && Old[J].Type == T::Arc; };
		const bool bEnd = std::abs(Old[I].EndCurvature) > std::abs(Old[I].StartCurvature);
		Arc = IsArc(bEnd ? I + 1 : I - 1) ? (bEnd ? I + 1 : I - 1) : IsArc(I + 1) ? I + 1 : IsArc(I - 1) ? I - 1 : B;
		if (Arc == B) return Fail(R, EChange::FixedNeighbours);
	}
	double Others = 0;
	for (std::size_t J = A + 1; J < B; ++J)
		if (J != Arc) Others += TurnOf(E[J]);
	if (bCurvatureIsFree)
	{
		// The length is given. The turn is linear in the curvature, also through the transitions that follow it.
		double Weight = E[Arc].Length;
		if (bBeforeFollows) { Others -= E[Arc - 1].EndCurvature * E[Arc - 1].Length / 2; Weight += E[Arc - 1].Length / 2; }
		if (bAfterFollows) { Others -= E[Arc + 1].StartCurvature * E[Arc + 1].Length / 2; Weight += E[Arc + 1].Length / 2; }
		const double K = (Turn - Others) / Weight;
		if (K * Old[Arc].StartCurvature <= 0) return Fail(R, EChange::FixedSide);
		if (!(std::abs(K) <= 1)) return Fail(R, EChange::Radius, 0, 1 / std::abs(K), 1);
		E[Arc].StartCurvature = E[Arc].EndCurvature = K;
		if (bBeforeFollows) E[Arc - 1].EndCurvature = K;
		if (bAfterFollows) E[Arc + 1].StartCurvature = K;
	}
	else
	{
		const double L = (Turn - Others) / E[Arc].StartCurvature;
		if (!(L >= K_ShortestElement)) return Fail(R, EChange::FixedTransition, 0, L, K_ShortestElement);
		E[Arc].Length = L;
	}
	// a (1, 0) + curve + b (cos, sin) = old place, in the frame of the first straight
	const std::span<const FHorizontalElementDesc> OldAll(Old), All(E);
	const FPose Goal = PoseAfter(FPose{}, OldAll.subspan(A, B - A + 1)), Curve = PoseAfter(FPose{}, All.subspan(A + 1, B - A - 1));
	const double Last = (Goal.Position.Y - Curve.Position.Y) / std::sin(Turn);
	const double First = Goal.Position.X - Curve.Position.X - Last * std::cos(Turn);
	if (!(First >= K_ShortestElement) || !(Last >= K_ShortestElement)) return Fail(R, EChange::FixedNoSpace, 0, (std::min)(First, Last), K_ShortestElement);
	E[A].Length = First;
	E[B].Length = Last;
	const FPose Now = PoseAfter(FPose{}, All.subspan(A, B - A + 1));
	if (Length(Now.Position - Goal.Position) > K_PositionGap / 10 || std::abs(WrapAngle(Now.Heading - Goal.Heading)) > K_HeadingKink / 10) Fail(R, EChange::FixedNoSpace);
}
}

FChanged ChangeElement(const FTrackAlignmentDesc& Track, const FElementChange& C, const FChangeRules& Rules)
{
	using T = EHorizontalElementType;
	FChanged R = Start(Track);
	const auto Bad = [&](EChange Code, double Value = 0, double Limit = 0) { Fail(R, Code, 0, Value, Limit); return R; };
	if (C.Index >= Track.Horizontal.size()) return Bad(EChange::OutOfTrack);
	auto& E = R.Track.Horizontal;
	auto& Now = E[C.Index];
	const auto Old = Track.Horizontal;
	const auto& Was = Old[C.Index];
	for (const auto& Value : {C.Length, C.StartCurvature, C.EndCurvature})
		if (Value && !std::isfinite(*Value)) return Bad(EChange::NotFinite);
	if (Rules.Hold == EHold::Both && Was.Type == T::Arc && C.Length && C.StartCurvature) return Bad(EChange::Kind); // between fixed ends one follows from the other
	if (C.Length) Now.Length = *C.Length;
	if (!(Now.Length >= K_ShortestElement)) return Bad(EChange::TooShort, Now.Length, K_ShortestElement);
	if (C.StartCurvature) Now.StartCurvature = Unsigned(*C.StartCurvature);
	if (C.EndCurvature) Now.EndCurvature = Unsigned(*C.EndCurvature);
	if (Was.Type != T::Clothoid) Now.EndCurvature = Now.StartCurvature;
	if ((std::max)(std::abs(Now.StartCurvature), std::abs(Now.EndCurvature)) > 1)
		return Bad(EChange::Radius, 1 / (std::max)(std::abs(Now.StartCurvature), std::abs(Now.EndCurvature)), 1);
	if ((Was.Type == T::Straight) != (Now.StartCurvature == 0 && Now.EndCurvature == 0) || (Was.Type == T::Arc && Now.StartCurvature == 0)) return Bad(EChange::Kind);
	if (Was.Type == T::Clothoid && std::abs(Now.StartCurvature - Now.EndCurvature) <= K_SameCurvature) return Bad(EChange::SameCurvature);

	const auto Touches = [&](std::size_t Neighbour, bool bBefore)
	{
		const auto& N = Old[Neighbour];
		return Rules.bTransitionsFollow && N.Type == T::Clothoid && std::abs(bBefore ? N.EndCurvature - Was.StartCurvature : N.StartCurvature - Was.EndCurvature) <= K_SameCurvature;
	};
	const bool bBefore = C.Index > 0 && Touches(C.Index - 1, true), bAfter = C.Index + 1 < E.size() && Touches(C.Index + 1, false);
	const bool bFree = Rules.Hold == EHold::Both && Was.Type == T::Arc && C.Length && !C.StartCurvature;
	if (bBefore) E[C.Index - 1].EndCurvature = Now.StartCurvature;
	if (bAfter) E[C.Index + 1].StartCurvature = Now.EndCurvature;
	if (Rules.Hold == EHold::Both) Close(R, Old, C, bFree, bBefore, bAfter);
	if (!R.IsValid()) return R;

	for (std::size_t I = 0; I < E.size(); ++I)
	{
		if (Old[I].Type == T::Clothoid && std::abs(E[I].StartCurvature - E[I].EndCurvature) <= K_SameCurvature) return Bad(EChange::SameCurvature);
		if (Old[I].Type == T::Arc && std::abs(TurnOf(E[I])) >= 2 * K_Pi) return Bad(EChange::FullCircle, E[I].Length, 2 * K_Pi / std::abs(E[I].StartCurvature));
		E[I] = Shaped(E[I]);
	}
	const auto Before = ElementBorders(Track), After = ElementBorders(R.Track);
	for (const std::size_t I : {C.Index, C.Index + 1})
		if (I > 0 && I < E.size())
			if (const double Step = E[I].StartCurvature - E[I - 1].EndCurvature; std::abs(Step) > K_SameCurvature && std::abs(Old[I].StartCurvature - Old[I - 1].EndCurvature) <= K_SameCurvature)
				R.Issues.push_back({EChange::CurvatureStep, false, After[I], Step});
	if ((bBefore && E[C.Index - 1].EndCurvature != Old[C.Index - 1].EndCurvature) || (bAfter && E[C.Index + 1].StartCurvature != Old[C.Index + 1].StartCurvature))
		R.Issues.push_back({EChange::TransitionFollows, false, After[C.Index]});

	// Stations go with their element. The straights beside a curve between fixed ends stay where they are and only end elsewhere:
	// their points keep the distance from the fixed end, so that height and gradient there do not change.
	std::size_t FixedA = E.size(), FixedB = E.size();
	if (Rules.Hold == EHold::Both)
	{
		for (FixedA = C.Index; Old[FixedA].Type != T::Straight;) --FixedA;
		for (FixedB = C.Index; Old[FixedB].Type != T::Straight;) ++FixedB;
	}
	const auto Place = [&](double S)
	{
		if (FixedA < E.size() && S > Before[FixedA] && S < Before[FixedA + 1] - K_SamePlace) return (std::min)(After[FixedA] + (S - Before[FixedA]), After[FixedA + 1]);
		if (FixedB < E.size() && S > Before[FixedB] + K_SamePlace && S < Before[FixedB + 1]) return (std::max)(After[FixedB + 1] - (Before[FixedB + 1] - S), After[FixedB]);
		return Carry(Before, After, S);
	};
	const auto Heights = R.Track.Profile;
	for (auto& P : R.Track.Profile) P.Station = Place(P.Station);
	for (auto& P : R.Track.Cant) P.Station = Place(P.Station);
	for (std::size_t I = 1; I < R.Track.Cant.size(); ++I)
		if (!(R.Track.Cant[I].Station > R.Track.Cant[I - 1].Station)) return Bad(EChange::PointOrder);
	for (std::size_t I = 1; I < R.Track.Profile.size(); ++I)
		if (!(R.Track.Profile[I].Station > R.Track.Profile[I - 1].Station)) return Bad(EChange::PointOrder);
	if (const std::size_t N = Heights.size(); Rules.Hold == EHold::Both && N > 2)
	{
		// Height and gradient of both ends stay. The outermost points move along the gradients of the ends.
		auto& P = R.Track.Profile;
		const double G0 = GradeOf(Heights[0], Heights[1]), G1 = GradeOf(Heights[N - 2], Heights[N - 1]), L = P[N - 1].Station;
		if (N == 3 && std::abs(G0 - G1) > K_Level && L != Heights[N - 1].Station)
		{
			const double S = (P[2].Elevation - G1 * L - P[0].Elevation) / (G0 - G1);
			if (!(S > 0 && S < L)) return Bad(EChange::PointOrder);
			P[1].Station = S;
			P[1].Elevation = P[0].Elevation + G0 * S;
		}
		else if (N > 3)
		{
			P[1].Elevation = P[0].Elevation + G0 * P[1].Station;
			P[N - 2].Elevation = P[N - 1].Elevation - G1 * (L - P[N - 2].Station);
		}
	}
	else if (Rules.Heights == EHeights::KeepGrades && Rules.Hold != EHold::Both)
		for (std::size_t I = 1; I < Heights.size(); ++I)
			R.Track.Profile[I].Elevation = R.Track.Profile[I - 1].Elevation + GradeOf(Heights[I - 1], Heights[I]) * (R.Track.Profile[I].Station - R.Track.Profile[I - 1].Station);
	if (Rules.Hold == EHold::End)
	{
		const FPose From{Track.StartPosition, Track.StartHeading};
		const FPose Goal = PoseAfter(From, Old), Moved = PoseAfter(From, E);
		const double Turn = WrapAngle(Goal.Heading - Moved.Heading), Cos = std::cos(Turn), Sin = std::sin(Turn);
		const FTrackVec2 D = From.Position - Moved.Position;
		R.Track.StartPosition = Goal.Position + FTrackVec2{D.X * Cos - D.Y * Sin, D.X * Sin + D.Y * Cos};
		R.Track.StartHeading = WrapAngle(From.Heading + Turn);
		const double Rise = Heights.back().Elevation - R.Track.Profile.back().Elevation;
		if (Rise != 0)
			for (auto& P : R.Track.Profile) P.Elevation += Rise;
	}
	CheckHeights(R, K_SamePlace);
	if (R.IsValid())
	{
		Settle(R.Track, &R.Issues);
		CheckHeights(R);
	}
	if (Rules.Hold == EHold::Both && R.IsValid())
	{
		// With one gradient all along there is no point that could take up a different length.
		const auto& P = R.Track.Profile;
		const std::size_t N = P.size();
		for (const auto& [Was1, Now1, S] : {std::tuple{GradeOf(Heights[0], Heights[1]), GradeOf(P[0], P[1]), 0.}, {GradeOf(Heights[N - 2], Heights[N - 1]), GradeOf(P[N - 2], P[N - 1]), P[N - 1].Station}})
			if (std::abs(Was1 - Now1) > K_SameGrade) return Bad(EChange::FixedGrade, Now1 - Was1, S);
	}
	for (std::size_t I = 0; I < E.size(); ++I)
	{
		const double Common = (std::min)(Old[I].Length, E[I].Length);
		if (I == FixedA) R.Map.push_back({Before[I], Before[I] + Common, After[I], After[I] + Common});
		else if (I == FixedB) R.Map.push_back({Before[I + 1] - Common, Before[I + 1], After[I + 1] - Common, After[I + 1]});
		else R.Map.push_back({Before[I], Before[I + 1], After[I], After[I + 1]});
	}
	return R;
}

FChangeRules RulesOf(EGrip Grip, FChangeRules Rules)
{
	if (Rules.Hold != EHold::Both && Grip != EGrip::Middle) Rules.Hold = Grip == EGrip::Start ? EHold::End : EHold::Start;
	return Rules;
}

std::optional<FElementChange> Drag(const FTrackAlignmentDesc& Track, std::size_t Index, EGrip Grip, FTrackVec2 Target, const FChangeRules& InRules, double Step)
{
	using T = EHorizontalElementType;
	const auto& All = Track.Horizontal;
	if (Index >= All.size() || !std::isfinite(Target.X + Target.Y) || (Grip == EGrip::Middle && All[Index].Type != T::Arc)) return {};
	const FChangeRules Rules = RulesOf(Grip, InRules);
	// Only the elements that take part, so that long tracks stay fast.
	std::size_t A = Index > 0 ? Index - 1 : 0, B = (std::min)(Index + 1, All.size() - 1);
	if (Rules.Hold == EHold::Both)
	{
		while (A > 0 && All[A].Type != T::Straight) --A;
		while (B + 1 < All.size() && All[B].Type != T::Straight) ++B;
	}
	const FPose First = PoseAfter({Track.StartPosition, Track.StartHeading}, std::span(All).first(A));
	FTrackAlignmentDesc Part;
	Part.StartPosition = First.Position;
	Part.StartHeading = First.Heading;
	Part.Horizontal.assign(All.begin() + A, All.begin() + B + 1);
	Part.Profile = {{0, 0, 0}, {LengthOf(Part), 0, 0}};
	Part.Cant = {{0, 0}, {LengthOf(Part), 0}};
	const std::size_t I = Index - A;

	const auto ChangeFor = [&](double Value)
	{
		FElementChange C;
		C.Index = I;
		(Grip == EGrip::Middle ? C.StartCurvature : C.Length) = Value;
		return C;
	};
	const auto Place = [&](double Value) -> std::optional<FTrackVec2>
	{
		const FChanged Now = ChangeElement(Part, ChangeFor(Value), Rules);
		if (!Now.IsValid()) return {};
		const auto& E = Now.Track.Horizontal;
		FPose P = PoseAfter({Now.Track.StartPosition, Now.Track.StartHeading}, std::span(E).first(I));
		if (Grip == EGrip::Start) return P.Position;
		auto Element = E[I];
		if (Grip == EGrip::Middle) Element.Length /= 2;
		return PoseAfter(P, Element).Position;
	};
	// Gauss-Newton for one unknown; a step that leaves the possible range is halved.
	const double Was = Grip == EGrip::Middle ? All[Index].StartCurvature : All[Index].Length;
	double Value = Was;
	auto Now = Place(Value);
	for (int Round = 0; Now && Round < 30; ++Round)
	{
		double Small = Grip == EGrip::Middle ? 1e-4 * std::abs(Value) : 1e-4 * (std::max)(Value, 1.);
		auto Near = Place(Value + Small);
		if (!Near) Near = Place(Value + (Small = -Small));
		if (!Near) break;
		const FTrackVec2 Rate = (*Near - *Now) * (1 / Small), Miss = Target - *Now;
		const double Weight = Rate.X * Rate.X + Rate.Y * Rate.Y;
		if (!(Weight > 1e-18)) break;
		double Move = (Rate.X * Miss.X + Rate.Y * Miss.Y) / Weight;
		const double Most = Grip == EGrip::Middle ? std::abs(Value) / 2 : (std::max)(Value, 1.);
		Move = std::clamp(Move, -Most, Most);
		const double Before = Length(Miss);
		bool bBetter = false;
		for (int Half = 0; Half < 20 && !bBetter; ++Half, Move /= 2)
			if (const auto Next = Place(Value + Move); Next && Length(Target - *Next) < Before)
			{
				Value += Move;
				Now = Next;
				bBetter = true;
				break;
			}
		if (!bBetter || std::abs(Move) < 1e-10 * std::abs(Value)) break;
	}
	if (!Now) return {};
	if (Step > 0)
	{
		const double Shown = Grip == EGrip::Middle ? 1 / std::abs(Value) : Value;
		const double Steps = (std::max)(std::round(Shown / Step), 1.), Round = Step < 1 ? Steps / std::round(1 / Step) : Steps * Step; // as typed: 123.46
		const double Rounded = Grip == EGrip::Middle ? std::copysign(1 / Round, Value) : Round;
		if (Place(Rounded)) Value = Rounded;
	}
	FElementChange Result = ChangeFor(Value);
	Result.Index = Index;
	return Result;
}

FChanged MoveTrack(const FTrackAlignmentDesc& Track, const FTrackMove& M)
{
	FChanged R = Start(Track);
	for (const auto& Value : {M.X, M.Y, M.Heading, M.Elevation})
		if (Value && !std::isfinite(*Value)) Fail(R, EChange::NotFinite);
	if (!R.IsValid()) return R;
	if (M.X) R.Track.StartPosition.X = *M.X;
	if (M.Y) R.Track.StartPosition.Y = *M.Y;
	if (M.Heading) R.Track.StartHeading = WrapAngle(*M.Heading);
	if (M.Elevation)
		if (const double Rise = *M.Elevation - R.Track.Profile.front().Elevation; Rise != 0)
			for (auto& P : R.Track.Profile) P.Elevation += Rise;
	return Finish(R);
}

// ---- Heights

void Tidy(FTrackAlignmentDesc& Track)
{
	auto& P = Track.Profile;
	for (std::size_t I = 1; I + 1 < P.size();)
		if (P[I].VerticalCurveLength == 0 && std::abs(GradeOf(P[I - 1], P[I]) - GradeOf(P[I], P[I + 1])) <= K_Level) P.erase(P.begin() + I);
		else ++I;
}

std::vector<FProfilePointInfo> Describe(std::span<const FProfilePointDesc> P)
{
	std::vector<FProfilePointInfo> Result(P.size());
	for (std::size_t I = 0; I < P.size(); ++I)
	{
		auto& R = Result[I];
		const double Half = P[I].VerticalCurveLength / 2;
		R.Begin = P[I].Station - Half;
		R.End = P[I].Station + Half;
		if (I) R.GradeBefore = GradeOf(P[I - 1], P[I]);
		if (I + 1 < P.size()) R.GradeAfter = GradeOf(P[I], P[I + 1]);
		if (I == 0) R.GradeBefore = R.GradeAfter;
		if (I + 1 == P.size()) R.GradeAfter = R.GradeBefore;
		const double Change = R.GradeAfter - R.GradeBefore;
		R.bCrest = Change < 0;
		if (Half <= 0 || std::abs(Change) <= K_Level) continue;
		R.Radius = 2 * Half / std::abs(Change);
		const double X = -R.GradeBefore * 2 * Half / Change;
		if (!(X > 1e-9 && X < 2 * Half - 1e-9)) continue; // level track beside the curve has no single highest place
		R.Extreme = R.Begin + X;
		R.ExtremeElevation = P[I].Elevation - R.GradeBefore * Half + R.GradeBefore * X / 2;
	}
	return Result;
}

double ElevationAt(std::span<const FProfilePointDesc> P, double Station)
{
	std::size_t I = 1;
	while (I + 1 < P.size() && P[I].Station < Station) ++I;
	const double G = GradeOf(P[I - 1], P[I]);
	double Z = std::abs(Station - P[I - 1].Station) < std::abs(Station - P[I].Station) ? P[I - 1].Elevation + G * (Station - P[I - 1].Station) : P[I].Elevation + G * (Station - P[I].Station);
	for (const std::size_t J : {I - 1, I})
	{
		// Distance of the parabola from its tangents
		const double Half = P[J].VerticalCurveLength / 2, X = Half - std::abs(Station - P[J].Station);
		if (J == 0 || J + 1 == P.size() || X <= 0) continue;
		Z += (GradeOf(P[J], P[J + 1]) - GradeOf(P[J - 1], P[J])) * X * X / (4 * Half);
	}
	return Z;
}

FChanged InsertProfilePoint(const FTrackAlignmentDesc& Track, double Station, std::optional<double> Elevation, double Curve, std::size_t* OutIndex)
{
	FChanged R = Start(Track);
	auto& P = R.Track.Profile;
	if (!std::isfinite(Station + Elevation.value_or(0) + Curve)) { Fail(R, EChange::NotFinite, Station); return R; }
	if (Station <= 0 || Station >= P.back().Station) { Fail(R, EChange::OutOfTrack, Station); return R; }
	std::size_t I = 1;
	while (P[I].Station < Station) ++I;
	const double From = P[I - 1].Station + P[I - 1].VerticalCurveLength / 2, To = P[I].Station - P[I].VerticalCurveLength / 2;
	if (Station < From || Station > To) { Fail(R, EChange::InsideCurve, Station); return R; }
	const double Room = 2 * ((std::min)(Station - From, To - Station) - K_StationGap);
	if (Room < K_ShortestVerticalCurve) { Fail(R, EChange::NoRoom, Station, Room, K_ShortestVerticalCurve); return R; }
	P.insert(P.begin() + I, {Station, Elevation.value_or(ElevationAt(P, Station)), std::clamp(Curve, K_ShortestVerticalCurve, Room)});
	if (OutIndex) *OutIndex = I;
	return Finish(R);
}

FChanged MoveProfilePoint(const FTrackAlignmentDesc& Track, std::size_t I, std::optional<double> Station, std::optional<double> Elevation, EHeights Heights)
{
	FChanged R = Start(Track);
	auto& P = R.Track.Profile;
	if (I >= P.size()) { Fail(R, EChange::OutOfTrack); return R; }
	if (Station && *Station != P[I].Station)
	{
		if (I == 0 || I + 1 == P.size()) { Fail(R, EChange::EndPoint, P[I].Station); return R; }
		if (!(*Station > P[I - 1].Station && *Station < P[I + 1].Station)) { Fail(R, EChange::PointOrder, *Station); return R; }
		P[I].Station = *Station;
	}
	if (Elevation)
	{
		const double Rise = *Elevation - P[I].Elevation;
		P[I].Elevation = *Elevation;
		if (Heights == EHeights::KeepGrades)
			for (std::size_t J = I + 1; J < P.size(); ++J) P[J].Elevation += Rise;
	}
	return Finish(R);
}

FChanged RaiseProfilePoints(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points, double Rise)
{
	FChanged R = Start(Track);
	for (const std::size_t I : Points)
		if (I < R.Track.Profile.size()) R.Track.Profile[I].Elevation += Rise;
	return Finish(R);
}

FChanged DeleteProfilePoints(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points)
{
	FChanged R = Start(Track);
	auto& P = R.Track.Profile;
	for (std::size_t I = P.size(); I-- > 0;)
	{
		if (std::find(Points.begin(), Points.end(), I) == Points.end()) continue;
		if (I == 0 || I + 1 == P.size()) { Fail(R, EChange::EndPoint, P[I].Station); return R; }
		P.erase(P.begin() + I);
	}
	return Finish(R);
}

FChanged SetVerticalCurves(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points, std::optional<double> Length, std::optional<double> Radius)
{
	FChanged R = Start(Track);
	auto& P = R.Track.Profile;
	const auto Info = Describe(P);
	for (const std::size_t I : Points)
	{
		if (I == 0 || I + 1 >= P.size()) { Fail(R, EChange::EndPoint, I < P.size() ? P[I].Station : 0); return R; }
		double L = Length.value_or(P[I].VerticalCurveLength);
		if (Radius)
		{
			const double Change = std::abs(Info[I].GradeAfter - Info[I].GradeBefore);
			if (Change <= K_Level) { Fail(R, EChange::NoGradeChange, P[I].Station); return R; }
			L = *Radius * Change;
		}
		if (!(L >= K_ShortestVerticalCurve)) { Fail(R, EChange::NoRoom, P[I].Station, L, K_ShortestVerticalCurve); return R; }
		P[I].VerticalCurveLength = L;
	}
	return Finish(R);
}

FChanged SetGrade(const FTrackAlignmentDesc& Track, std::size_t First, std::size_t Last, std::optional<double> Grade, EHeights Heights)
{
	FChanged R = Start(Track);
	auto& P = R.Track.Profile;
	if (First >= Last || Last >= P.size()) { Fail(R, EChange::OutOfTrack); return R; }
	if (Grade)
	{
		const double Rise = P[First].Elevation + *Grade * (P[Last].Station - P[First].Station) - P[Last].Elevation;
		P[Last].Elevation += Rise;
		if (Heights == EHeights::KeepGrades)
			for (std::size_t J = Last + 1; J < P.size(); ++J) P[J].Elevation += Rise;
	}
	P.erase(P.begin() + First + 1, P.begin() + Last);
	return Finish(R);
}

namespace
{
/** The point that rules the height at a station: an end, the one whose vertical curve is there, or a new one that does not change the shape. */
std::size_t PointAt(FChanged& R, double Station, double Curve)
{
	double Beside = 0.05; // m; no room for another vertical curve
	const auto& P = R.Track.Profile;
	for (const std::size_t I : {std::size_t(0), P.size() - 1})
		if (std::abs(P[I].Station - Station) <= K_StationGap) return I;
	std::size_t Near = 0;
	for (std::size_t I = 1; I + 1 < P.size(); ++I)
		if (const double Away = std::abs(P[I].Station - Station) - P[I].VerticalCurveLength / 2; Away <= Beside)
		{
			Beside = Away;
			Near = I;
		}
	if (Near) return Near;
	std::size_t I = 0;
	R = InsertProfilePoint(R.Track, Station, {}, Curve, &I);
	return I;
}
}

FChanged SetHeightAt(const FTrackAlignmentDesc& Track, double Station, double Elevation, double Curve, EHeights Heights)
{
	FChanged R = Start(Track);
	if (!std::isfinite(Station + Elevation)) { Fail(R, EChange::NotFinite, Station); return R; }
	auto& P = R.Track.Profile;
	if (Station < -K_SamePlace || Station > P.back().Station + K_SamePlace) { Fail(R, EChange::OutOfTrack, Station); return R; }
	Station = std::clamp(Station, 0., P.back().Station);
	// Points closer together than a new vertical curve is long move as one: moving only one of them would make a steep step.
	const double Beside = std::isfinite(Curve) ? Curve / 2 : 0;
	std::size_t A = P.size(), B = 0;
	const auto Take = [&](std::size_t I) { A = (std::min)(A, I); B = (std::max)(B, I); };
	for (std::size_t I = 0; I < P.size(); ++I)
	{
		const double Away = std::abs(P[I].Station - Station);
		const bool bEnd = I == 0 || I + 1 == P.size();
		if (bEnd ? Away <= K_StationGap : Away - P[I].VerticalCurveLength / 2 <= Beside) Take(I);
	}
	if (A > B) Take(PointAt(R, Station, Curve));
	if (!R.IsValid()) return R;
	// The height at the station depends linearly on this movement, also inside a vertical curve.
	const std::size_t Last = Heights == EHeights::KeepGrades ? P.size() - 1 : B;
	auto Raised = P;
	for (std::size_t I = A; I <= Last; ++I) Raised[I].Elevation += 1;
	const double Now = ElevationAt(P, Station), Rise = (Elevation - Now) / (ElevationAt(Raised, Station) - Now);
	for (std::size_t I = A; I <= Last; ++I) P[I].Elevation += Rise;
	if (A == B && (A == 0 || A + 1 == P.size())) P[A].Elevation = Elevation; // exactly
	return Finish(R);
}

FChanged SetGradeBetween(const FTrackAlignmentDesc& Track, double From, double To, double Grade, double Curve, EHeights Heights)
{
	FChanged R = Start(Track);
	if (!std::isfinite(From + To + Grade)) { Fail(R, EChange::NotFinite); return R; }
	PointAt(R, From, Curve);
	if (!R.IsValid()) return R;
	const std::size_t B = PointAt(R, To, Curve);
	if (!R.IsValid()) return R;
	const std::size_t A = PointAt(R, From, Curve); // a point there now
	if (A == B) { Fail(R, EChange::InsideCurve, To); return R; }
	return SetGrade(R.Track, A, B, Grade, Heights);
}

// ---- Cant

double CantAt(std::span<const FCantPointDesc> C, double Station)
{
	std::size_t I = 1;
	while (I + 1 < C.size() && C[I].Station < Station) ++I;
	return std::lerp(C[I - 1].Cant, C[I].Cant, std::clamp((Station - C[I - 1].Station) / (C[I].Station - C[I - 1].Station), 0., 1.));
}

namespace
{
/** A point beside the border of an element belongs to the border; beside the end of a vertical curve it keeps 1 mm distance, so that the heights stay. */
double CantStation(const FTrackAlignmentDesc& Track, double Station)
{
	const auto At = ElementBorders(Track);
	const double Border = Nearest(At, Station);
	if (std::abs(Border - Station) < K_Close) return Border;
	for (const auto& P : Track.Profile)
		for (const double Edge : {P.Station - P.VerticalCurveLength / 2, P.Station + P.VerticalCurveLength / 2})
			if (P.VerticalCurveLength > 0 && std::abs(Edge - Station) < K_Close) return Station < Edge ? Edge - K_StationGap : Edge + K_StationGap;
	return Station;
}
}

FChanged InsertCantPoint(const FTrackAlignmentDesc& Track, double Station, std::optional<double> Cant, std::size_t* OutIndex)
{
	FChanged R = Start(Track);
	auto& C = R.Track.Cant;
	if (!std::isfinite(Station + Cant.value_or(0))) { Fail(R, EChange::NotFinite); return R; }
	Station = CantStation(R.Track, Station);
	if (Station <= 0 || Station >= C.back().Station) { Fail(R, EChange::OutOfTrack, Station); return R; }
	std::size_t I = 1;
	while (C[I].Station < Station) ++I;
	if ((std::min)(Station - C[I - 1].Station, C[I].Station - Station) < K_StationGap) { Fail(R, EChange::NextToPoint, Station); return R; }
	C.insert(C.begin() + I, {Station, Cant.value_or(CantAt(C, Station)), C[I - 1].RampToNext});
	if (OutIndex) *OutIndex = I;
	return Finish(R);
}

FChanged MoveCantPoint(const FTrackAlignmentDesc& Track, std::size_t I, std::optional<double> Station, std::optional<double> Cant)
{
	FChanged R = Start(Track);
	auto& C = R.Track.Cant;
	if (I >= C.size()) { Fail(R, EChange::OutOfTrack); return R; }
	if (!std::isfinite(Station.value_or(0) + Cant.value_or(0))) { Fail(R, EChange::NotFinite); return R; }
	if (Station && *Station != C[I].Station)
	{
		if (I == 0 || I + 1 == C.size()) { Fail(R, EChange::EndPoint, C[I].Station); return R; }
		const double S = CantStation(R.Track, *Station);
		if (S - C[I - 1].Station < K_StationGap || C[I + 1].Station - S < K_StationGap) { Fail(R, EChange::PointOrder, S); return R; }
		C[I].Station = S;
	}
	if (Cant) C[I].Cant = Unsigned(*Cant);
	return Finish(R);
}

FChanged SetCant(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points, double Cant)
{
	FChanged R = Start(Track);
	if (!std::isfinite(Cant)) { Fail(R, EChange::NotFinite); return R; }
	for (const std::size_t I : Points)
		if (I < R.Track.Cant.size()) R.Track.Cant[I].Cant = Unsigned(Cant);
	return Finish(R);
}

FChanged DeleteCantPoints(const FTrackAlignmentDesc& Track, std::span<const std::size_t> Points)
{
	FChanged R = Start(Track);
	auto& C = R.Track.Cant;
	for (std::size_t I = C.size(); I-- > 0;)
	{
		if (std::find(Points.begin(), Points.end(), I) == Points.end()) continue;
		if (I == 0 || I + 1 == C.size()) { Fail(R, EChange::EndPoint, C[I].Station); return R; }
		C.erase(C.begin() + I);
	}
	return Finish(R);
}

// ---- Split, join, reverse

FTrackAlignmentDesc CutOut(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, double S0, double S1, std::vector<FChangeIssue>* Issues)
{
	FTrackAlignmentDesc D = Desc;
	const auto At = ElementBorders(Desc);
	D.Horizontal.clear();
	for (std::size_t I = 0; I < Desc.Horizontal.size(); ++I)
	{
		auto E = Desc.Horizontal[I];
		const double From = (std::max)(S0 - At[I], 0.), To = (std::min)(S1 - At[I], E.Length);
		if (!(To > From) || To - From < (std::min)(K_ShortestElement / 2, E.Length - K_SamePlace)) continue; // a rest of the cut, not an element that is that short
		const bool bHead = From > K_SamePlace, bTail = To < E.Length - K_SamePlace;
		const double Rate = (E.EndCurvature - E.StartCurvature) / E.Length;
		if (bHead || bTail)
		{
			const auto Old = E;
			if (bHead) E.StartCurvature = Old.StartCurvature + Rate * From;
			if (bTail) E.EndCurvature = Old.Type == EHorizontalElementType::Clothoid ? Old.StartCurvature + Rate * To : E.StartCurvature;
			E.Length = bHead && bTail ? To - From : bHead ? Old.Length - From : To;
			E = Shaped(E);
		}
		D.Horizontal.push_back(E);
	}
	const FTrackFrame First = Track.EvaluateTrackFrame(FStation(S0)).Value, Last = Track.EvaluateTrackFrame(FStation(S1), ETrackSide::Before).Value;
	D.StartPosition = {First.ReferencePoint.X, First.ReferencePoint.Y};
	D.StartHeading = First.Heading;
	const double Total = LengthOf(D);

	D.Profile = {{0, First.ReferencePoint.Z, 0}};
	for (const auto& P : Desc.Profile)
	{
		// The part of a parabola inside the cut is a parabola again, with its joint in the middle.
		const double Begin = P.Station - P.VerticalCurveLength / 2, End = P.Station + P.VerticalCurveLength / 2;
		const double From = Begin < S0 + K_SamePlace ? S0 : Begin, To = End > S1 - K_SamePlace ? S1 : End;
		if (P.VerticalCurveLength <= 0 || To - From < K_StationGap / 2) continue;
		if (From == Begin && To == End) { D.Profile.push_back({P.Station - S0, P.Elevation, P.VerticalCurveLength}); continue; }
		const double Grade = Track.EvaluateGradient(FStation(From), ETrackSide::After).Value, Z = Track.EvaluateElevation(FStation(From)).Value, L = To - From;
		D.Profile.push_back({From - S0 + L / 2, Z + Grade * L / 2, L});
	}
	D.Profile.push_back({Total, Last.ReferencePoint.Z, 0});

	D.Cant = {{0, First.Cant.Height}};
	for (const auto& C : Desc.Cant)
		if (C.Station > S0 + K_SamePlace && C.Station < S1 - K_SamePlace) D.Cant.push_back({C.Station - S0, C.Cant, C.RampToNext});
		else if (C.Station <= S0 + K_SamePlace) D.Cant[0].RampToNext = C.RampToNext;
	D.Cant.push_back({Total, Last.Cant.Height});
	const std::size_t Had = Issues ? Issues->size() : 0;
	Settle(D, Issues);
	if (Issues) for (std::size_t I = Had; I < Issues->size(); ++I) (*Issues)[I].Station += S0;
	return D;
}

namespace
{
/** Whether a tidy track can be cut here. A station that touches a border is moved onto it; otherwise bInside: an element is cut. */
bool CheckCut(const FTrackAlignmentDesc& Desc, std::span<const double> At, double& Station, bool& bInside, std::vector<FChangeIssue>& Issues)
{
	const auto Bad = [&](EChange Code, double Value = 0) { Issues.push_back({Code, true, Station, Value, K_ShortestElement}); return false; };
	const double Total = At.back();
	if (!std::isfinite(Station) || Station < -K_SamePlace || Station > Total + K_SamePlace) return Bad(EChange::OutOfTrack);
	if (Station < K_ShortestElement || Station > Total - K_ShortestElement) return Bad(EChange::AtTrackEnd);
	const double Border = Nearest(At, Station);
	bInside = std::abs(Border - Station) > K_SamePlace;
	if (bInside && std::abs(Border - Station) < K_ShortestElement) return Bad(EChange::NextToBorder, Border);
	if (!bInside) Station = Border;
	// A short rest of a vertical curve or ramp could not be built, and Settle would have to change the heights.
	const auto TooClose = [&](double Edge) { return std::abs(Edge - Station) > K_SamePlace && std::abs(Edge - Station) < K_Close; };
	for (const auto& P : Desc.Profile)
		if (P.VerticalCurveLength > 0)
			for (const double Edge : {P.Station - P.VerticalCurveLength / 2, P.Station + P.VerticalCurveLength / 2})
				if (TooClose(Edge)) return Bad(EChange::NextToPoint, Edge);
	for (const auto& C : Desc.Cant)
		if (TooClose(C.Station)) return Bad(EChange::NextToPoint, C.Station);
	return true;
}
}

FSplit Split(const FTrackAlignmentDesc& Input, const FTrackAlignment& Track, double Station, const FNewId& NewId)
{
	FSplit R;
	FTrackAlignmentDesc Desc = Input;
	Tidy(Desc);
	const auto At = ElementBorders(Desc);
	const double Total = At.back();
	if (!CheckCut(Desc, At, Station, R.bInside, R.Issues)) return R;

	R.Station = Station;
	R.First = CutOut(Desc, Track, 0, Station, &R.Issues);
	R.Second = CutOut(Desc, Track, Station, Total, &R.Issues);
	R.First.StartPosition = Desc.StartPosition; // not evaluated, so that the first part keeps every bit
	R.First.StartHeading = Desc.StartHeading;
	R.Element = R.First.Horizontal.size() - 1;
	if (R.bInside) R.Second.Horizontal.front().Id = NewId();
	R.FirstMap = {{0, Station, 0, R.First.Profile.back().Station}};
	R.SecondMap = {{Station, Total, 0, R.Second.Profile.back().Station}};
	return R;
}

bool FIntervalCut::IsValid() const
{
	return std::none_of(Issues.begin(), Issues.end(), [](const auto& I) { return I.bError; });
}

FIntervalCut CutInterval(const FTrackAlignmentDesc& Input, const FTrackAlignment& Track, double From, double To, const FNewId& NewId)
{
	FIntervalCut R;
	FTrackAlignmentDesc Desc = Input;
	Tidy(Desc);
	const auto At = ElementBorders(Desc);
	const double Total = At.back();
	const bool bStart = std::abs(From) <= K_SamePlace, bEnd = std::abs(To - Total) <= K_SamePlace;
	bool bCutFrom = false, bCutTo = false;
	if (bStart) From = 0;
	else if (!CheckCut(Desc, At, From, bCutFrom, R.Issues)) return R;
	if (bEnd) To = Total;
	else if (!CheckCut(Desc, At, To, bCutTo, R.Issues)) return R;
	if (!(To - From >= K_ShortestElement))
	{
		R.Issues.push_back({EChange::TooShort, true, From, To - From, K_ShortestElement});
		return R;
	}
	R.From = From;
	R.To = To;
	const auto KeepStart = [&Desc](FTrackAlignmentDesc& Part)
	{
		Part.StartPosition = Desc.StartPosition; // not evaluated, so that every bit stays
		Part.StartHeading = Desc.StartHeading;
	};
	const auto Map = [](const FTrackAlignmentDesc& Part, double S0, double S1) { return std::vector<FStationPiece>{{S0, S1, 0, Part.Profile.back().Station}}; };
	R.Inside = CutOut(Desc, Track, From, To, &R.Issues);
	R.InsideMap = Map(R.Inside, From, To);
	if (bStart) KeepStart(R.Inside);
	else
	{
		R.Before = CutOut(Desc, Track, 0, From, &R.Issues);
		KeepStart(*R.Before);
		R.BeforeMap = Map(*R.Before, 0, From);
	}
	if (!bEnd)
	{
		R.After = CutOut(Desc, Track, To, Total, &R.Issues);
		R.AfterMap = Map(*R.After, To, Total);
	}
	const bool bSame = bCutFrom && bCutTo && R.Inside.Horizontal.size() == 1; // one element in three pieces
	if (bCutFrom) R.Inside.Horizontal.front().Id = NewId();
	if (bCutTo && !bSame) R.Inside.Horizontal.back().Id = NewId();
	if (bSame) R.After->Horizontal.front().Id = NewId();
	return R;
}

FChanged Lengthen(const FTrackAlignmentDesc& Track, double AtStart, double AtEnd)
{
	FChanged R = Start(Track);
	auto& D = R.Track;
	const double Before = LengthOf(D);
	R.Map = {{0, Before, 0, Before}};
	if (!std::isfinite(AtStart + AtEnd) || AtStart < 0 || AtEnd < 0) return Fail(R, EChange::NotFinite), R;
	const auto Check = [&](bool bAtStart)
	{
		const auto& E = bAtStart ? D.Horizontal.front() : D.Horizontal.back();
		const auto &P = D.Profile;
		const auto &C = D.Cant;
		const std::size_t N = P.size(), M = C.size();
		const double Station = bAtStart ? 0 : Before;
		if (E.Type != EHorizontalElementType::Straight) Fail(R, EChange::Kind, Station);
		if (bAtStart ? P[1].Station - P[1].VerticalCurveLength / 2 <= K_SamePlace : N > 2 && P[N - 2].Station + P[N - 2].VerticalCurveLength / 2 >= Before - K_SamePlace) Fail(R, EChange::InsideCurve, Station);
		if (bAtStart ? C[0].Cant != C[1].Cant : C[M - 2].Cant != C[M - 1].Cant) Fail(R, EChange::PointOrder, Station);
	};
	if (AtStart > 0) Check(true);
	if (AtEnd > 0) Check(false);
	if (!R.IsValid()) return R;
	if (AtEnd > 0)
	{
		const std::size_t N = D.Profile.size();
		const double G = GradeOf(D.Profile[N - 2], D.Profile[N - 1]);
		D.Horizontal.back().Length += AtEnd;
		const double Total = LengthOf(D);
		D.Profile.back().Elevation += G * (Total - D.Profile.back().Station);
		D.Profile.back().Station = D.Cant.back().Station = Total;
	}
	if (AtStart > 0)
	{
		const double G = GradeOf(D.Profile[0], D.Profile[1]);
		D.Horizontal.front().Length += AtStart;
		D.StartPosition = D.StartPosition - FTrackVec2{std::cos(D.StartHeading) * AtStart, std::sin(D.StartHeading) * AtStart};
		D.Profile.front().Elevation -= G * AtStart;
		for (std::size_t I = 1; I < D.Profile.size(); ++I) D.Profile[I].Station += AtStart;
		for (std::size_t I = 1; I < D.Cant.size(); ++I) D.Cant[I].Station += AtStart;
	}
	Settle(D, &R.Issues);
	CheckHeights(R);
	R.Map = {{0, Before, AtStart, AtStart + Before}};
	return R;
}

FChanged MergeElements(const FTrackAlignmentDesc& Track, std::size_t Index)
{
	FChanged R = Start(Track);
	auto& E = R.Track.Horizontal;
	const double L = LengthOf(R.Track);
	R.Map = {{0, L, 0, L}};
	if (E.size() < 2 || Index > E.size() - 2) return Fail(R, EChange::OutOfTrack), R;
	auto &A = E[Index], &B = E[Index + 1];
	if (A.Type != B.Type || A.Type == EHorizontalElementType::Clothoid || std::abs(A.StartCurvature - B.StartCurvature) > K_SameCurvature) return Fail(R, EChange::Kind), R;
	if (A.Type == EHorizontalElementType::Arc && std::abs(TurnOf(A) + TurnOf(B)) >= 2 * K_Pi) return Fail(R, EChange::FullCircle), R;
	// The direction at the end stays exact, also if the curvatures differ in their last digits.
	const double Turn = TurnOf(A) + TurnOf(B);
	A.Length += B.Length;
	if (A.StartCurvature != B.StartCurvature) A.StartCurvature = A.EndCurvature = Turn / A.Length;
	E.erase(E.begin() + Index + 1);
	Settle(R.Track, &R.Issues);
	CheckHeights(R);
	return R;
}

FJoin Join(const FTrackAlignmentDesc& FirstInput, const FTrackAlignment& FirstTrack, const FTrackAlignmentDesc& SecondInput, const FTrackAlignment& SecondTrack, std::optional<double> JointCurve)
{
	FJoin R;
	FTrackAlignmentDesc First = FirstInput, Second = SecondInput;
	Tidy(First);
	Tidy(Second);
	const FEnd A = EndOf(FirstTrack), B = EndOf(SecondTrack, true);
	R.Fit = Compare(A, Reverse(B));
	const double Middle = LengthOf(First), Rest = LengthOf(Second);
	R.Shift = std::hypot(R.Fit.Distance + 2 * std::sin((std::min)(R.Fit.Heading, K_Pi) / 2) * Rest, R.Fit.Height);
	const auto Check = [&](bool bGood, EChange Code, double Value, double Limit) { if (!bGood) Fail(R, Code, Middle, Value, Limit); };
	const auto &G = First.GaugeParams, &H = Second.GaugeParams;
	Check(std::abs(G.Gauge - H.Gauge) <= 1e-6, EChange::JoinGauge, G.Gauge, H.Gauge);
	Check(std::abs(G.CantReferenceWidth - H.CantReferenceWidth) <= 1e-6 && std::abs(G.GaugeMeasurementDepth - H.GaugeMeasurementDepth) <= 1e-6, EChange::JoinWidth, G.CantReferenceWidth, H.CantReferenceWidth);
	Check(First.CantPivot == Second.CantPivot, EChange::JoinPivot, 0, 0);
	Check(R.Fit.Distance <= K_PositionGap, EChange::JoinPlace, R.Fit.Distance, K_PositionGap);
	Check(R.Fit.Heading <= 10 * K_HeadingKink, EChange::JoinHeading, R.Fit.Heading, 10 * K_HeadingKink);
	Check(R.Fit.Height <= K_PositionGap, EChange::JoinHeight, R.Fit.Height, K_PositionGap);
	Check(R.Fit.Cant <= 1e-6, EChange::JoinCant, R.Fit.Cant, 1e-6);
	const bool bBend = R.Fit.Grade > 1e-8;
	Check(!bBend || JointCurve, EChange::JoinGrade, R.Fit.Grade, 1e-8);
	Check(!bBend || !JointCurve || *JointCurve >= K_ShortestVerticalCurve, EChange::NoRoom, JointCurve.value_or(0), K_ShortestVerticalCurve);
	if (!bBend)
	{
		// The point at the joint disappears. A remaining difference of the gradients becomes a small difference of the heights.
		const double L1 = Middle - First.Profile[First.Profile.size() - 2].Station, L2 = Second.Profile[1].Station;
		R.Shift += R.Fit.Grade * L1 * L2 / (L1 + L2);
	}
	Check(!R.IsValid() || R.Shift <= K_LargestJoinShift, EChange::JoinShift, R.Shift, K_LargestJoinShift);
	if (!R.IsValid()) return R;
	if (R.Fit.HasCurvatureStep()) R.Issues.push_back({EChange::CurvatureStep, false, Middle, R.Fit.Curvature});

	auto& D = R.Track = First;
	D.Horizontal.insert(D.Horizontal.end(), Second.Horizontal.begin(), Second.Horizontal.end());
	const auto At = ElementBorders(D);
	const double Total = At.back(), Drop = First.Profile.back().Elevation - Second.Profile.front().Elevation;

	const auto InfoA = Describe(First.Profile), InfoB = Describe(Second.Profile);
	D.Profile.pop_back();
	std::size_t Skip = 1;
	const std::size_t I = First.Profile.size() - 2;
	if (bBend) D.Profile.push_back({Middle, First.Profile.back().Elevation, *JointCurve});
	else if (I > 0 && Second.Profile.size() > 2 && Middle - InfoA[I].End <= K_SamePlace && InfoB[1].Begin <= K_SamePlace)
	{
		// Two halves of one vertical curve
		const double From = InfoA[I].Begin, To = Middle + InfoB[1].End, L = To - From, G0 = InfoA[I].GradeBefore, G1 = InfoB[1].GradeAfter;
		const double Z0 = First.Profile[I].Elevation - G0 * First.Profile[I].VerticalCurveLength / 2;
		const double Z1 = Second.Profile[1].Elevation + Drop + G1 * Second.Profile[1].VerticalCurveLength / 2;
		// Same values and gradients at both ends and the same height at the joint: then both halves are parts of this parabola.
		const double AtJoint = Z0 + G0 * (Middle - From) + (G1 - G0) / (2 * L) * (Middle - From) * (Middle - From);
		if (std::abs(AtJoint - First.Profile.back().Elevation) <= 1e-9 && std::abs(Z0 + (G0 + G1) / 2 * L - Z1) <= 1e-9)
		{
			D.Profile.back() = {From + L / 2, Z0 + G0 * L / 2, L};
			Skip = 2;
		}
	}
	for (std::size_t J = Skip; J < Second.Profile.size(); ++J)
	{
		auto P = Second.Profile[J];
		P.Station += Middle;
		P.Elevation += Drop;
		D.Profile.push_back(P);
	}

	// One ramp that was cut becomes one ramp again.
	const auto &C0 = First.Cant, &C1 = Second.Cant;
	const auto Slope = [](const FCantPointDesc& P, const FCantPointDesc& Q) { return (Q.Cant - P.Cant) / (Q.Station - P.Station); };
	const double Bend = Slope(C1[0], C1[1]) - Slope(C0[C0.size() - 2], C0.back());
	const double Reach = (std::min)(C1[1].Station, C0.back().Station - C0[C0.size() - 2].Station);
	D.Cant.pop_back();
	if (std::abs(Bend) * Reach > 1e-9) D.Cant.push_back({Middle, C0.back().Cant, C1[0].RampToNext});
	for (std::size_t J = 1; J < C1.size(); ++J) D.Cant.push_back({C1[J].Station + Middle, C1[J].Cant, C1[J].RampToNext});

	CheckHeights(R, K_SamePlace);
	if (R.IsValid())
	{
		Settle(D, &R.Issues);
		CheckHeights(R);
	}
	R.Map = {{0, Rest, Middle, Total}};
	return R;
}

FChanged Reverse(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track)
{
	FChanged R = Start(Desc);
	auto& D = R.Track;
	const FTrackAlignmentDesc Old = D;
	const FEnd New = Reverse(EndOf(Track));
	D.StartPosition = New.Position;
	D.StartHeading = New.Heading;
	std::reverse(D.Horizontal.begin(), D.Horizontal.end());
	for (auto& E : D.Horizontal)
	{
		const double K = E.StartCurvature;
		E.StartCurvature = Unsigned(-E.EndCurvature);
		E.EndCurvature = Unsigned(-K);
	}
	const double L = LengthOf(D), Before = LengthOf(Old);
	std::reverse(D.Profile.begin(), D.Profile.end());
	for (auto& P : D.Profile) P.Station = Before - P.Station;
	std::reverse(D.Cant.begin(), D.Cant.end());
	for (std::size_t I = 0; I < D.Cant.size(); ++I)
	{
		D.Cant[I].Station = Before - D.Cant[I].Station;
		D.Cant[I].Cant = Unsigned(-D.Cant[I].Cant);
		// The shape belongs to the ramp, which now begins at its other end.
		D.Cant[I].RampToNext = I + 1 < D.Cant.size() ? Old.Cant[Old.Cant.size() - 2 - I].RampToNext : ECantRampShape::Linear;
	}
	Settle(D, &R.Issues);
	CheckHeights(R);
	R.Map = {{0, Before, L, 0}};
	return R;
}
}

#include "EditCore/ProfileFromGround.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Edit
{
namespace ProfileSearch
{
constexpr double K_Sample = 5; // m, between compared places
constexpr double K_Node = 20; // m, between possible points of heights
constexpr double K_Reach = 1000; // m, longest gradient of the search; the fit joins longer ones
constexpr double K_PointCost = 5; // m2 * m: a further point must save this much squared deviation, e.g. 0.22 m along 100 m
constexpr double K_HalfCurve = 0.5; // m, half of the shortest vertical curve
constexpr double K_Spare = 0.002; // m, the last step may shorten a curve by some millimetres, and the radius must hold then as well
constexpr double K_GroundStep = 20; // m, heights further apart are a gap
constexpr double K_Offsets[] = {0, -.1, .1, -.25, .25, -.5, .5, -1, 1, -2, 2, -4, 4};
constexpr int K_Heights = int(std::size(K_Offsets)) + 2; // two more: on the fixed gradients of both ends
constexpr int K_Classes = 8; // of the incoming gradient, per point

struct FPoint { double S = 0, Z = 0; };

/** Squared deviation between a straight gradient and the wanted heights, from sums. */
struct FDeviation
{
	std::vector<double> Y, S1, S2, Z1, Z2, SZ;
	double From = 0, Step = K_Sample, Base = 0;

	double Sum(const std::vector<double>& V, int A, int B) const { return V[B] - V[A]; }
	/** Places in [A, B). */
	double Of(const FPoint& A, const FPoint& B) const
	{
		const int N = int(Y.size()), I = std::clamp(int(std::ceil((A.S - From) / Step - 1e-9)), 0, N), J = std::clamp(int(std::ceil((B.S - From) / Step - 1e-9)), I, N);
		if (I == J) return 0;
		const double G = (B.Z - A.Z) / (B.S - A.S), C = A.Z - Base - G * (A.S - From), Count = J - I;
		const double S = Sum(S1, I, J), SS = Sum(S2, I, J), Z = Sum(Z1, I, J), ZZ = Sum(Z2, I, J), M = Sum(SZ, I, J);
		return (std::max)(0., (Count * C * C + G * G * SS + ZZ + 2 * C * G * S - 2 * C * Z - 2 * G * M) * Step);
	}
	void Prepare()
	{
		Base = Y[0];
		for (auto* V : {&S1, &S2, &Z1, &Z2, &SZ}) V->assign(Y.size() + 1, 0);
		for (std::size_t I = 0; I < Y.size(); ++I)
		{
			const double S = I * Step, Z = Y[I] - Base;
			S1[I + 1] = S1[I] + S;
			S2[I + 1] = S2[I] + S * S;
			Z1[I + 1] = Z1[I] + Z;
			Z2[I + 1] = Z2[I] + Z * Z;
			SZ[I + 1] = SZ[I] + S * Z;
		}
	}
	double At(double S) const
	{
		const double T = std::clamp((S - From) / Step, 0., double(Y.size() - 1));
		const int I = (std::min)(int(T), int(Y.size()) - 2);
		return Y[I] + (Y[I + 1] - Y[I]) * (T - I);
	}
};

constexpr double K_GradeRounding = 1e-10; // a gradient calculated again from its heights

/** What lies outside of the searched part. */
struct FEnd
{
	std::optional<double> Grade; // of the track outside, or the one to keep
	double Room = 0; // outside, for half a vertical curve
	bool bKeep = false; // the first gradient inside must be this one
};

struct FTask
{
	FDeviation Cost;
	FPoint Start, End;
	FEnd Before, After;
	double Grade = 0, Radius = 0;

	double Half(double G1, double G2) const { return G1 == G2 ? 0 : (std::max)(K_HalfCurve, std::abs(G2 - G1) * Radius / 2 + K_Spare); }
	/** Limits of all gradients and curves of a chain. */
	bool Fits(const std::vector<FPoint>& P, std::size_t A, std::size_t B) const
	{
		const auto G = [&](std::size_t I) { return (P[I + 1].Z - P[I].Z) / (P[I + 1].S - P[I].S); };
		const auto T = [&](std::size_t I)
		{
			if (I == 0) return Before.Grade && !Before.bKeep ? Half(*Before.Grade, G(0)) : 0.;
			if (I + 1 == P.size()) return After.Grade && !After.bKeep ? Half(G(I - 1), *After.Grade) : 0.;
			return Half(G(I - 1), G(I));
		};
		for (std::size_t I = A; I < B; ++I)
		{
			if (!(P[I + 1].S - P[I].S > 2 * K_HalfCurve) || !(std::abs(G(I)) <= Grade + K_GradeRounding)) return false;
			if (T(I) + T(I + 1) > P[I + 1].S - P[I].S) return false;
		}
		if (A == 0 && !Before.bKeep && T(0) > Before.Room) return false;
		return !(B + 1 == P.size() && !After.bKeep && T(B) > After.Room);
	}
};

/** Shortest path over points on a grid. A step joins two points of any distance with one gradient. */
std::vector<FPoint> Search(const FTask& T)
{
	const double L = T.End.S - T.Start.S;
	const int N = (std::max)(1, int(std::lround(L / K_Node)));
	const double Step = L / N;
	const int Reach = (std::max)(2, int(std::ceil((std::min)((std::max)(K_Reach, 4 * T.Radius * T.Grade), L) / Step)));

	// The middle between the highest and the lowest profile that keeps the gradient and touches the wanted heights keeps it as well.
	std::vector<double> Low(N + 1), High(N + 1);
	for (int I = 0; I <= N; ++I) Low[I] = High[I] = T.Cost.At(T.Start.S + I * Step);
	const double Rise = T.Grade * Step;
	for (int I = 1; I <= N; ++I) { Low[I] = (std::min)(Low[I], Low[I - 1] + Rise); High[I] = (std::max)(High[I], High[I - 1] - Rise); }
	for (int I = N - 1; I >= 0; --I) { Low[I] = (std::min)(Low[I], Low[I + 1] + Rise); High[I] = (std::max)(High[I], High[I + 1] - Rise); }

	struct FState { double Cost = std::numeric_limits<double>::infinity(), Grade = 0, Room = 0; int Node = -1, Height = -1, Class = -1; };
	const auto Cell = [](int Node, int Height) { return std::size_t(Node) * K_Heights + Height; };
	std::vector<double> Z(Cell(N + 1, 0), NAN);
	std::vector<FState> States(Z.size() * K_Classes);
	const int OnStart = K_Heights - 2, OnEnd = K_Heights - 1;
	for (int I = 1; I < N; ++I)
	{
		const double S = I * Step, Least = (std::max)(T.Start.Z - T.Grade * S, T.End.Z - T.Grade * (L - S)), Most = (std::max)(Least, (std::min)(T.Start.Z + T.Grade * S, T.End.Z + T.Grade * (L - S))); // equal if the needed gradient is the limit
		const double Middle = std::clamp((Low[I] + High[I]) / 2, Least, Most);
		for (int H = 0; H < OnStart; ++H)
			if (const double V = Middle + K_Offsets[H]; V >= Least && V <= Most) Z[Cell(I, H)] = V;
		if (T.Before.bKeep) Z[Cell(I, OnStart)] = T.Start.Z + *T.Before.Grade * S;
		if (T.After.bKeep) Z[Cell(I, OnEnd)] = T.End.Z - *T.After.Grade * (L - S);
	}
	Z[Cell(0, 0)] = T.Start.Z;
	Z[Cell(N, 0)] = T.End.Z;
	FState& First = States[0];
	First.Cost = 0;
	First.Grade = T.Before.Grade.value_or(0);
	First.Room = T.Before.Room;

	for (int I = 0; I < N; ++I)
		for (int H = 0; H < K_Heights; ++H)
		{
			const FPoint A{T.Start.S + I * Step, Z[Cell(I, H)]};
			if (!std::isfinite(A.Z)) continue;
			const FState* From = &States[Cell(I, H) * K_Classes];
			if (std::none_of(From, From + K_Classes, [](const FState& X) { return std::isfinite(X.Cost); })) continue;
			for (int J = I + 1; J <= (std::min)(N, I + Reach); ++J)
				for (int K = 0; K < K_Heights; ++K)
				{
					const FPoint B{T.Start.S + J * Step, Z[Cell(J, K)]};
					const double Long = B.S - A.S, G = (B.Z - A.Z) / Long;
					if (!(std::abs(G) <= T.Grade + K_GradeRounding)) continue;
					if (I == 0 && T.Before.bKeep && K != OnStart && !(J == N && std::abs(G - *T.Before.Grade) < 1e-9)) continue;
					if (J == N && T.After.bKeep && H != OnEnd && !(I == 0 && std::abs(G - *T.After.Grade) < 1e-9)) continue;
					const bool bFree = I == 0 && (!T.Before.Grade || T.Before.bKeep);
					double Out = 0;
					if (J == N && T.After.Grade && !T.After.bKeep && (Out = T.Half(G, *T.After.Grade)) > T.After.Room) continue;
					double Best = std::numeric_limits<double>::infinity(), Room = 0;
					int Class = -1;
					for (int C = 0; C < K_Classes; ++C)
					{
						if (!(From[C].Cost < Best)) continue;
						const double Tangent = bFree ? 0 : T.Half(From[C].Grade, G);
						if ((!bFree && Tangent > From[C].Room) || Tangent + Out > Long) continue;
						Best = From[C].Cost;
						Room = Long - Tangent;
						Class = C;
					}
					if (Class < 0) continue;
					FState& To = States[Cell(J, K) * K_Classes + std::clamp(int((G / T.Grade + 1) / 2 * K_Classes), 0, K_Classes - 1)];
					if (Best + K_PointCost >= To.Cost) continue;
					const double Cost = Best + K_PointCost + T.Cost.Of(A, B);
					if (Cost < To.Cost) To = {Cost, G, Room, I, H, Class};
				}
		}

	std::vector<FPoint> Path;
	const FState* At = std::min_element(&States[Cell(N, 0) * K_Classes], &States[Cell(N, 0) * K_Classes] + K_Classes, [](const FState& A, const FState& B) { return A.Cost < B.Cost; });
	if (!std::isfinite(At->Cost)) return Path;
	Path.push_back(T.End);
	while (At->Node >= 0)
	{
		Path.push_back({T.Start.S + At->Node * Step, Z[Cell(At->Node, At->Height)]});
		At = &States[Cell(At->Node, At->Height) * K_Classes + At->Class];
	}
	std::reverse(Path.begin(), Path.end());
	return Path;
}

/** Removes points that save too little, and moves the others off the grid. Every step keeps the limits. */
void Fit(const FTask& T, std::vector<FPoint>& P)
{
	const auto Around = [&](std::size_t A, std::size_t B)
	{
		double Sum = 0;
		for (std::size_t I = A; I < B; ++I) Sum += T.Cost.Of(P[I], P[I + 1]);
		return Sum;
	};
	// A changed point changes the gradients beside it, and with them the curves one point further.
	const auto Fits = [&](std::size_t I) { return T.Fits(P, I < 2 ? 0 : I - 2, (std::min)(P.size() - 1, I + 2)); };
	const auto Fixed = [&](std::size_t I) { return (I == 1 && T.Before.bKeep) || (I + 2 == P.size() && T.After.bKeep); };
	for (double Size = 1; Size > .004; Size /= 2)
	{
		for (std::size_t I = 1; I + 1 < P.size();)
		{
			const FPoint Old = P[I];
			const double Was = Around(I - 1, I + 1);
			if (!Fixed(I))
			{
				P.erase(P.begin() + I);
				if (T.Cost.Of(P[I - 1], P[I]) <= Was + K_PointCost && T.Fits(P, I < 3 ? 0 : I - 3, (std::min)(P.size() - 1, I + 2))) continue;
				P.insert(P.begin() + I, Old);
				double Best = Was;
				FPoint Chosen = Old;
				for (const auto [DS, DZ] : {FPoint{0, .5}, {0, -.5}, {10, 0}, {-10, 0}, {10, .25}, {10, -.25}, {-10, .25}, {-10, -.25}})
				{
					P[I] = {Old.S + DS * Size, Old.Z + DZ * Size};
					if (!(P[I].S > P[I - 1].S && P[I].S < P[I + 1].S)) continue;
					if (const double Now = Around(I - 1, I + 1); Now < Best - 1e-9 && Fits(I)) { Best = Now; Chosen = P[I]; }
				}
				P[I] = Chosen;
			}
			++I;
		}
	}
}
}

FChanged ProfileFromGround(const FTrackAlignmentDesc& Track, std::span<const FGroundPoint> Ground, const FGroundWish& Wish)
{
	using namespace ProfileSearch;
	FChanged R;
	R.Track = Track;
	Tidy(R.Track);
	auto& P = R.Track.Profile;
	const double Length = P.back().Station;
	R.Map = {{0, Length, 0, Length}};
	const auto Refuse = [&R](EChange Code, double Station, double Value = 0, double Limit = 0) { R.Issues.push_back({Code, true, Station, Value, Limit}); return R; };
	if (!(Wish.First < Wish.Last) || Wish.Last >= P.size()) return Refuse(EChange::OutOfTrack, 0);
	if (!(Wish.MaxGrade > 0) || !(Wish.MaxGrade < .5) || !(Wish.Radius > 0) || !std::isfinite(Wish.Radius + Wish.Above)) return Refuse(EChange::GroundLimits, 0);

	FTask T;
	const auto GradeOf = [&P](std::size_t I) { return (P[I + 1].Elevation - P[I].Elevation) / (P[I + 1].Station - P[I].Station); };
	T.Start = {P[Wish.First].Station, P[Wish.First].Elevation};
	T.End = {P[Wish.Last].Station, P[Wish.Last].Elevation};
	T.Radius = Wish.Radius;
	T.Grade = Wish.MaxGrade - 1e-7; // the last rounding of stations stays below the limit
	if (Wish.First > 0) T.Before = {GradeOf(Wish.First - 1), P[Wish.First].Station - P[Wish.First - 1].Station - P[Wish.First - 1].VerticalCurveLength / 2 - K_StationGap};
	else if (Wish.bKeepStartGrade) T.Before = {GradeOf(0), 0, true};
	if (Wish.Last + 1 < P.size()) T.After = {GradeOf(Wish.Last), P[Wish.Last + 1].Station - P[Wish.Last].Station - P[Wish.Last + 1].VerticalCurveLength / 2 - K_StationGap};
	else if (Wish.bKeepEndGrade) T.After = {GradeOf(Wish.Last - 1), 0, true};

	const double L = T.End.S - T.Start.S;
	const double Need = std::abs(T.End.Z - T.Start.Z) / L, Limit = Wish.MaxGrade + 1e-9; // a gradient that is there already may be exactly the limit
	if (Need > Limit) return Refuse(EChange::GroundGrade, T.Start.S, Need, Wish.MaxGrade);
	T.Grade = (std::max)(T.Grade, Need);
	for (const auto& [End, S] : {std::pair{T.Before, T.Start.S}, {T.After, T.End.S}})
		if (End.bKeep)
		{
			if (std::abs(*End.Grade) > Limit) return Refuse(EChange::GroundGrade, S, std::abs(*End.Grade), Wish.MaxGrade);
			T.Grade = (std::max)(T.Grade, std::abs(*End.Grade));
		}
	// Every height counts, also a short gap between two compared places.
	for (std::size_t I = 0; I < Ground.size(); ++I)
	{
		const double S = Ground[I].Station;
		if (S >= T.Start.S - 1e-6 && S <= T.End.S + 1e-6 && !std::isfinite(Ground[I].Height)) return Refuse(EChange::GroundGap, S);
		if (I > 0 && S > T.Start.S + 1e-6 && Ground[I - 1].Station < T.End.S - 1e-6 && !(S - Ground[I - 1].Station <= K_GroundStep)) return Refuse(EChange::GroundGap, (std::max)(Ground[I - 1].Station, T.Start.S));
	}

	const int Count = (std::max)(2, int(std::ceil(L / K_Sample)) + 1);
	T.Cost.From = T.Start.S;
	T.Cost.Step = L / (Count - 1);
	T.Cost.Y.reserve(Count);
	std::size_t G = 0;
	for (int I = 0; I < Count; ++I)
	{
		const double S = I + 1 == Count ? T.End.S : T.Start.S + I * T.Cost.Step;
		while (G + 2 < Ground.size() && Ground[G + 1].Station < S) ++G;
		if (Ground.size() < 2 || S < Ground[G].Station - 1e-6 || S > Ground[G + 1].Station + 1e-6) return Refuse(EChange::GroundGap, S);
		const double Part = std::clamp((S - Ground[G].Station) / (Ground[G + 1].Station - Ground[G].Station), 0., 1.);
		const double Z = Part == 0 ? Ground[G].Height : Part == 1 ? Ground[G + 1].Height : Ground[G].Height + (Ground[G + 1].Height - Ground[G].Height) * Part;
		if (!std::isfinite(Z)) return Refuse(EChange::GroundGap, S);
		T.Cost.Y.push_back(Z + Wish.Above);
	}
	T.Cost.Prepare();

	auto Path = Search(T);
	if (Path.empty() || !T.Fits(Path, 0, Path.size() - 1)) return Refuse(EChange::GroundNoWay, T.Start.S, Wish.Radius, Wish.MaxGrade);
	Fit(T, Path);

	std::vector<FProfilePointDesc> New(P.begin(), P.begin() + Wish.First);
	for (std::size_t I = 0; I < Path.size(); ++I)
	{
		const auto Slope = [&Path](std::size_t K) { return (Path[K + 1].Z - Path[K].Z) / (Path[K + 1].S - Path[K].S); };
		const bool bFirst = I == 0, bLast = I + 1 == Path.size();
		const std::optional<double> A = !bFirst ? Slope(I - 1) : T.Before.bKeep ? std::nullopt : T.Before.Grade, B = !bLast ? Slope(I) : T.After.bKeep ? std::nullopt : T.After.Grade;
		New.push_back({Path[I].S, Path[I].Z, A && B ? 2 * T.Half(*A, *B) : 0});
	}
	New.insert(New.end(), P.begin() + Wish.Last + 1, P.end());
	P = std::move(New);
	FinishHeights(R);
	if (!R.IsValid()) return R;
	const auto& Q = R.Track.Profile;
	for (std::size_t I = 0; I + 1 < Q.size(); ++I)
		if (Q[I].Station > T.Start.S - 1e-3 && Q[I + 1].Station < T.End.S + 1e-3 && std::abs((Q[I + 1].Elevation - Q[I].Elevation) / (Q[I + 1].Station - Q[I].Station)) > Wish.MaxGrade + 2e-9) return Refuse(EChange::GroundNoWay, Q[I].Station, Wish.Radius, Wish.MaxGrade);
	for (const auto& I : Describe(Q))
		if (I.Radius > 0 && I.Radius < Wish.Radius * (1 - 1e-9) && I.End > T.Start.S + 1e-6 && I.Begin < T.End.S - 1e-6) return Refuse(EChange::GroundNoWay, I.Begin, Wish.Radius, Wish.MaxGrade);
	return R;
}
}

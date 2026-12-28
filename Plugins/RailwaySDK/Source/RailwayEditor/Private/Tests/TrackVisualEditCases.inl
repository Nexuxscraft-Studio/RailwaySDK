#pragma once

// Cases for EditCore/TrackVisualEdit without engine types. Reference: a chain of short cells that know their construction and are cut, turned
// and put together as a whole. It has no stations, no maps and no rules, so it shares nothing with the product.

#include "EditCore/TrackVisualEdit.h"
#include "Tests/TrackPlacementCases.inl"
#include <random>

namespace Railway::Edit::Tests
{
using FLookList = std::vector<FLook>;

inline FLooks Carried(const FLookList& Looks, double Length, const std::vector<FStationPiece>& Map, double NewLength)
{
	const FLookSource Source{Looks, Length, Map};
	return CarryLooks(std::span(&Source, 1), NewLength);
}
inline void Expect(const FCheck& C, const std::string& Label, const FLookList& Actual, const FLookList& Wanted, double Tolerance = 1e-9)
{
	C.Near(Label + ": number of ranges", double(Actual.size()), double(Wanted.size()), 0);
	for (std::size_t I = 0; I < (std::min)(Actual.size(), Wanted.size()); ++I)
	{
		C.Near(Label + ": station " + std::to_string(I), Actual[I].From, Wanted[I].From, Tolerance);
		C.Near(Label + ": construction " + std::to_string(I), Actual[I].Look, Wanted[I].Look, 0);
		C.Near(Label + ": transition " + std::to_string(I), Actual[I].Blend, Wanted[I].Blend, Tolerance);
	}
}

/** Every operation once, with values that can be checked by hand. */
inline void LooksCarried(const FCheck& C)
{
	const FLookList Three{{0, 1}, {40, 2, 10}, {70, 3}};
	const std::vector<FStationPiece> Same{{0, 100, 0, 100}};
	C.True("Unchanged track: bit by bit", Carried(Three, 100, Same, 100).Looks == Three);
	Expect(C, "Turned", Carried(Three, 100, {{0, 100, 100, 0}}, 100).Looks, {{0, 3}, {30, 2}, {60, 1, 10}});

	auto R = Carried(Three, 100, {{0, 50, 0, 50}}, 50);
	Expect(C, "Split behind a transition, first", R.Looks, {{0, 1}, {40, 2, 10}});
	C.True("Nothing lost", R.Lost.empty());
	Expect(C, "Split behind a transition, second", Carried(Three, 100, {{50, 100, 0, 50}}, 50).Looks, {{0, 2}, {20, 3}});
	for (const double Cut : {36., 43.})
	{
		const auto A = Carried(Three, 100, {{0, Cut, 0, Cut}}, Cut), B = Carried(Three, 100, {{Cut, 100, 0, 100 - Cut}}, 100 - Cut);
		C.Near("Split inside a transition: named once", double(A.Lost.size() + B.Lost.size()), 1, 0);
		if (Cut < 40) Expect(C, "The change lies in the second part", B.Looks, {{0, 1}, {40 - Cut, 2}, {70 - Cut, 3}});
		else Expect(C, "The change lies in the first part", A.Looks, {{0, 1}, {40, 2}});
	}
	Expect(C, "Split at a change, first", Carried(Three, 100, {{0, 70, 0, 70}}, 70).Looks, {{0, 1}, {40, 2, 10}});
	Expect(C, "Split at a change, second", Carried(Three, 100, {{70, 100, 0, 30}}, 30).Looks, {{0, 3}});
	Expect(C, "Split 0.5 mm behind a change", Carried(Three, 100, {{69.9995, 100, 0, 30.0005}}, 30.0005).Looks, {{0, 3}});
	Expect(C, "Split 0.5 mm in front of a change", Carried(Three, 100, {{0, 70.0005, 0, 70.0005}}, 70.0005).Looks, {{0, 1}, {40, 2, 10}});

	// Joined: equal at the joint, different at the joint, and in front of the other track.
	const FLookList Other{{0, 3}, {25, 1}};
	const std::vector<FStationPiece> Behind{{0, 50, 100, 150}}, InFront{{0, 50, 0, 50}}, Moved{{0, 100, 50, 150}}, Turned{{0, 50, 150, 100}};
	const auto Both = [&](const std::vector<FStationPiece>& A, const std::vector<FStationPiece>& B)
	{
		const FLookSource Sources[]{{Three, 100, A}, {Other, 50, B}};
		return CarryLooks(Sources, 150).Looks;
	};
	Expect(C, "Joined, equal at the joint", Both(Same, Behind), {{0, 1}, {40, 2, 10}, {70, 3}, {125, 1}});
	Expect(C, "Joined, different at the joint", Both(Same, Turned), {{0, 1}, {40, 2, 10}, {70, 3}, {100, 1}, {125, 3}});
	Expect(C, "Joined in front", Both(Moved, InFront), {{0, 3}, {25, 1}, {90, 2, 10}, {120, 3}});

	// The part from 40 to 60 becomes twice as long: the change in the middle goes along, the ones behind are moved.
	const FLookList Inside{{0, 1}, {20, 2, 4}, {50, 1, 6}, {80, 3, 8}};
	Expect(C, "Longer element", Carried(Inside, 100, {{0, 40, 0, 40}, {40, 60, 40, 80}, {60, 100, 80, 120}}, 120).Looks, {{0, 1}, {20, 2, 4}, {60, 1, 12}, {100, 3, 8}});
	// Only a half of the transition is stretched. It is centred on its change again.
	Expect(C, "Transition over an element border", Carried({{0, 1}, {40, 2, 10}}, 100, {{0, 40, 0, 40}, {40, 60, 40, 80}, {60, 100, 80, 120}}, 120).Looks, {{0, 1}, {40, 2, 15}});
	R = Carried(Inside, 100, {{0, 40, 0, 40}, {40, 60, 40, 40.0004}, {60, 100, 40.0004, 80.0004}}, 80.0004);
	Expect(C, "Shorter than 1 mm: the change stays, its transition does not", R.Looks, {{0, 1}, {20, 2, 4}, {40.0002, 1}, {60.0004, 3, 8}});
	// Both ends stay and the straight in between loses its far part, with a change in it.
	R = Carried({{0, 1}, {35, 2, 4}, {80, 3}}, 100, {{0, 30, 0, 30}, {40, 100, 30, 90}}, 90);
	Expect(C, "Change in a part that is gone", R.Looks, {{0, 1}, {30, 2}, {70, 3}});
	C.Near("Its transition is named", double(R.Lost.size()), 1, 0);
	Expect(C, "New track in between", Carried({{0, 1}, {35, 2}, {80, 3}}, 100, {{0, 40, 0, 40}, {40, 100, 50, 110}}, 110).Looks, {{0, 1}, {35, 2}, {90, 3}});
	C.Near("Transition in a deleted part is not named", double(Carried(Three, 100, {{60, 100, 0, 40}}, 40).Lost.size()), 0, 0);

	// Damaged lists come out in order.
	const double NotANumber = std::numeric_limits<double>::quiet_NaN();
	Expect(C, "Damaged list", Carried({{0, 1}, {70, 3, NotANumber}, {40, 2, -5}, {NotANumber, 4}, {300, 5}}, 100, Same, 100).Looks, {{0, 1}, {40, 2}, {70, 3}});
	Expect(C, "Equal and nearly equal places", Carried({{0, 1}, {.0005, 2}, {30, 2}, {50, 3}, {50.0004, 4}, {99.9995, 1}}, 100, Same, 100).Looks, {{0, 2}, {50, 4}});
	Expect(C, "Transitions that overlap", Carried({{0, 1}, {40, 2, 20}, {55, 3, 20}}, 100, Same, 100).Looks, {{0, 1}, {40, 2, 20}, {55, 3}});
}

inline void LooksPainted(const FCheck& C)
{
	const FLookList Three{{0, 1}, {40, 2, 10}, {70, 3}};
	const auto Paint = [&](double From, double To, int Look, double From2, double To2)
	{
		const auto R = PaintLook(Three, 100, From, To, Look);
		C.Near("Start of the range", From, From2, 0);
		C.Near("End of the range", To, To2, 0);
		return R;
	};
	Expect(C, "In the middle", Paint(50, 60, 9, 50, 60).Looks, {{0, 1}, {40, 2, 10}, {50, 9}, {60, 2}, {70, 3}});
	Expect(C, "Turned around", Paint(60, 50, 9, 50, 60).Looks, {{0, 1}, {40, 2, 10}, {50, 9}, {60, 2}, {70, 3}});
	Expect(C, "Whole track", Paint(-5, 1e6, 9, 0, 100).Looks, {{0, 9}});
	Expect(C, "Nearly the whole track", Paint(.0009, 99.9992, 9, 0, 100).Looks, {{0, 9}});
	Expect(C, "Across two changes", Paint(20, 80, 9, 20, 80).Looks, {{0, 1}, {20, 9}, {80, 3}});
	Expect(C, "One range exactly: its transition stays", Paint(40.0005, 69.9995, 9, 40, 70).Looks, {{0, 1}, {40, 9, 10}, {70, 3}});
	Expect(C, "Same as in front", Paint(40, 70, 1, 40, 70).Looks, {{0, 1}, {70, 3}});
	Expect(C, "Same as before", Paint(45, 60, 2, 45, 60).Looks, Three);
	Expect(C, "Too short", Paint(50, 50.0005, 9, 50, 50.0005).Looks, Three);
	const auto Cut = Paint(42, 60, 9, 42, 60);
	Expect(C, "Inside a transition", Cut.Looks, {{0, 1}, {40, 2}, {42, 9}, {60, 2}, {70, 3}});
	C.Near("The transition is named", double(Cut.Lost.size()), 1, 0);

	C.Near("Room up to the start", LargestBlend(FLookList{{0, 1}, {20, 2}}, 1, 100), 40, 1e-12);
	C.Near("Room up to the end", LargestBlend(FLookList{{0, 1}, {95, 2}}, 1, 100), 10, 1e-12);
	C.Near("Room up to a change", LargestBlend(FLookList{{0, 1}, {40, 2}, {50, 3}}, 1, 100), 19.998, 1e-12);
	C.Near("Room up to a transition", LargestBlend(FLookList{{0, 1}, {40, 2, 10}, {50, 3}}, 2, 100), 10, 1e-12);
	C.Near("Room behind a change", LargestBlend(FLookList{{0, 1}, {40, 2}, {50, 3}}, 2, 100), 19.998, 1e-12);
	{
		const FLookList Full{{0, 1}, {40, 2}, {50, 3, LargestBlend(FLookList{{0, 1}, {40, 2}, {50, 3}}, 2, 100)}};
		const FStationPiece Turn[]{{0, 100, 100, 0}};
		const FLookSource Once[]{{Full, 100, Turn}};
		const auto There = CarryLooks(Once, 100);
		const FLookSource Twice[]{{There.Looks, 100, Turn}};
		const auto Back = CarryLooks(Twice, 100);
		Expect(C, "The largest transition survives turning twice", Back.Looks, Full);
		C.Near("Nothing lost", double(There.Lost.size() + Back.Lost.size()), 0, 0);
	}
	C.Near("No room", LargestBlend(FLookList{{0, 1}, {40, 2, 20}, {50, 3}}, 2, 100), 0, 0);
	C.Near("No change", LargestBlend(FLookList{{0, 1}}, 0, 100), 0, 0);
}

/** Random operations on several tracks against the chain of cells. */
inline void LooksRandom(const FCheck& C, int Rounds = 200, int* OutSteps = nullptr)
{
	struct FCell { double Length; int Look; };
	struct FTrack { FLookList Looks; std::vector<FCell> Cells; };
	std::mt19937_64 Random(609);
	const auto Real = [&](double A, double B) { return std::uniform_real_distribution<double>(A, B)(Random); };
	const auto Whole = [&](std::size_t N) { return std::size_t(std::uniform_int_distribution<std::uint64_t>(0, N - 1)(Random)); };
	const auto LengthOf = [](const FTrack& T) { double L = 0; for (const auto& P : T.Cells) L += P.Length; return L; };
	/** A border between cells at this place. Returns the number of cells in front of it. */
	const auto CutAt = [](std::vector<FCell>& Cells, double S)
	{
		double At = 0;
		for (std::size_t I = 0; I < Cells.size(); ++I)
		{
			if (S <= At + 1e-9) return I;
			if (S < At + Cells[I].Length - 1e-9)
			{
				const FCell Rest{At + Cells[I].Length - S, Cells[I].Look};
				Cells[I].Length = S - At;
				Cells.insert(Cells.begin() + I + 1, Rest);
				return I + 1;
			}
			At += Cells[I].Length;
		}
		return Cells.size();
	};
	int Steps = 0;
	for (int Round = 0; Round < Rounds; ++Round)
	{
		std::vector<FTrack> Tracks{{{{0, 0}}, std::vector<FCell>(100, FCell{1, 0})}};
		for (int Step = 0; Step < 60; ++Step, ++Steps)
		{
			const std::size_t N = Whole(Tracks.size());
			auto& T = Tracks[N];
			const double L = LengthOf(T);
			std::string What;
			switch (Whole(6))
			{
			case 0:
			case 1:
			{
				What = "paint";
				double From = Real(-.1, 1.1) * L, To = Real(-.1, 1.1) * L;
				const int Look = int(Whole(4));
				T.Looks = PaintLook(T.Looks, L, From, To, Look).Looks;
				if (To - From < K_LookGap) break;
				const std::size_t A = CutAt(T.Cells, From), B = CutAt(T.Cells, To);
				for (std::size_t I = A; I < B; ++I) T.Cells[I].Look = Look;
				break;
			}
			case 2:
			{
				What = "split";
				const double S = Real(.05, .95) * L;
				if (L < 1 || Tracks.size() > 6) break;
				const std::size_t At = CutAt(T.Cells, S);
				FTrack Second{Carried(T.Looks, L, {{S, L, 0, L - S}}, L - S).Looks, {T.Cells.begin() + At, T.Cells.end()}};
				T.Looks = Carried(T.Looks, L, {{0, S, 0, S}}, S).Looks;
				T.Cells.resize(At);
				Tracks.push_back(std::move(Second));
				break;
			}
			case 3:
			{
				What = "join";
				const std::size_t Other = Whole(Tracks.size());
				if (Other == N) break;
				const FTrack U = Tracks[Other];
				const double M = LengthOf(U);
				const bool bTurn = Whole(2) == 1, bFront = Whole(2) == 1;
				const std::vector<FStationPiece> Own{{0, L, bFront ? M : 0, bFront ? M + L : L}};
				const double A = bFront ? 0 : L;
				const std::vector<FStationPiece> Added{{0, M, bTurn ? A + M : A, bTurn ? A : A + M}};
				const FLookSource Sources[]{{T.Looks, L, Own}, {U.Looks, M, Added}};
				T.Looks = CarryLooks(Sources, L + M).Looks;
				auto Cells = U.Cells;
				if (bTurn) std::reverse(Cells.begin(), Cells.end());
				T.Cells.insert(bFront ? T.Cells.begin() : T.Cells.end(), Cells.begin(), Cells.end());
				Tracks.erase(Tracks.begin() + Other);
				break;
			}
			case 4:
				What = "reverse";
				T.Looks = Carried(T.Looks, L, {{0, L, L, 0}}, L).Looks;
				std::reverse(T.Cells.begin(), T.Cells.end());
				break;
			default:
			{
				What = "length";
				const double A = Real(0, .5) * L, B = A + Real(.1, .5) * L, F = Real(.5, 2), D = (B - A) * F;
				if (L < 1) break;
				T.Looks = Carried(T.Looks, L, {{0, A, 0, A}, {A, B, A, A + D}, {B, L, A + D, L - B + A + D}}, L - B + A + D).Looks;
				const std::size_t I0 = CutAt(T.Cells, A), I1 = CutAt(T.Cells, B);
				for (std::size_t I = I0; I < I1; ++I) T.Cells[I].Length *= F;
			}
			}
			for (const auto& Now : Tracks)
			{
				const double Total = LengthOf(Now);
				double At = 0;
				for (const auto& Cell : Now.Cells)
				{
					const double S = At + Cell.Length / 2;
					At += Cell.Length;
					std::size_t I = Now.Looks.size() - 1;
					while (I > 0 && Now.Looks[I].From > S) --I;
					// Changes that were closer than 1 mm have been merged.
					const bool bNear = std::any_of(Now.Looks.begin(), Now.Looks.end(), [S](const auto& X) { return std::abs(X.From - S) < .02; }) || S < .02 || S > Total - .02 || Cell.Length < .02;
					if (!bNear && Now.Looks[I].Look != Cell.Look) C.Near("Random " + What + ": construction as in the chain of cells", Now.Looks[I].Look, Cell.Look, 0);
				}
				for (std::size_t I = 1; I < Now.Looks.size(); ++I)
					if (Now.Looks[I].Look == Now.Looks[I - 1].Look || Now.Looks[I].From - Now.Looks[I - 1].From < K_LookGap - 1e-9 || Now.Looks[I].From > Total - K_LookGap + 1e-9) C.True("Random " + What + ": the list is tidy", false);
			}
		}
	}
	C.True("Random operations were done", Steps == Rounds * 60);
	if (OutSteps) *OutSteps = Steps;
}
}

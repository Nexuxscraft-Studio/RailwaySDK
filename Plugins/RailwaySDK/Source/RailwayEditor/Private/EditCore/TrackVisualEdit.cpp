#include "EditCore/TrackVisualEdit.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Edit
{
namespace
{
// Half of the slack in FRailwayStoredTrack::CheckVisualChanges, so that rounding never makes a tidy result invalid there.
constexpr double K_Slack = 5e-10;

struct FItem
{
	FLook L;
	std::size_t Source = 0;
	double Was = 0; // station of the change in its source
};

/** The rules for a stored list. A list that keeps them comes out as it went in. */
FLooks Tidied(std::vector<FItem> Items, double Length)
{
	FLooks R;
	std::erase_if(Items, [](const FItem& I) { return !std::isfinite(I.L.From); });
	std::stable_sort(Items.begin(), Items.end(), [](const FItem& A, const FItem& B) { return A.L.From < B.L.From; });
	std::vector<FItem> Out;
	const auto Lose = [&R](FItem& I)
	{
		if (I.L.Blend > 0) R.Lost.push_back({I.Source, I.Was});
		I.L.Blend = 0;
	};
	for (auto& I : Items)
	{
		if (!(I.L.Blend > 0) || !std::isfinite(I.L.Blend)) I.L.Blend = 0;
		if (I.L.Blend < K_LookGap) Lose(I); // nothing that could be seen
		if (Out.empty())
		{
			Lose(I);
			I.L.From = 0;
			Out.push_back(I);
		}
		else if (I.L.From < K_LookGap - K_Slack)
		{
			Lose(I);
			Out[0].L.Look = I.L.Look;
		}
		else if (I.L.From > Length - K_LookGap + K_Slack) Lose(I);
		else if (I.L.Look == Out.back().L.Look) continue;
		else if (Out.size() > 1 && I.L.From - Out.back().L.From < K_LookGap - K_Slack)
		{
			Lose(I);
			Lose(Out.back());
			Out.back().L.Look = I.L.Look;
			if (Out[Out.size() - 2].L.Look == I.L.Look) Out.pop_back();
		}
		else Out.push_back(I);
	}
	double Used = 0;
	double Free = 0; // from here a transition can begin. Same rule as in front of a change, so that turned track stays valid.
	for (std::size_t I = 1; I < Out.size(); ++I)
	{
		const double S = Out[I].L.From, Half = Out[I].L.Blend / 2;
		const double Behind = I + 1 < Out.size() ? Out[I + 1].L.From - K_LookGap : Length;
		if ((Half > 0 && S - Half < Free - K_Slack) || S - Used < K_LookGap - K_Slack || S + Half > Behind + K_Slack) Lose(Out[I]);
		Used = S + Out[I].L.Blend / 2;
		Free = (std::max)(Used, S + K_LookGap);
	}
	for (const auto& I : Out) R.Looks.push_back(I.L);
	if (R.Looks.empty()) R.Looks.push_back({});
	return R;
}

/** New station in a piece. Track that only moved keeps its distances exactly. */
double Placed(const FStationPiece& M, double S)
{
	const double Old = M.From1 - M.From0, New = M.To1 - M.To0;
	if (std::abs(New - Old) <= K_Slack) return M.To0 + (S - M.From0);
	if (std::abs(New + Old) <= K_Slack) return M.To0 - (S - M.From0);
	return M.To0 + New * ((S - M.From0) / Old);
}

/** Length of a transition after the change; 0 if a part of it is gone. */
double CarriedBlend(const FLook& Change, std::span<const FStationPiece> Map)
{
	const double Begin = Change.From - Change.Blend / 2, End = Change.From + Change.Blend / 2;
	double Covered = 0, Low = std::numeric_limits<double>::infinity(), High = -Low;
	for (const auto& M : Map)
	{
		const double A = (std::max)(Begin, M.From0), B = (std::min)(End, M.From1);
		if (!(B > A)) continue;
		Covered += B - A;
		for (const double S : {Placed(M, A), Placed(M, B)})
		{
			Low = (std::min)(Low, S);
			High = (std::max)(High, S);
		}
	}
	if (Covered < Change.Blend - 1e-6) return 0;
	return std::abs(High - Low - Change.Blend) <= K_Slack ? Change.Blend : High - Low;
}
}

FLooks CarryLooks(std::span<const FLookSource> Sources, double Length)
{
	std::vector<FItem> Items;
	std::vector<FLostBlend> Lost;
	for (std::size_t N = 0; N < Sources.size(); ++N)
	{
		const auto& Source = Sources[N];
		std::vector<FItem> Given;
		for (const auto& L : Source.Looks) Given.push_back({L, N, L.From});
		const auto Old = Tidied(std::move(Given), Source.Length);
		for (const auto& L : Old.Lost) Lost.push_back({N, L.Station});
		const auto& Looks = Old.Looks;

		// A transition outside of all pieces is gone together with its track, which needs no message.
		double First = std::numeric_limits<double>::infinity(), Last = -First;
		for (const auto& M : Source.Map)
		{
			First = (std::min)(First, M.From0);
			Last = (std::max)(Last, M.From1);
		}
		std::vector<double> Blends;
		for (const auto& L : Looks)
		{
			Blends.push_back(L.Blend > 0 ? CarriedBlend(L, Source.Map) : 0);
			if (L.Blend > 0 && Blends.back() == 0 && L.From >= First - K_Slack && L.From <= Last + K_Slack) Lost.push_back({N, L.From});
		}
		for (const auto& M : Source.Map)
		{
			const bool bTurned = M.To1 < M.To0;
			// A border of a piece that is only a rounding error away from a change is that change.
			double From0 = M.From0, From1 = M.From1;
			for (const auto& L : Looks)
			{
				if (std::abs(L.From - M.From0) <= K_Slack) From0 = L.From;
				if (std::abs(L.From - M.From1) <= K_Slack) From1 = L.From;
			}
			for (std::size_t I = 0; I < Looks.size(); ++I)
			{
				const double A = (std::max)(Looks[I].From, From0), B = I + 1 < Looks.size() ? (std::min)(Looks[I + 1].From, From1) : From1;
				if (!(B > A)) continue;
				// The change at the start of this range: of turned track it is the one at its old end.
				const std::size_t Change = bTurned ? I + 1 : I;
				const double Edge = bTurned ? B : A;
				const bool bChange = Change > 0 && Change < Looks.size() && Looks[Change].From == Edge;
				Items.push_back({{Placed(M, Edge), Looks[I].Look, bChange ? Blends[Change] : 0}, N, Edge});
			}
		}
	}
	FLooks R = Tidied(std::move(Items), Length);
	R.Lost.insert(R.Lost.begin(), Lost.begin(), Lost.end());
	return R;
}

FLooks PaintLook(std::span<const FLook> Input, double Length, double& From, double& To, int Look)
{
	std::vector<FItem> Items;
	for (const auto& L : Input) Items.push_back({L, 0, L.From});
	FLooks Old = Tidied(std::move(Items), Length);
	if (To < From) std::swap(From, To);
	const auto Snap = [&](double& S)
	{
		S = std::clamp(S, 0., Length);
		double Best = S, Least = K_LookGap;
		const auto Try = [&](double Place) { if (std::abs(Place - S) < Least) { Least = std::abs(Place - S); Best = Place; } };
		Try(0);
		Try(Length);
		for (const auto& L : Old.Looks) Try(L.From);
		S = Best;
	};
	Snap(From);
	Snap(To);
	if (!(To - From >= K_LookGap - K_Slack)) return Old;

	Items.clear();
	FItem Begin{{From, Look, 0}, 0, From}, End{{To, Old.Looks[0].Look, 0}, 0, To};
	for (const auto& L : Old.Looks)
	{
		if (L.From < From) Items.push_back({L, 0, L.From});
		if (L.From == From) Begin.L.Blend = L.Blend;
		if (L.From <= To) End.L.Look = L.Look;
		if (L.From == To) End.L.Blend = L.Blend;
	}
	Items.push_back(Begin);
	if (To < Length) Items.push_back(End);
	for (const auto& L : Old.Looks)
		if (L.From > To) Items.push_back({L, 0, L.From});
	FLooks R = Tidied(std::move(Items), Length);
	R.Lost.insert(R.Lost.begin(), Old.Lost.begin(), Old.Lost.end());
	return R;
}

double LargestBlend(std::span<const FLook> Looks, std::size_t Index, double Length)
{
	if (Index == 0 || Index >= Looks.size()) return 0;
	const double S = Looks[Index].From;
	const double Before = S - (Index > 1 ? Looks[Index - 1].From + (std::max)(Looks[Index - 1].Blend / 2, K_LookGap) : 0);
	const double Behind = Index + 1 < Looks.size() ? Looks[Index + 1].From - (std::max)(Looks[Index + 1].Blend / 2, K_LookGap) - S : Length - S;
	return (std::max)(0., 2 * (std::min)(Before, Behind));
}
}

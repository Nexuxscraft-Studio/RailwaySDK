#include "RenderGeometry/TrackJoints.h"
#include "RenderGeometry/Extrusion.h"
#include "RenderDigest.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <tuple>

namespace Railway::Rendering
{
namespace
{
constexpr double K_Slack = 1e-6; // m; a grid that simply continues is never touched because of rounding

struct FSleeperRange
{
	std::int64_t First = 0, Last = -1;
	std::int64_t Num() const { return Last - First + 1; }
};

// Longer than any distance between two sleepers. A shorter part without sleepers may still have them too close on both sides.
bool IsEmpty(const FTrackPart &Part) { return !(Part.Sleepers.Spacing > 0) && Part.D1 - Part.D0 >= 2; }

FSleeperRange SleepersOf(const FTrackPart &Part, bool bLastPart)
{
	const auto &G = Part.Sleepers;
	if (!(G.Spacing > 0 && Part.D1 >= Part.D0 && (std::abs(Part.D1) + std::abs(G.GridOffset)) / G.Spacing < 0x1p50))
		return {};
	FSleeperRange R{G.FirstAtOrAfter(Part.D0), G.FirstAtOrAfter(Part.D1)};
	// The place where two constructions meet belongs to the second one.
	if (!(bLastPart && G.Distance(R.Last) == Part.D1)) --R.Last;
	return R;
}

// One part, seen on the way along connected tracks.
struct FNode
{
	std::int32_t Track = 0, Part = 0;
	bool bForward = true;
	FNode Turned() const { return {Track, Part, !bForward}; }
	bool IsSamePart(const FNode &N) const { return Track == N.Track && Part == N.Part; }
};

struct FEntry
{
	FNode Node;
	const FTrackPart *Part = nullptr;
	FSleeperRange Range;
	bool bSeparator = false;
	double At = 0, X = 0; // distance along the track that lies at the coordinate X of the group
	double ToX(double D) const { return X + (Node.bForward ? D - At : At - D); }
	double ToDistance(double Place) const { return At + (Node.bForward ? Place - X : X - Place); }
};

struct FKept
{
	size_t Entry = 0;
	std::int64_t K = 0;
};

class FJointSolver
{
public:
	explicit FJointSolver(const FTrackSurroundings &In) : S(In) {}

	void Solve(FNode Start, std::vector<FSleeperFit> &Out)
	{
		const auto &Track = S.Tracks[Start.Track];
		const bool bLast = Start.Part + 1 == int(Track.Parts.size());
		if (Solved.size() != Track.Parts.size()) Solved.assign(Track.Parts.size(), false);
		if (Solved[Start.Part] || !(Track.Parts[Start.Part].Sleepers.Spacing > 0)) return;
		if (SeparatesJoints(Track.Parts[Start.Part], bLast))
		{
			for (bool bForward : {false, true})
			{
				std::vector<FNode> Nodes{{Start.Track, Start.Part, bForward}};
				Walk(Nodes, false);
				Resolve(Nodes, false, Start.Track, Out);
			}
			return;
		}
		std::vector<FNode> Nodes{Start};
		if (Walk(Nodes, true)) return Resolve(Nodes, true, Start.Track, Out);
		std::vector<FNode> Back{Start.Turned()};
		Walk(Back, false);
		std::vector<FNode> All;
		for (size_t I = Back.size(); I-- > 1;) All.push_back(Back[I].Turned());
		All.insert(All.end(), Nodes.begin(), Nodes.end());
		Resolve(All, false, Start.Track, Out);
	}

private:
	const FTrackSurroundings &S;
	std::vector<bool> Solved; // parts of the track that need no solution of their own

	const FTrackPart &PartOf(const FNode &N) const { return S.Tracks[N.Track].Parts[N.Part]; }
	bool IsLast(const FNode &N) const { return N.Part + 1 == int(S.Tracks[N.Track].Parts.size()); }
	bool LeavesTrack(const FNode &N) const { return N.bForward ? IsLast(N) : N.Part == 0; }

	bool Next(const FNode &N, FNode &Out) const
	{
		if (!LeavesTrack(N))
		{
			Out = {N.Track, N.Part + (N.bForward ? 1 : -1), N.bForward};
			return true;
		}
		const auto *Joint = S.FindJoint(N.Track, N.bForward);
		if (!Joint) return false;
		const bool bIsFirst = Joint->First == N.Track && Joint->bFirstAtEnd == N.bForward;
		const auto Other = bIsFirst ? Joint->Second : Joint->First;
		const bool bAtEnd = bIsFirst ? Joint->bSecondAtEnd : Joint->bFirstAtEnd;
		if (Other < 0 || Other >= int(S.Tracks.size()) || S.Tracks[Other].Parts.empty()) return false;
		Out = {Other, bAtEnd ? int(S.Tracks[Other].Parts.size()) - 1 : 0, !bAtEnd};
		return true;
	}

	// Does the first side of the border behind N keep its sleeper?
	bool IsFirstSide(const FNode &N) const
	{
		if (!LeavesTrack(N)) return N.bForward;
		const auto *Joint = S.FindJoint(N.Track, N.bForward);
		return Joint && Joint->First == N.Track && Joint->bFirstAtEnd == N.bForward;
	}

	// Follows the track up to a part that separates, to a free end or to a part without sleepers. True: a closed loop.
	bool Walk(std::vector<FNode> &Nodes, bool bLoop) const
	{
		size_t Limit = 2;
		for (const auto &T : S.Tracks) Limit += T.Parts.size();
		FNode N;
		while (Nodes.size() < Limit && Next(Nodes.back(), N))
		{
			if (bLoop && N.IsSamePart(Nodes.front())) return true;
			if (IsEmpty(PartOf(N))) return false;
			Nodes.push_back(N);
			if (SeparatesJoints(PartOf(N), IsLast(N))) return false;
		}
		return false;
	}

	using FNodeKey = std::tuple<std::uint64_t, std::int32_t, bool>;
	FNodeKey KeyOf(const FNode &N, bool bEnd) const { return {S.Tracks[N.Track].Key, N.Part, bEnd}; }

	// The same order and direction for everybody, so that rounding cannot give two answers.
	void Order(std::vector<FNode> &Nodes, bool bLoop) const
	{
		auto Turn = [&]
		{
			std::reverse(Nodes.begin(), Nodes.end());
			for (auto &N : Nodes) N = N.Turned();
		};
		if (!bLoop)
		{
			if (KeyOf(Nodes.back(), !Nodes.back().bForward) < KeyOf(Nodes.front(), Nodes.front().bForward)) Turn();
			return;
		}
		auto Least = [&]
		{
			return std::min_element(Nodes.begin(), Nodes.end(), [&](const auto &A, const auto &B) { return KeyOf(A, false) < KeyOf(B, false); });
		};
		if (!Least()->bForward) Turn();
		std::rotate(Nodes.begin(), Least(), Nodes.end());
	}

	void Resolve(std::vector<FNode> Nodes, bool bLoop, std::int32_t Track, std::vector<FSleeperFit> &Out)
	{
		Order(Nodes, bLoop);
		const size_t N = Nodes.size();
		std::vector<FEntry> Entries(N);
		std::vector<double> Ends(N); // X where the entry ends
		double X = 0;
		for (size_t I = 0; I < N; ++I)
		{
			auto &E = Entries[I];
			E.Node = Nodes[I];
			E.Part = &PartOf(E.Node);
			E.Range = SleepersOf(*E.Part, IsLast(E.Node));
			E.bSeparator = !bLoop && (I == 0 || I + 1 == N) && SeparatesJoints(*E.Part, IsLast(E.Node));
			// Coordinates start at the first border, not at the far end of a long track.
			const bool bFromBorder = I == 0 && E.bSeparator;
			E.At = E.Node.bForward != bFromBorder ? E.Part->D0 : E.Part->D1;
			E.X = X;
			if (!bFromBorder) X += E.Part->D1 - E.Part->D0;
			Ends[I] = X;
			if (E.Node.Track == Track && !E.bSeparator) Solved[E.Node.Part] = true;
		}
		if (N == 1 && !bLoop) return; // free ends
		const double Period = X;

		std::map<double, FKept> Kept;
		auto SpacingOf = [&](const FKept &A) { return Entries[A.Entry].Part->Sleepers.Spacing; };
		auto GridOf = [&](const FKept &A) -> const FSleeperGrid & { return Entries[A.Entry].Part->Sleepers; };
		auto Place = [&](size_t I, std::int64_t K) { return Entries[I].ToX(Entries[I].Part->Sleepers.Distance(K)); };
		auto IsFree = [&](double At, const FKept &New)
		{
			if (Kept.empty()) return true;
			auto Fits = [&](double Distance, const FKept &Other) { return Distance >= MinSleeperDistance(GridOf(New), GridOf(Other)) - K_Slack; };
			const auto After = Kept.lower_bound(At);
			if (After != Kept.end() ? !Fits(After->first - At, After->second) : bLoop && !Fits(Kept.begin()->first + Period - At, Kept.begin()->second)) return false;
			if (After != Kept.begin()) return Fits(At - std::prev(After)->first, std::prev(After)->second);
			return !bLoop || Fits(At + Period - Kept.rbegin()->first, Kept.rbegin()->second);
		};

		// Of a separating part only the two sleepers next to the border count; the second one always stays.
		auto Candidates = [&](size_t I)
		{
			const auto &E = Entries[I];
			std::vector<std::int64_t> Ids;
			if (!E.bSeparator)
				for (auto K = E.Range.First; K <= E.Range.Last; ++K) Ids.push_back(K);
			else Ids.push_back((I == 0) == E.Node.bForward ? E.Range.Last : E.Range.First);
			return Ids;
		};
		for (size_t I : {size_t(0), N - 1})
			if (Entries[I].bSeparator)
			{
				const auto K = (I == 0) == Entries[I].Node.bForward ? Entries[I].Range.Last - 1 : Entries[I].Range.First + 1;
				Kept.emplace(Place(I, K), FKept{I, K});
			}

		// The first side of every border decides before the second one. A loop without a beginning starts at its first part.
		std::vector<int> Waiting(N);
		std::vector<std::vector<size_t>> Followers(N);
		for (size_t I = 0; I < (bLoop ? N : N - 1); ++I)
		{
			const size_t J = (I + 1) % N;
			if (I == J) continue;
			const bool bFirst = IsFirstSide(Nodes[I]);
			++Waiting[bFirst ? J : I];
			Followers[bFirst ? I : J].push_back(bFirst ? J : I);
		}
		std::priority_queue<size_t, std::vector<size_t>, std::greater<>> Ready;
		std::vector<bool> Done(N);
		for (size_t I = 0; I < N; ++I)
			if (!Waiting[I]) Ready.push(I);
		size_t Oldest = 0;
		for (size_t Count = 0; Count < N; ++Count)
		{
			size_t I;
			if (Ready.empty())
			{
				while (Done[Oldest]) ++Oldest;
				I = Oldest;
			}
			else
			{
				I = Ready.top();
				Ready.pop();
			}
			Done[I] = true;
			for (size_t J : Followers[I])
				if (--Waiting[J] == 0 && !Done[J]) Ready.push(J);
			for (const auto K : Candidates(I))
			{
				const FKept New{I, K};
				const double At = Place(I, K);
				if (IsFree(At, New)) Kept.emplace(At, New);
				else if (Nodes[I].Track == Track) Out[Nodes[I].Part].Removed.push_back(K);
			}
		}

		auto Fill = [&](double A, const FKept &Left, double B, const FKept &Right, bool bAround)
		{
			double Largest = std::max(SpacingOf(Left), SpacingOf(Right));
			// Around a loop the way can lead through all parts back to the first one.
			for (size_t I = Left.Entry, Steps = bAround ? N + Right.Entry - Left.Entry : Right.Entry - Left.Entry; Steps-- > 0; I = (I + 1) % N)
			{
				if (!(Entries[I].Part->Sleepers.Spacing > 0)) return; // there are to be none
				Largest = std::max(Largest, Entries[I].Part->Sleepers.Spacing);
			}
			const double Gap = B - A;
			if (!(Gap > K_MaxSleeperGap * Largest + K_Slack)) return;
			// One sleeper in the middle; more only if several parts in between are too short for any sleeper.
			const double Count = std::ceil((Gap - K_Slack) / (K_MaxSleeperGap * Largest));
			if (Gap / Count < MinSleeperDistance(GridOf(Left), GridOf(Right)) - K_Slack) return;
			for (double J = 1; J < Count; ++J)
			{
				double At = A + Gap * J / Count;
				if (bLoop && At >= Period) At -= Period;
				size_t I = 0;
				while (I + 1 < N && At > Ends[I] + 1e-9) ++I;
				// Exactly on a border it belongs to the first side.
				if (I + 1 < N && At > Ends[I] - 1e-9 && !IsFirstSide(Nodes[I])) ++I;
				const auto &E = Entries[I];
				if (E.Node.Track == Track) Out[E.Node.Part].Added.push_back(std::clamp(E.ToDistance(At), E.Part->D0, E.Part->D1));
			}
		};
		for (auto It = Kept.begin(); It != Kept.end(); ++It)
		{
			const auto After = std::next(It);
			if (After != Kept.end()) Fill(It->first, It->second, After->first, After->second, false);
			else if (bLoop) Fill(It->first, It->second, Kept.begin()->first + Period, Kept.begin()->second, true);
		}
	}
};

template<class T>
void SortUnique(std::vector<T> &Values)
{
	std::sort(Values.begin(), Values.end());
	Values.erase(std::unique(Values.begin(), Values.end()), Values.end());
}

std::uint64_t HashBed(const FCompiledSection &Bed, double Side)
{
	FChunkDigest H;
	H.Word(Bed.bClosed);
	// The upper surface and the depth determine everything. Points are doubled at hard edges, which does not change the shape.
	std::vector<const FRingEntry *> Points;
	for (const auto &P : Bed.Ring)
	{
		if (Points.size() <= P.ProfileVertex) Points.resize(P.ProfileVertex + size_t(1));
		Points[P.ProfileVertex] = &P;
	}
	if (Bed.bClosed)
	{
		H.Add(Points.front()->Z - Points.back()->Z);
		Points.resize(Points.size() - 2);
	}
	if (Side < 0) std::reverse(Points.begin(), Points.end());
	for (const auto *P : Points)
	{
		H.Add(Side * P->W + 0.); // no negative zero
		H.Add(P->Z + 0.);
		H.Word(static_cast<std::uint8_t>(P->Anchor));
	}
	return H.Value | 1; // 0 means no bed
}
} // namespace

std::int64_t FSleeperGrid::FirstAtOrAfter(double D) const
{
	auto K = static_cast<std::int64_t>(std::ceil((D - GridOffset) / Spacing));
	while (Distance(K - 1) >= D) --K;
	while (Distance(K) < D) ++K;
	return K;
}

const FTrackJoint *FTrackSurroundings::FindJoint(std::int32_t Track, bool bAtEnd) const
{
	for (const auto &J : Joints)
		if ((J.First == Track && J.bFirstAtEnd == bAtEnd) || (J.Second == Track && J.bSecondAtEnd == bAtEnd)) return &J;
	return nullptr;
}

double MinSleeperDistance(const FSleeperGrid &A, const FSleeperGrid &B)
{
	const double Smaller = std::min(A.Spacing, B.Spacing);
	// A construction with sleepers nearly side by side must still be able to continue.
	return std::min(Smaller, std::max(Smaller / 2, (A.Width + B.Width) / 2 + K_SleeperClearance));
}

bool SeparatesJoints(const FTrackPart &Part, bool bLastPart)
{
	return IsEmpty(Part) || SleepersOf(Part, bLastPart).Num() >= 3;
}

std::vector<FSleeperFit> FitSleepers(const FTrackSurroundings &S, std::int32_t Track)
{
	std::vector<FSleeperFit> Out(S.Tracks.at(Track).Parts.size());
	FJointSolver Solver(S);
	for (std::int32_t I = 0; I < int(Out.size()); ++I) Solver.Solve({Track, I, true}, Out);
	for (auto &Fit : Out)
	{
		SortUnique(Fit.Removed);
		SortUnique(Fit.Added);
	}
	return Out;
}

FJointFit FitJoints(const FTrackSurroundings &S, std::int32_t Track)
{
	FJointFit Out;
	Out.Sleepers = FitSleepers(S, Track);
	for (int End = 0; End < 2; ++End)
	{
		const bool bAtEnd = End == 1;
		const auto *Joint = S.FindJoint(Track, bAtEnd);
		if (!Joint) continue;
		const bool bIsFirst = Joint->First == Track && Joint->bFirstAtEnd == bAtEnd;
		const auto Other = bIsFirst ? Joint->Second : Joint->First;
		const bool bOtherAtEnd = bIsFirst ? Joint->bSecondAtEnd : Joint->bFirstAtEnd;
		if (Other < 0 || Other >= int(S.Tracks.size()) || S.Tracks[Other].Parts.empty() || S.Tracks[Track].Parts.empty()) continue;
		const auto &A = S.Tracks[Track], &B = S.Tracks[Other];
		const auto &P = bAtEnd ? A.Parts.back() : A.Parts.front(), &Q = bOtherAtEnd ? B.Parts.back() : B.Parts.front();
		// Both tracks meet at the reference line. With another pivot of the cant one of them lies higher.
		const double Step = std::abs((bAtEnd ? A.PivotEnd : A.PivotStart) - (bOtherAtEnd ? B.PivotEnd : B.PivotStart));
		if (Step > 1e-4) continue;
		Out.bCloseRails[End] = !P.RailsAtJoint || P.RailsAtJoint != Q.RailsAtJoint;
		// Seen from the other direction left and right change places.
		Out.bCloseBed[End] = P.Bed != (bAtEnd == bOtherAtEnd ? Q.BedMirrored : Q.Bed);
	}
	return Out;
}

FTrackPart DescribePart(const FCompiledTrackVisual &V, double D0, double D1)
{
	FTrackPart Part;
	Part.D0 = D0;
	Part.D1 = D1;
	if (V.Sleepers) Part.Sleepers = {V.Sleepers->Spacing, V.Sleepers->GridOffset, V.Sleepers->Width};
	FChunkDigest H;
	if (V.RailMesh)
	{
		const auto &M = V.RailMesh->Mesh;
		H.Word(M.SourceHash);
		H.Add(V.RailMesh->Inclination);
		H.Add(V.RailMesh->OriginLateral);
		// Without slices in between the mesh has the same cross-section everywhere. Otherwise it depends on the phase, which starts again on every track.
		if (M.SourceSlices.size() == 2) Part.RailsAtJoint = H.Value | 1;
		else
		{
			H.Word(static_cast<std::uint8_t>(M.Repeat));
			H.Add(M.SegmentLength); H.Add(M.PhaseOffset); H.Add(M.MaxStretch);
		}
		Part.Rails = H.Value | 1;
	}
	else
	{
		H.Word(V.Rail.has_value());
		if (V.Rail && !V.Rail->Lods.empty())
			for (const auto &P : V.Rail->Lods.front().Ring) { H.Add(P.W); H.Add(P.Z); }
		else H.Add(V.Gauge);
		Part.Rails = Part.RailsAtJoint = H.Value | 1;
	}
	if (V.Trackbed)
	{
		Part.Bed = HashBed(*V.Trackbed, 1);
		Part.BedMirrored = HashBed(*V.Trackbed, -1);
	}
	return Part;
}
} // namespace Railway::Rendering

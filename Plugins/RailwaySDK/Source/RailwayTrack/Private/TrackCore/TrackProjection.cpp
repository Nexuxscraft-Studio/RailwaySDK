#include "TrackCore/TrackProjection.h"
#include "TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
#include "ProjectionInterior.inl"

// Direction is +1 at a start and -1 at an end. Snapping is handled
// separately using the solved station, never a bound on the residual.
static bool GrowsInward(FProjectionSample Sample, double Direction, double K, double Rate)
{
	const double Inward = Direction * Sample.Value;
	if (Inward != 0) return Inward > 0;
	if (Sample.Derivative != 0) return Sample.Derivative > 0;
	if (K == 0) return false;
	return Direction * (-Rate / K) > 0;
}

ETrackStatus FTrackAlignment::ProjectPoint(const FTrackVec3& Q, const FTrackProjectionOptions& Options,
	std::span<FTrackProjection> Out, std::int32_t& Count) const
{
	return ProjectPointNear(Q, FStation{}, HorizontalLength, Options, Out, Count);
}

ETrackStatus FTrackAlignment::ProjectPointNear(const FTrackVec3& Q, FStation Hint, double Window,
	const FTrackProjectionOptions& Options, std::span<FTrackProjection> Out, std::int32_t& Count,
	FTrackCursor* Cursor) const
{
	using namespace EProjectionFlags;
	Count = 0;
	if (Out.empty() || Profile.empty() || !std::isfinite(Q.X) || !std::isfinite(Q.Y) || !std::isfinite(Q.Z)
		|| !std::isfinite(Hint.Value) || !std::isfinite(Window) || Window <= 0
		|| !std::isfinite(Options.MaxPlanDistance) || Options.MaxPlanDistance <= 0
		|| !(Options.MaxVerticalDistance >= 0) || Options.MaxCandidates < 1)
		return ETrackStatus::InvalidInput;

	const double Mid = std::clamp(Hint.Value, 0.0, HorizontalLength);
	const double First = std::max(0.0, Mid - Window);
	const double Last = std::min(HorizontalLength, Mid + Window);
	const FTrackVec2 Point{Q.X, Q.Y};
	const auto Limit = std::min<std::size_t>(Out.size(), Options.MaxCandidates);
	bool Overflow = false, Failed = false;
	auto Less = [](const FTrackProjection& A, const FTrackProjection& B)
	{
		return A.Distance3D == B.Distance3D ? A.Station < B.Station : A.Distance3D < B.Distance3D;
	};
	auto Pass = [&](const FHorizontalElement& E)
	{
		return std::hypot(Q.X - std::clamp(Q.X, E.BoxMin.X, E.BoxMax.X),
			Q.Y - std::clamp(Q.Y, E.BoxMin.Y, E.BoxMax.Y)) <= Options.MaxPlanDistance;
	};
	const auto StartIndex = FindElementAtStation(FStation(First), ETrackSide::After,
		EOutOfRangePolicy::Clamp, Cursor).Value.Index;
	// Include the left neighbour when the window opens exactly at a joint.
	const bool AtJoint = StartIndex > 0 && Horizontal[StartIndex].StartStation.Value == First;
	struct FBoundaryRoot
	{
		bool Found = false;
		bool Converged = true;
		void Include(bool Ok) { Found = true; Converged &= Ok; }
	};
	FBoundaryRoot PreviousSnap;
	for (auto I = StartIndex - (AtJoint ? 1 : 0); I < GetElementCount(); ++I)
	{
		const auto& E = Horizontal[I];
		if (E.StartStation.Value > Last) break;
		const auto LeftSnap = PreviousSnap;
		PreviousSnap = {};
		const bool Visible = Pass(E);
		if (!Visible && !(I && Pass(Horizontal[I - 1]))) continue;

		auto Add = [&](FStation S, std::uint8_t Flags, bool Converged = true)
		{
			if (S.Value < First || S.Value > Last) return;
			const auto P = EvaluateReferencePosition(S, EOutOfRangePolicy::Reject, Cursor);
			if (!P.IsOk()) return;
			const auto D = Q - P.Value;
			const double Plan = std::hypot(D.X, D.Y);
			if (Plan > Options.MaxPlanDistance || std::abs(D.Z) > Options.MaxVerticalDistance) return;
			Failed |= !Converged;
			const double H = EvaluateHeading(S).Value;
			FTrackProjection Candidate{S, I, E.Id, P.Value, D.Y * std::cos(H) - D.X * std::sin(H),
				D.Z, std::hypot(Plan, D.Z), Flags};

			// Exact top-k in caller storage. Every minimum is evaluated independently.
			if (static_cast<std::size_t>(Count) == Limit)
			{
				Overflow = true;
				if (!Less(Candidate, Out.front())) return;
				std::pop_heap(Out.begin(), Out.begin() + Count, Less);
				--Count;
			}
			Out[Count++] = Candidate;
			std::push_heap(Out.begin(), Out.begin() + Count, Less);
		};

		FBoundaryRoot StartSnap;
		if (Visible)
		{
			FindInterior(E, Point, First - E.StartStation.Value, Last - E.StartStation.Value, [&](double U, bool Amb, bool Ok)
			{
				if (U <= K_StationAbsoluteTolerance) StartSnap.Include(Ok);
				else if (E.Length - U <= K_StationAbsoluteTolerance) PreviousSnap.Include(Ok);
				else Add(E.StartStation + U, Amb ? Ambiguous : None, Ok);
			});
		}
		const bool Centre = IsArcCentre(E, Point);
		if (E.StartStation.Value >= First)
		{
			const auto R = ProjectionSample(E, Point, 0);
			const bool RightGrows = StartSnap.Found || Centre || GrowsInward(R, 1, E.K0, E.Rate);
			if (!I && RightGrows)
				Add(E.StartStation, Centre ? AtStart | Ambiguous : AtStart, StartSnap.Converged);
			else if (I)
			{
				const auto& Prev = Horizontal[I - 1];
				const auto L = ProjectionSample(Prev, Point, Prev.Length);
				const bool LeftCentre = IsArcCentre(Prev, Point);
				const bool LeftGrows = LeftSnap.Found || LeftCentre || GrowsInward(L, -1, Prev.K1, Prev.Rate);
				// Preserve the specified ambiguous curvature-jump convention.
				const bool Opposite = L.Derivative * R.Derivative < 0;
				const bool Jump = Opposite && (LeftGrows || (L.Derivative < 0 && L.Value == 0))
					&& (RightGrows || (R.Derivative < 0 && R.Value == 0));
				if ((LeftGrows && RightGrows) || Jump)
					Add(E.StartStation, Centre || LeftCentre || Opposite ? Ambiguous : None,
						LeftSnap.Converged && StartSnap.Converged);
			}
		}
		if (!Visible) continue;
		if (I + 1 == GetElementCount() && Last == HorizontalLength && !Centre)
		{
			if (PreviousSnap.Found || GrowsInward(ProjectionSample(E, Point, E.Length), -1, E.K1, E.Rate))
				Add(FStation(HorizontalLength), AtEnd, PreviousSnap.Converged);
		}
	}
	std::sort_heap(Out.begin(), Out.begin() + Count, Less);
	if (Overflow)
		for (auto& Item : Out.first(Count)) Item.Flags |= Truncated;
	if (Failed) return ETrackStatus::NotConverged;
	return Count ? ETrackStatus::Ok : ETrackStatus::NoCandidate;
}
}

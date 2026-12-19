#include "TrackCore/TrackProjection.h"
#include "TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
#include "ProjectionInterior.inl"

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
	for (auto I = StartIndex; I < GetElementCount(); ++I)
	{
		const auto& E = Horizontal[I];
		if (E.StartStation.Value > Last) break;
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

		const bool Centre = IsArcCentre(E, Point);
		if (E.StartStation.Value >= First)
		{
			const auto R = ProjectionSample(E, Point, 0);
			const double K = I ? std::max(std::abs(E.K0), std::abs(Horizontal[I - 1].K1)) : std::abs(E.K0);
			const double Tau = K_StationAbsoluteTolerance * (1 + K * std::hypot(Q.X - E.StartPos.X, Q.Y - E.StartPos.Y));
			if (!I && (Centre || R.Value >= -Tau))
				Add(E.StartStation, Centre ? AtStart | Ambiguous : AtStart);
			else if (I && R.Value >= -Tau)
			{
				const auto& Prev = Horizontal[I - 1];
				const auto L = ProjectionSample(Prev, Point, Prev.Length);
				if (L.Value <= Tau && !(L.Derivative < 0 && R.Derivative < 0))
					Add(E.StartStation, Centre || IsArcCentre(Prev, Point) || L.Derivative * R.Derivative < 0 ? Ambiguous : None);
			}
		}
		if (!Visible) continue;
		FindInterior(E, Point, First - E.StartStation.Value, Last - E.StartStation.Value, [&](double U, bool Amb, bool Ok)
		{
			Add(E.StartStation + U, Amb ? Ambiguous : None, Ok);
		});
		if (I + 1 == GetElementCount() && Last == HorizontalLength && !Centre)
		{
			const auto D = PlanPosition(E, E.Length) - Point;
			const double Tau = K_StationAbsoluteTolerance * (1 + std::abs(E.K1) * std::hypot(D.X, D.Y));
			if (ProjectionSample(E, Point, E.Length).Value <= Tau)
				Add(FStation(HorizontalLength), AtEnd);
		}
	}
	std::sort_heap(Out.begin(), Out.begin() + Count, Less);
	if (Overflow)
		for (auto& Item : Out.first(Count)) Item.Flags |= Truncated;
	if (Failed) return ETrackStatus::NotConverged;
	return Count ? ETrackStatus::Ok : ETrackStatus::NoCandidate;
}
}

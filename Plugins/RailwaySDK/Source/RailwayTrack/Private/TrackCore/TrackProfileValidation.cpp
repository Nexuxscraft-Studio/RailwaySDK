#include "TrackProfileValidation.h"
#include <algorithm>
#include <limits>

namespace Railway::Track
{
bool CheckCantSign(std::span<const FHorizontalElement> Plan, std::span<const FCantInterval> Cant,
	double Length, FTrackBuildReport* Report)
{
	// On each overlap the linear ramp takes both extrema at the ends. Report once per arc.
	bool Found = false;
	std::size_t I = 0;
	for (std::size_t J = 0; J < Plan.size(); ++J)
	{
		const auto& E = Plan[J];
		if (E.Type != EHorizontalElementType::Arc) continue;
		const double End = J + 1 < Plan.size() ? Plan[J + 1].StartStation.Value : Length;
		bool Reported = false;
		while (I < Cant.size() && Cant[I].StartStation.Value < End)
		{
			const double Next = I + 1 < Cant.size() ? Cant[I + 1].StartStation.Value : Length;
			if (Next > E.StartStation.Value)
			{
				const double Start = std::max(E.StartStation.Value, Cant[I].StartStation.Value);
				for (double S : {Start, std::min(Next, End)})
				{
					const double H = InterpolateCant(Cant[I], Next, S);
					if (E.K0 > 0 ? H < 0 : H > 0)
					{
						if (!Report) return true;
						Report->Issues.push_back({ETrackIssueSeverity::Warning, ETrackIssueCode::CantSignMismatch,
							E.Id, S, H, 0, "Cant.Cant"});
						Found = Reported = true;
						break;
					}
				}
				if (Reported) break;
			}
			if (Next > End) break;
			++I;
		}
	}
	return Found;
}

static void CheckTransitions(std::span<const FHorizontalElement> Plan, std::span<const FCantInterval> Cant,
	double Length, double Limit, FTrackBuildReport& Report)
{
	// Both ordered lists advance monotonically. Compare both ends to the same transition.
	std::size_t J = 0;
	for (std::size_t I = 0; I < Cant.size(); ++I)
	{
		const auto& Ramp = Cant[I];
		if (Ramp.StartHeight == Ramp.EndHeight) continue;
		const double Start = Ramp.StartStation.Value;
		const double End = I + 1 < Cant.size() ? Cant[I + 1].StartStation.Value : Length;
		while (J < Plan.size() && (Plan[J].Type != EHorizontalElementType::Clothoid ||
			Plan[J].StartStation.Value < Start - Limit)) ++J;
		double Offset = std::numeric_limits<double>::infinity();
		FTrackElementId Id{};
		while (J < Plan.size() && Plan[J].StartStation.Value <= Start + Limit)
		{
			if (Plan[J].Type == EHorizontalElementType::Clothoid)
			{
				Id = Plan[J].Id;
				const double Stop = J + 1 < Plan.size() ? Plan[J + 1].StartStation.Value : Length;
				Offset = std::max(std::abs(Start - Plan[J].StartStation.Value), std::abs(End - Stop));
				if (Stop >= End - Limit) break;
			}
			++J;
		}
		if (Offset > Limit)
			Report.Issues.push_back({ETrackIssueSeverity::Warning, ETrackIssueCode::CantRampTransitionMismatch,
				Id, Start, Offset, Limit, "Cant.RampToNext"});
	}
}

void ValidateProfiles(const FTrackAlignmentDesc& Desc, const FTrackValidationPolicy& Policy,
	double Length, FTrackBuildReport& Report, std::span<const FHorizontalElement> Plan,
	std::vector<FProfileElement>& Profile, std::vector<FCantInterval>& Cant)
{
	ExpandProfile(Desc.Profile, FStation(Length), Policy.MaxGradeBreak, Profile, &Report, Policy.MaxGrade);
	if (ExpandCant(Desc.Cant, FStation(Length), Desc.GaugeParams, Desc.CantPivot, Cant, &Report, Policy)
		!= ECantError::None || Plan.empty()) return;
	if (Policy.bWarnCantSignMismatch) CheckCantSign(Plan, Cant, Length, &Report);
	if (Policy.bWarnCantRampTransitionMismatch)
		CheckTransitions(Plan, Cant, Length, Policy.MaxRampTransitionOffset, Report);
}
}

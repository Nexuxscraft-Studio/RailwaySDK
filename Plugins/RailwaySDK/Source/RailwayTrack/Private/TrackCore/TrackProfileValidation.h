#pragma once

#include "TrackProfileBuilder.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include <cmath>
#include <span>

namespace Railway::Track
{
void ValidateProfiles(const FTrackAlignmentDesc&, const FTrackValidationPolicy&, double Length,
	FTrackBuildReport&, std::span<const FHorizontalElement>, std::vector<FProfileElement>&, std::vector<FCantInterval>&);
bool CheckCantSign(std::span<const FHorizontalElement>, std::span<const FCantInterval>,
	double Length, FTrackBuildReport*);
double InterpolateCant(const FCantInterval&, double End, double Station);

// Preserve the first error for partial builders while collecting independent diagnostics for Build.
template<typename E>
struct TProfileChecks
{
	FTrackBuildReport* Report;
	E First = E::None;

	void Error(E ErrorCode, ETrackIssueCode Code, double S, double Value, double Limit, const char* Field)
	{
		if (First == E::None) First = ErrorCode;
		if (Report) Report->Issues.push_back({ETrackIssueSeverity::Error, Code, {},
			std::isfinite(S) ? S : 0, Value, Limit, Field});
	}

	bool Finite(double S, double Value, const char* Field)
	{
		if (std::isfinite(Value)) return true;
		Error(E::NonFinite, ETrackIssueCode::NonFinite, S, Value, 0, Field);
		return false;
	}

	void Warning(ETrackIssueCode Code, double S, double Value, double Limit, const char* Field)
	{
		if (Report) Report->Issues.push_back({ETrackIssueSeverity::Warning, Code, {}, S, Value, Limit, Field});
	}
};

EProfileError ExpandProfile(std::span<const FProfilePointDesc>, FStation, double MaxGradeBreak,
	std::vector<FProfileElement>&, FTrackBuildReport*, double MaxGrade);
ECantError ExpandCant(std::span<const FCantPointDesc>, FStation, FTrackGaugeDesc, ECantPivot,
	std::vector<FCantInterval>&, FTrackBuildReport*, const FTrackValidationPolicy&);
}

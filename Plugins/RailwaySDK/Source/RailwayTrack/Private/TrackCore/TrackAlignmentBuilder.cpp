#include "TrackCore/TrackAlignmentBuilder.h"
#include "TrackHorizontalBuilder.h"
#include "TrackProfileValidation.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
bool FTrackBuildReport::HasErrors() const
{
	return std::any_of(Issues.begin(), Issues.end(), [](const FTrackIssue& Issue)
	{
		return Issue.Severity == ETrackIssueSeverity::Error;
	});
}

std::shared_ptr<const FTrackAlignment> FTrackAlignmentBuilder::Build(
	const FTrackAlignmentDesc& Desc, const FTrackValidationPolicy& Policy, FTrackBuildReport& Report)
{
	Report.Issues.clear();
	using Code = ETrackIssueCode;
	auto ValidateLimit = [&](double Value, const char* Field, bool Optional = false)
	{
		if (Optional && std::isnan(Value)) return;
		if (!std::isfinite(Value) || Value < 0)
			Report.Issues.push_back({ETrackIssueSeverity::Error, std::isfinite(Value) ? Code::InvalidPolicy : Code::NonFinite,
				{}, 0, Value, 0, Field});
	};
	ValidateLimit(Policy.MaxPositionGap, "MaxPositionGap");
	ValidateLimit(Policy.MaxHeadingKink, "MaxHeadingKink");
	ValidateLimit(Policy.MaxCurvatureJump, "MaxCurvatureJump");
	ValidateLimit(Policy.MaxGradeBreak, "MaxGradeBreak");
	ValidateLimit(Policy.MaxRampTransitionOffset, "MaxRampTransitionOffset");
	ValidateLimit(Policy.MinRadius, "MinRadius", true);
	ValidateLimit(Policy.MaxGrade, "MaxGrade", true);
	ValidateLimit(Policy.MaxCant, "MaxCant", true);
	ValidateLimit(Policy.ExpectedGauge, "ExpectedGauge", true);
	auto CheckStart = [&](double Value, const char* Field)
	{
		if (!std::isfinite(Value))
			Report.Issues.push_back({ETrackIssueSeverity::Error, Code::NonFinite,
				Desc.Horizontal.empty() ? FTrackElementId{} : Desc.Horizontal.front().Id, 0, Value, 0, Field});
	};
	CheckStart(Desc.StartPosition.X, "StartPosition.X");
	CheckStart(Desc.StartPosition.Y, "StartPosition.Y");
	CheckStart(Desc.StartHeading, "StartHeading");

	auto A = FTrackConstruction::BuildPlan(Desc.Horizontal, nullptr, &Desc, &Policy, &Report);
	// A missing plan must not suppress independent gauge, profile or cant errors.
	if (!A)
	{
		A = std::make_shared<FTrackAlignment>(FTrackAlignment::FPassKey{});
		A->HorizontalLength = std::numeric_limits<double>::quiet_NaN();
	}
	std::span<const FHorizontalElement> Plan;
	if (A->Horizontal.size() == Desc.Horizontal.size()) Plan = A->Horizontal;
	ValidateProfiles(Desc, Policy, A->HorizontalLength, Report, Plan, A->Profile, A->Cant);
	if (!Report.HasErrors())
	{
		A->GaugeParams = Desc.GaugeParams;
		A->CantPivot = Desc.CantPivot;
		FTrackConstruction::FillDistances(*A, nullptr, &Report);
	}
	std::stable_sort(Report.Issues.begin(), Report.Issues.end(),
		[](const FTrackIssue& L, const FTrackIssue& R) { return L.Station < R.Station; });
	return Report.HasErrors() ? nullptr : A;
}
}

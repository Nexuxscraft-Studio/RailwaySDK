#pragma once

#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include <memory>
#include <string>

namespace Railway::Track
{
struct FTrackAlignmentDesc
{
	std::string Id;
	FTrackGaugeDesc GaugeParams;
	ECantPivot CantPivot = ECantPivot::Centerline;
	bool bDeriveStartPoses = true;
	FTrackVec2 StartPosition; // m, first element in derived mode
	double StartHeading = 0; // rad
	std::vector<FHorizontalElementDesc> Horizontal;
	std::vector<FProfilePointDesc> Profile;
	std::vector<FCantPointDesc> Cant;
};

struct FTrackValidationPolicy
{
	double MaxPositionGap = K_PositionGap; // m
	double MaxHeadingKink = K_HeadingKink; // rad
	bool bRequireCurvatureContinuity = false;
	double MaxCurvatureJump = 1e-9; // 1/m
	double MaxGradeBreak = 0;
	bool bCheckCantGradientContinuity = false;
	bool bWarnCantRampTransitionMismatch = false;
	double MaxRampTransitionOffset = 0.01; // m
	bool bWarnCantSignMismatch = true;

	static constexpr double Unchecked = std::numeric_limits<double>::quiet_NaN();
	double MinRadius = Unchecked, MaxGrade = Unchecked, MaxCant = Unchecked, ExpectedGauge = Unchecked;
};

enum class ETrackIssueSeverity : std::uint8_t { Warning, Error };
enum class ETrackIssueCode : std::uint16_t
{
	NonFinite, NonPositiveLength, TypeCurvatureMismatch, CurvatureSanity, ClothoidTooLong,
	PositionGap, HeadingKink, GradeSanity, GradeBreak, VerticalCurveOverlap, ProfileCoverage,
	CantCoverage, CantExceedsWidth, GaugeParameters, NonMonotonicStations, MissingData, ElementId,
	GaugeMismatchRule, CurvatureJump, CantGradientJump, CantRampTransitionMismatch, CantSignMismatch,
	RadiusBelowRule, GradeAboveRule, CantAboveRule,
	PoseSanity, EqualCurvatureClothoid, InvalidPolicy, InvalidCurveLength, UnsupportedType
};

struct FTrackIssue
{
	ETrackIssueSeverity Severity;
	ETrackIssueCode Code;
	FTrackElementId Element;
	double Station, Value, Limit;
	std::string Field;
};

struct FTrackBuildReport
{
	std::vector<FTrackIssue> Issues;
	RAILWAYTRACK_API bool HasErrors() const;
};

struct FTrackPlanPose
{
	FTrackVec2 Position; // m
	double Heading = 0; // rad, wrapped to -pi..pi
};

// Pose at the end of one element, from its own start pose. The same evaluation as in a built alignment, for editors that
// search for the parameters of an element. Not finite if the input is not finite or the length is not positive.
RAILWAYTRACK_API FTrackPlanPose EvaluateElementEnd(const FHorizontalElementDesc& Element);

class FTrackAlignmentBuilder
{
public:
	// Replaces OutReport. Errors prevent publication, warnings do not.
	static RAILWAYTRACK_API std::shared_ptr<const FTrackAlignment> Build(
		const FTrackAlignmentDesc& Desc, const FTrackValidationPolicy& Policy, FTrackBuildReport& OutReport);
};
}

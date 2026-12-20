#pragma once
#ifndef RAILWAYRENDERING_API
#define RAILWAYRENDERING_API
#endif
#include "TrackCore/TrackAlignment.h"
#include <atomic>
#include <string>
#include <vector>

namespace Railway::Rendering
{
using Track::FStation;
using Track::FTrackBasis;
using Track::FTrackDistance;
using Track::FTrackVec3;

enum class ERenderStatus : std::uint8_t
{
	Ok,
	InvalidInput,
	TrackQueryFailed,
	ProfileInvalid,
	BudgetExceeded,
	Cancelled,
	RailMeshInvalid
};
enum class ERenderIssueSeverity : std::uint8_t
{
	Info,
	Warning,
	Error
};
enum class ERenderIssueCode : std::uint16_t
{
	TooFewVertices,
	NonFinite,
	DegenerateEdge,
	NotCounterClockwise,
	SelfIntersection,
	NoGaugeFaceAtMeasurementDepth,
	OriginNotOnOutline,
	LodDeviationExceeded,
	RailWidthMismatch,
	GaugeSourceMismatch,
	ToleranceNotMet,
	VertexBudgetExceeded,
	InstanceBudgetExceeded,
	TrackStatus,
	InvalidSettings,
	SyntheticData,
	UnsupportedFormatVersion,
	ParseError,
	RailMeshMissing,
	RailMeshNotConverted,
	CompiledDataInvalid,
	RailMeshOutOfDate,
	SourceMeshUnavailable,
	InvalidAxisMapping,
	InvalidScale,
	MaterialSlotInvalid,
	RailMeshMaterialKeyUnknown,
	LodSourceInvalid,
	SegmentLengthInvalid,
	SegmentLengthMismatch,
	VertexOutsideSegment,
	SeamPositionMismatch,
	SeamNormalOrUvMismatch,
	SeamUvSpanNotInteger,
	SeamMaterialMismatch,
	FaceInSeamPlane,
	DegenerateTriangle,
	WindingNormalMismatch,
	SourceMeshTooDense,
	ReferencePointNotOnSurface,
	RunningSurfaceMismatch,
	SegmentStretchExceeded,
	InvertedDeformation,
	DeformationNearSingular,
	ExcessiveLongitudinalStretch,
	CapUnavailable,
	PossibleDiscreteFeatures,
	TangentsComputed,
	ExtraChannelsDropped,
	HiResSourceIgnored,
	SyntheticNameMismatch,
	TrackbedClearance
};
struct FRenderIssue
{
	ERenderIssueSeverity Severity;
	ERenderIssueCode Code;
	double Station;
	double Value, Limit;
	std::string Field;
};
struct FRenderReport
{
	std::vector<FRenderIssue> Issues;
	RAILWAYRENDERING_API bool HasErrors() const;
};
} // namespace Railway::Rendering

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
	Cancelled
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
	ParseError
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

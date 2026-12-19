#pragma once

#include "TrackCore/TrackElements.h"
#include "TrackRuntimeRecords.h"
#include <span>

namespace Railway::Track
{
enum class EProfileError
{
	None, MissingData, NonFinite, NonPositiveLength, NonMonotonicStations, ProfileCoverage,
	VerticalCurveOverlap, GradeSanity, GradeBreak, InvalidCurveLength, InvalidPolicy
};

// Expand PVIs in horizontal station order. The caller fills distance prefixes after success.
EProfileError BuildProfile(std::span<const FProfilePointDesc> Points, FStation Length,
	double MaxGradeBreak, std::vector<FProfileElement>& Out);
}

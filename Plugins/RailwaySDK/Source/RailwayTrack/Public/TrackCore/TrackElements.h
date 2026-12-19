#pragma once

#include "TrackCore/TrackTypes.h"

namespace Railway::Track
{
struct FProfilePointDesc
{
	double Station = 0, Elevation = 0, VerticalCurveLength = 0; // m
};

struct FHorizontalElementDesc
{
	FTrackElementId Id;
	EHorizontalElementType Type = EHorizontalElementType::Straight;
	double Length = 0; // m
	double StartCurvature = 0, EndCurvature = 0; // 1/m
	FTrackVec2 StartPosition; // m
	double StartHeading = 0; // rad
};
}

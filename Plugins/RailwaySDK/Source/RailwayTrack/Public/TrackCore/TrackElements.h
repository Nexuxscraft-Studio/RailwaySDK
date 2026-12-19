#pragma once

#include "TrackCore/TrackTypes.h"

namespace Railway::Track
{
struct FHorizontalElementDesc
{
	FTrackElementId Id;
	EHorizontalElementType Type = EHorizontalElementType::Straight;
	double Length = 0; // m
	double StartCurvature = 0, EndCurvature = 0; // 1/m
	FTrackVec2 StartPosition; // m
	double StartHeading = 0; // rad
};

struct FHorizontalElement
{
	FTrackElementId Id;
	EHorizontalElementType Type = EHorizontalElementType::Straight;
	FStation StartStation;
	double Length = 0; // m
	FTrackVec2 StartPos; // m
	double StartHeading = 0; // rad
	double K0 = 0, K1 = 0; // 1/m
};
}

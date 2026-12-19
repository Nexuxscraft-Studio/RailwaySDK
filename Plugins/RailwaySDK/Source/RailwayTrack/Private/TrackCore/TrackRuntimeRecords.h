#pragma once

#include "TrackCore/TrackTypes.h"
#include <vector>

namespace Railway::Track
{
struct FProfileElement
{
	FStation StartStation;
	double Length = 0, StartElevation = 0; // m
	double StartGrade = 0, GradeRate = 0; // dz/ds, dg/ds (1/m). Zero rate is constant grade.
	FTrackDistance CumulativeDistance3D;
};

struct FClothoidKnot
{
	FTrackVec2 LocalPosition; // relative to the element start frame
	FTrackVec2 Direction; // absolute (cos heading, sin heading)
	double Curvature = 0;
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
	double Rate = 0; // 1/m^2
	std::vector<FClothoidKnot> Knots; // N uniform pieces, including both endpoints
	FTrackVec2 BoxMin{}, BoxMax{};
};

struct FCantInterval
{
	FStation StartStation;
	double StartHeight = 0, EndHeight = 0, Gradient = 0; // m, m, m/m
};

static_assert(sizeof(FClothoidKnot) == 5 * sizeof(double));
}

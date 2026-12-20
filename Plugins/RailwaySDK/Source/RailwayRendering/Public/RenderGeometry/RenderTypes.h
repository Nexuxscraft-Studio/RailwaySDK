#pragma once
#include "RenderGeometry/RenderStatus.h"

namespace Railway::Rendering
{
enum class EAnchor : std::uint8_t
{
	Track,
	Level
};
struct FRenderFrame
{									   // one evaluated cross-section frame
	double Param = 0, Distance = 0;	   // station (or source parameter) and 3D reference distance
	FTrackVec3 Origin, ReferencePoint; // C, P (route-local m)
	FTrackVec3 T, R, U;				   // canted basis
	double Cant = 0, Curvature = 0, VerticalCurvature = 0;
};
} // namespace Railway::Rendering

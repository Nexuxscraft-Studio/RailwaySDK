#pragma once
#include <limits>

#include "TrackCore/TrackTypes.h"

namespace Railway::Track
{
struct FTrackProjectionOptions
{
	double MaxPlanDistance = 10;
	double MaxVerticalDistance = std::numeric_limits<double>::infinity();
	std::int32_t MaxCandidates = 8;
};

namespace EProjectionFlags
{
inline constexpr std::uint8_t None = 0, AtStart = 1, AtEnd = 2, Ambiguous = 4, Truncated = 8;
}
// plain bitmask (no UE ENUM_CLASS_FLAGS in TrackCore); test with (Flags & EProjectionFlags::Ambiguous) != 0
struct FTrackProjection
{
	FStation Station;
	std::int32_t HorizontalElement = -1;
	FTrackElementId ElementId;
	FTrackVec3 FootPoint;	   // P(s) on the reference line, m
	double LateralOffset = 0;  // (Q − P)·Rh, m, + right of alignment direction
	double VerticalOffset = 0; // Q.z − z(s), m
	double Distance3D = 0;	   // |Q − P(s)|, m
	std::uint8_t Flags = EProjectionFlags::None;
};
}

#pragma once

#include "TrackCore/TrackAlignment.h"
#include <memory>
#include <span>

namespace Railway::Track
{
// Internal construction stage for explicit poses. Full description validation belongs to 003.7.
class FTrackAlignmentBuilder
{
public:
	static std::shared_ptr<const FTrackAlignment> BuildHorizontal(std::span<const FHorizontalElementDesc> Elements);
};
}

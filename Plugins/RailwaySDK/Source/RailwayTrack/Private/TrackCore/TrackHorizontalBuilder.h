#pragma once

#include "TrackCore/TrackAlignment.h"
#include <memory>
#include <span>

namespace Railway::Track
{
enum class EHorizontalError
{
	None, MissingData, ElementId, NonFinite, NonPositiveLength, TypeCurvatureMismatch,
	CurvatureSanity, ClothoidTooLong, UnsupportedType, NonMonotonicStations
};

void BuildClothoidKnots(FHorizontalElement& E);

// Local station U is horizontal arc length in metres.
FTrackVec2 PlanPosition(const FHorizontalElement& E, double U);

// Internal construction stage for explicit poses. Full description validation belongs to 003.7.
class FTrackAlignmentBuilder
{
public:
	static std::span<const FClothoidKnot> GetKnots(const FTrackAlignment& A, std::size_t Index)
	{
		return A.Horizontal.at(Index).Knots;
	}

	static std::shared_ptr<const FTrackAlignment> BuildHorizontal(std::span<const FHorizontalElementDesc> Elements,
		EHorizontalError* OutError = nullptr);
};
}

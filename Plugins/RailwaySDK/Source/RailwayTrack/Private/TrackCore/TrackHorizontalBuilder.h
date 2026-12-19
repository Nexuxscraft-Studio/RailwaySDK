#pragma once

#include "TrackCore/TrackAlignment.h"
#include "TrackProfileBuilder.h"
#include <memory>
#include <span>

namespace Railway::Track
{
enum class EHorizontalError
{
	None, MissingData, ElementId, NonFinite, NonPositiveLength, TypeCurvatureMismatch,
	CurvatureSanity, ClothoidTooLong, UnsupportedType, NonMonotonicStations
};

ECantError BuildCant(std::span<const FCantPointDesc> Points, FStation Length,
	FTrackGaugeDesc Gauge, ECantPivot Pivot, std::vector<FCantInterval>& Out);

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
	static std::shared_ptr<const FTrackAlignment> BuildWithProfile(std::span<const FHorizontalElementDesc> Elements,
		std::span<const FProfilePointDesc> Points, double MaxGradeBreak = 0, EProfileError* OutError = nullptr,
		EHorizontalError* HorizontalError = nullptr);

	static std::shared_ptr<const FTrackAlignment> BuildWithCant(std::span<const FHorizontalElementDesc> Elements,
		std::span<const FProfilePointDesc> Points, std::span<const FCantPointDesc> CantPoints,
		FTrackGaugeDesc Gauge, ECantPivot Pivot, ECantError* Error = nullptr, double MaxGradeBreak = 0,
		bool* OutCantSignMismatch = nullptr);

private:
	static std::shared_ptr<FTrackAlignment> BuildProfiledPlan(std::span<const FHorizontalElementDesc> Elements,
		std::span<const FProfilePointDesc> Points, double MaxGradeBreak, EProfileError* OutError,
		EHorizontalError* HorizontalError);
	static std::shared_ptr<FTrackAlignment> BuildPlan(std::span<const FHorizontalElementDesc> Elements,
		EHorizontalError* OutError);
};
}

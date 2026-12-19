#pragma once

#include "TrackCore/TrackAlignmentBuilder.h"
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

double PlanHeading(const FHorizontalElement& E, double U);

// Private partial stages for component tests and the public checked builder.
class FTrackConstruction
{
public:
	static std::span<const FClothoidKnot> GetKnots(const FTrackAlignment& A, std::size_t Index)
	{
		if (Index >= A.Horizontal.size()) return {};
		return A.Horizontal[Index].Knots;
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
	friend class FTrackAlignmentBuilder;
	static bool FillDistances(FTrackAlignment& A, EProfileError* OutError, FTrackBuildReport* Report = nullptr);
	static bool FillProfile(FTrackAlignment& A, std::span<const FProfilePointDesc> Points,
		double MaxGradeBreak, EProfileError* OutError);
	static std::shared_ptr<FTrackAlignment> BuildProfiledPlan(std::span<const FHorizontalElementDesc> Elements,
		std::span<const FProfilePointDesc> Points, double MaxGradeBreak, EProfileError* OutError,
		EHorizontalError* HorizontalError);
	static std::shared_ptr<FTrackAlignment> BuildPlan(std::span<const FHorizontalElementDesc> Elements,
		EHorizontalError* OutError, const FTrackAlignmentDesc* Desc = nullptr,
		const FTrackValidationPolicy* Policy = nullptr, FTrackBuildReport* Report = nullptr);
};
}

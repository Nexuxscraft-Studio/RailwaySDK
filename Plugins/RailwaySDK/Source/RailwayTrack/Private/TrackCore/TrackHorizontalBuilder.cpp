#include "TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace Railway::Track
{
static std::atomic<std::uint64_t> NextAlignmentSerial{1};

FTrackAlignment::FTrackAlignment(FPassKey)
	: Serial(NextAlignmentSerial.fetch_add(1, std::memory_order_relaxed))
{
}

std::shared_ptr<const FTrackAlignment> FTrackAlignmentBuilder::BuildHorizontal(
	std::span<const FHorizontalElementDesc> Elements, EHorizontalError* OutError)
{
	auto Fail = [OutError](EHorizontalError Error)
	{
		if (OutError) *OutError = Error;
		return nullptr;
	};
	if (OutError) *OutError = EHorizontalError::None;
	if (Elements.empty() || Elements.size() > (std::numeric_limits<std::int32_t>::max)())
	{
		return Fail(EHorizontalError::MissingData);
	}
	auto Alignment = std::make_shared<FTrackAlignment>(FTrackAlignment::FPassKey{});
	Alignment->Horizontal.reserve(Elements.size());
	double Sum = 0, Correction = 0;
	for (const auto& Desc : Elements)
	{
		if (!Desc.Id.IsValid()) return Fail(EHorizontalError::ElementId);
		if (!std::isfinite(Desc.StartCurvature) || !std::isfinite(Desc.EndCurvature)
			|| !std::isfinite(Desc.Length) || !std::isfinite(Desc.StartHeading)
			|| !std::isfinite(Desc.StartPosition.X) || !std::isfinite(Desc.StartPosition.Y))
		{
			return Fail(EHorizontalError::NonFinite);
		}
		if (Desc.Length <= 0) return Fail(EHorizontalError::NonPositiveLength);
		const bool Clothoid = Desc.Type == EHorizontalElementType::Clothoid;
		if (!Clothoid && Desc.Type != EHorizontalElementType::Straight && Desc.Type != EHorizontalElementType::Arc)
		{
			return Fail(EHorizontalError::UnsupportedType);
		}
		if (!Clothoid && (Desc.StartCurvature != Desc.EndCurvature
			|| (Desc.Type == EHorizontalElementType::Straight) != (Desc.StartCurvature == 0)))
		{
			return Fail(EHorizontalError::TypeCurvatureMismatch);
		}
		const double K = std::max(std::abs(Desc.StartCurvature), std::abs(Desc.EndCurvature));
		if (K > 1) return Fail(EHorizontalError::CurvatureSanity);

		if (Clothoid && K * Desc.Length > K_ClothoidHeadingLimit)
		{
			return Fail(EHorizontalError::ClothoidTooLong);
		}

		// Neumaier: retain the rounding residual separately for every prefix.
		const double Start = Sum + Correction;
		const double Next = Sum + Desc.Length;
		Correction += Sum >= Desc.Length ? (Sum - Next) + Desc.Length : (Desc.Length - Next) + Sum;
		Sum = Next;
		const double End = Sum + Correction;
		if (!std::isfinite(End) || End <= Start)
		{
			return Fail(EHorizontalError::NonMonotonicStations); // No representable interval for binary search.
		}
		const double Heading = WrapAngle(Desc.StartHeading);
		Alignment->Horizontal.push_back({Desc.Id, Desc.Type, FStation(Start), Desc.Length,
			Desc.StartPosition, Heading, Desc.StartCurvature, Desc.EndCurvature, 0, {}});
		if (Clothoid)
		{
			auto& E = Alignment->Horizontal.back();
			E.Rate = (E.K1 - E.K0) / E.Length;
			if (!std::isfinite(E.Rate)) return Fail(EHorizontalError::NonFinite);
			BuildClothoidKnots(E);
		}
		const auto Endpoint = PlanPosition(Alignment->Horizontal.back(), Desc.Length);
		if (!std::isfinite(Endpoint.X) || !std::isfinite(Endpoint.Y))
		{
			return Fail(EHorizontalError::NonFinite);
		}
	}
	Alignment->HorizontalLength = Sum + Correction;
	return Alignment;
}
}

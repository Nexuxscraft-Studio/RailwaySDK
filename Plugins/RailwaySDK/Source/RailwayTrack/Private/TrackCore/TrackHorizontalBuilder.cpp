#include "TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include "TrackProfileMath.h"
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
	auto Alignment = BuildPlan(Elements, OutError);
	if (Alignment)
	{
		Alignment->Profile.push_back({FStation{}, Alignment->HorizontalLength, 0, 0, 0, {}});
		Alignment->Length3D = FTrackDistance(Alignment->HorizontalLength);
	}
	return Alignment;
}

std::shared_ptr<const FTrackAlignment> FTrackAlignmentBuilder::BuildWithProfile(
	std::span<const FHorizontalElementDesc> Elements, std::span<const FProfilePointDesc> Points,
	double MaxGradeBreak, EProfileError* OutError, EHorizontalError* HorizontalError)
{
	return BuildProfiledPlan(Elements, Points, MaxGradeBreak, OutError, HorizontalError);
}

std::shared_ptr<const FTrackAlignment> FTrackAlignmentBuilder::BuildWithCant(
	std::span<const FHorizontalElementDesc> Elements, std::span<const FProfilePointDesc> Points,
	std::span<const FCantPointDesc> CantPoints, FTrackGaugeDesc Gauge, ECantPivot Pivot,
	ECantError* Error, double MaxGradeBreak, bool* OutCantSignMismatch)
{
	if (Error) *Error = ECantError::None;
	if (OutCantSignMismatch) *OutCantSignMismatch = false;
	auto A = BuildProfiledPlan(Elements, Points, MaxGradeBreak, nullptr, nullptr);
	if (!A) return nullptr;

	const auto Result = BuildCant(CantPoints, FStation(A->HorizontalLength), Gauge, Pivot, A->Cant);
	if (Error) *Error = Result;
	if (Result != ECantError::None) return nullptr;
	A->GaugeParams = Gauge;
	A->CantPivot = Pivot;

	// C4: a linear ramp reaches both extrema at the ends of each arc overlap.
	if (OutCantSignMismatch)
	{
		std::size_t I = 0;
		for (std::size_t J = 0; J < A->Horizontal.size(); ++J)
		{
			const auto& E = A->Horizontal[J];
			if (E.Type != EHorizontalElementType::Arc) continue;
			const double End = J + 1 < A->Horizontal.size() ? A->Horizontal[J + 1].StartStation.Value : A->HorizontalLength;
			const auto Opposite = [&](double H) { return E.K0 > 0 ? H < 0 : H > 0; };
			while (I < A->Cant.size() && A->Cant[I].StartStation.Value < End)
			{
				const double Next = I + 1 < A->Cant.size() ? A->Cant[I + 1].StartStation.Value : A->HorizontalLength;
				if (Next > E.StartStation.Value)
				{
					const double Start = std::max(E.StartStation.Value, A->Cant[I].StartStation.Value);
					if (Opposite(A->EvaluateCant(FStation(Start)).Value.Height)
						|| Opposite(A->EvaluateCant(FStation(std::min(Next, End))).Value.Height))
					{
						*OutCantSignMismatch = true;
						return A;
					}
				}
				if (Next > End) break;
				++I;
			}
		}
	}
	return A;
}

std::shared_ptr<FTrackAlignment> FTrackAlignmentBuilder::BuildProfiledPlan(
	std::span<const FHorizontalElementDesc> Elements, std::span<const FProfilePointDesc> Points,
	double MaxGradeBreak, EProfileError* OutError, EHorizontalError* HorizontalError)
{
	if (OutError) *OutError = EProfileError::None;
	auto Alignment = BuildPlan(Elements, HorizontalError);
	if (!Alignment) return nullptr;

	const auto Error = BuildProfile(Points, FStation(Alignment->HorizontalLength), MaxGradeBreak, Alignment->Profile);
	if (Error != EProfileError::None)
	{
		if (OutError) *OutError = Error;
		return nullptr;
	}

	// Neumaier prefixes in reference-line metres, independent of plan segmentation.
	double Sum = 0, Correction = 0;
	for (auto& E : Alignment->Profile)
	{
		E.CumulativeDistance3D = FTrackDistance(Sum + Correction);
		const double Length = ProfileMath::Distance(E, E.Length);
		const double Next = Sum + Length;
		Correction += Sum >= Length ? (Sum - Next) + Length : (Length - Next) + Sum;
		Sum = Next;
		const double End = Sum + Correction;
		if (!std::isfinite(End) || End <= E.CumulativeDistance3D.Value)
		{
			if (OutError) *OutError = std::isfinite(End) ? EProfileError::NonMonotonicStations : EProfileError::NonFinite;
			return nullptr;
		}
	}
	Alignment->Length3D = FTrackDistance(Sum + Correction);
	return Alignment;
}

std::shared_ptr<FTrackAlignment> FTrackAlignmentBuilder::BuildPlan(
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

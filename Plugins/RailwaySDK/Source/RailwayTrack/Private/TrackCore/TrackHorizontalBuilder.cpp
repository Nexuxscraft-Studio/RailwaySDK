#include "TrackHorizontalBuilder.h"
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
	std::span<const FHorizontalElementDesc> Elements)
{
	if (Elements.empty() || Elements.size() > (std::numeric_limits<std::int32_t>::max)())
	{
		return {};
	}
	auto Alignment = std::make_shared<FTrackAlignment>(FTrackAlignment::FPassKey{});
	Alignment->Horizontal.reserve(Elements.size());
	double Sum = 0, Correction = 0;
	for (const auto& Desc : Elements)
	{
		if (!Desc.Id.IsValid() || Desc.Type != EHorizontalElementType::Straight
			|| Desc.StartCurvature != 0 || Desc.EndCurvature != 0
			|| !std::isfinite(Desc.Length) || Desc.Length <= 0 || !std::isfinite(Desc.StartHeading)
			|| !std::isfinite(Desc.StartPosition.X) || !std::isfinite(Desc.StartPosition.Y))
		{
			return {};
		}

		// Neumaier: retain the rounding residual separately for every prefix.
		const double Start = Sum + Correction;
		const double Next = Sum + Desc.Length;
		Correction += Sum >= Desc.Length ? (Sum - Next) + Desc.Length : (Desc.Length - Next) + Sum;
		Sum = Next;
		const double End = Sum + Correction;
		if (!std::isfinite(End) || End <= Start)
		{
			return {}; // No representable interval for binary search.
		}
		const double Heading = WrapAngle(Desc.StartHeading);
		const auto Endpoint = Desc.StartPosition + FTrackVec2{std::cos(Heading), std::sin(Heading)} * Desc.Length;
		if (!std::isfinite(Endpoint.X) || !std::isfinite(Endpoint.Y))
		{
			return {};
		}
		Alignment->Horizontal.push_back({Desc.Id, Desc.Type, FStation(Start), Desc.Length,
			Desc.StartPosition, Heading, Desc.StartCurvature, Desc.EndCurvature});
	}
	Alignment->HorizontalLength = Sum + Correction;
	return Alignment;
}
}

#pragma once

#include "TrackArcCases.h"
#include "TrackClothoidCases.h"

namespace Railway::Track::Tests
{
template<class Report>
void BoundaryReview(Report Near)
{
	// Derive only the poses from production code. Curvatures and rates are independent SI literals.
	auto BuildChain = [&](auto Elements)
	{
		for (std::size_t I = 1; I < Elements.size(); ++I)
		{
			Elements[I].Id = {1, I + 1};
			const auto& Previous = Elements[I - 1];
			const auto Segment = FTrackAlignmentBuilder::BuildHorizontal(std::array{Previous});
			Near("Boundary pose source", bool(Segment), 1, 0);
			if (!Segment) break;
			const FStation End(Previous.Length);
			Elements[I].StartPosition = Segment->EvaluatePlanPosition(End).Value;
			Elements[I].StartHeading = Segment->EvaluateHeading(End).Value;
		}
		return FTrackAlignmentBuilder::BuildHorizontal(Elements);
	};
	auto Check = [&](const auto& Chain, const char* Label, double S, ETrackSide Side, double K, double Rate)
	{
		const auto C = Chain->EvaluateCurvature(FStation(S), Side);
		Near(Label, C.IsOk(), 1, 0);
		Near(Label, C.Value.Horizontal, K, 1e-15);
		Near(Label, C.Value.HorizontalRate, Rate, Rate == 0 ? 0 : 1e-15);
	};

	using enum ETrackSide;
	const FHorizontalElementDesc Straight{{1, 1}, EHorizontalElementType::Straight, 100, 0, 0, {}, 0};
	const auto J1 = BuildChain(std::array{Straight, Spiral(0, .005, 60), ArcInput(.005, 50),
		Spiral(.005, 0, 60), Straight});
	Near("J1 build", bool(J1), 1, 0);
	if (!J1) return;
	constexpr double Ramp = 8.333333333333333e-5; // 0.005 / 60
	Check(J1, "J1 100 before", 100, Before, 0, 0);
	Check(J1, "J1 100 after", 100, After, 0, Ramp);
	Check(J1, "J1 160 before", 160, Before, .005, Ramp);
	Check(J1, "J1 160 after", 160, After, .005, 0);
	Check(J1, "J1 210 before", 210, Before, .005, 0);
	Check(J1, "J1 210 after", 210, After, .005, -Ramp);
	Check(J1, "J1 270 before", 270, Before, 0, -Ramp);
	Check(J1, "J1 270 after", 270, After, 0, 0);

	// A deliberate curvature jump distinguishes side selection even when both rates vanish.
	const auto ReverseArcs = BuildChain(std::array{ArcInput(.005, 50), ArcInput(-.005, 50)});
	Near("Opposite arcs build", bool(ReverseArcs), 1, 0);
	if (!ReverseArcs) return;
	Check(ReverseArcs, "Opposite arcs before", 50, Before, .005, 0);
	Check(ReverseArcs, "Opposite arcs after", 50, After, -.005, 0);
}
}

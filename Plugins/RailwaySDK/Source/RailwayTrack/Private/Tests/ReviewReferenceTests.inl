#pragma once

#include "TrackClothoidCases.h"
#include <algorithm>
#include <limits>

namespace Railway::Track::Tests
{
inline double ReviewPositionTolerance(double X, double Y, double Absolute)
{
	const double Scale = std::max(std::abs(X), std::abs(Y));
	const double Ulp = std::nextafter(Scale, std::numeric_limits<double>::infinity()) - Scale;
	return std::max(Absolute, 4 * Ulp);
}

// BUILD003_04_REVIEW.md, Appendix A. Use expected coordinates to set the budget.
template<class Report>
void ReviewSample(Report Near, const char* Id, FHorizontalElementDesc D, double U,
	double X, double Y, double Heading)
{
	const auto A = FTrackAlignmentBuilder::BuildHorizontal(std::array{D});
	Near(Id, bool(A), 1, 0);
	if (!A) return;
	const auto P = A->EvaluatePlanPosition(FStation(U));
	const auto H = A->EvaluateHeading(FStation(U));
	Near(Id, P.IsOk() && H.IsOk(), 1, 0);
	if (!P.IsOk() || !H.IsOk()) return;
	Near(Id, Length(P.Value - FTrackVec2{X, Y}), 0, ReviewPositionTolerance(X, Y, D.Length > 1000 ? 1e-10 : 1e-11));
	Near(Id, H.Value, Heading, 1e-13);
}

template<class Report>
void ClothoidReviewReference(Report Near)
{
	ReviewSample(Near, "H10 13.7", Spiral(0, .05, 200), 13.7,
		13.699245929771487, 0.10713549605449143, 0.023461249999999999);
	ReviewSample(Near, "H10 47.3", Spiral(0, .05, 200), 47.3,
		46.931401804265556, 4.3847544092883620, 0.27966124999999998);
	ReviewSample(Near, "H10 101.01", Spiral(0, .05, 200), 101.01,
		85.771683500520164, 38.203768178816037, 1.2753775125000002);
	ReviewSample(Near, "H10 199.999", Spiral(0, .05, 200), 199.999,
		36.819646308794558, 52.232918865969464, -1.2832353070545864);
	ReviewSample(Near, "H10 200", Spiral(0, .05, 200), 200,
		36.819929947006837, 52.231959934603653, -1.2831853071795862);
	ReviewSample(Near, "Inflection 37.31", Spiral(-.2, .2, 150), 37.31,
		-4.5778903454637444, 3.1594947603665695, 0.67723344051291927);
	ReviewSample(Near, "Inflection 75.000001", Spiral(-.2, .2, 150), 75.000001,
		21.731294728665166, -15.089825619801269, -1.2168146928204126);
	ReviewSample(Near, "Inflection 112.4", Spiral(-.2, .2, 150), 112.4,
		47.811869825081093, -33.517559053457859, 0.64819864051292006);
	ReviewSample(Near, "Limit 17.77", Spiral(-1, 1, 64), 17.77,
		0.81587134054170494, 0.98795679397120274, -0.26967782314082686);
	ReviewSample(Near, "Limit 63.5", Spiral(-1, 1, 64), 63.5,
		-13.029948347347286, -8.5878291565277160, -0.49609375000000000);
	ReviewSample(Near, "5 km 1234.567", Spiral(0, .0128, 5000), 1234.567,
		840.57084488816711, 609.32938088218859, 1.9509192671859201);
	ReviewSample(Near, "5 km 5000", Spiral(0, .0128, 5000), 5000,
		595.92608311590955, 488.09476467555357, 0.58407346410206915);

	// Reflection of H10, H9 from VALIDATION_AND_TESTS, and the analytic constant arc.
	ReviewSample(Near, "Left", Spiral(0, -.05, 200), 47.3,
		46.931401804265556, -4.3847544092883620, -0.27966124999999998);
	ReviewSample(Near, "H9", Spiral(.002, .002 + 1e-12, 100), 100,
		99.334665397281717, 9.966711081025899, .20000000005);
	ReviewSample(Near, "Constant", Spiral(.002, .002, 100), 100,
		99.3346653975306, 9.966711079379184, .2);
}

template<class Report>
void ClothoidReviewCoordinates(Report Near)
{
	Near("Local floor", ReviewPositionTolerance(10, -20, 1e-11), 1e-11, 0);
	Near("90 km budget", ReviewPositionTolerance(0, -90000, 1e-11), 0x1p-34, 0);
	auto Pose = Spiral(-.03, .05, 200);
	Pose.StartPosition = {90000, -90000};
	Pose.StartHeading = 2.9;
	ReviewSample(Near, "Pose 73.125", Pose, 73.125,
		89961.837952589324, -89942.368329370159, 1.7757031250000000);
	ReviewSample(Near, "Pose 131.7", Pose, 131.7,
		89938.872607820680, -89889.654828421778, 2.4179779999999999);
	ReviewSample(Near, "Pose 200", Pose, 200,
		89889.928294697689, -89907.140574562388, -1.3831853071795862);

	// Translate Appendix A's H10 by 200 km and rotate by a quarter turn.
	auto Far = Spiral(0, .05, 200);
	Far.StartPosition = {-200000, 200000};
	Far.StartHeading = K_Pi / 2;
	ReviewSample(Near, "Far H10", Far, 47.3,
		-200000 - 4.3847544092883620, 200000 + 46.931401804265556, K_Pi / 2 + .27966124999999998);
}
}

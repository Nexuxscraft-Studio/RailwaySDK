#pragma once

#include "TurnoutTestSupport.h"
#include "TurnoutCore/RailSection.h"

namespace Railway::Turnouts::Tests
{
// Head 60 mm with vertical sides, web 14 mm, foot 110 mm. X outwards from the gauge face, Y up. Synthetic.
inline std::vector<Track::FTrackVec2> SyntheticRail()
{
	return {{0, 0}, {0, -0.04}, {0.023, -0.05}, {0.023, -0.11}, {-0.025, -0.13}, {0.085, -0.13}, {0.037, -0.11}, {0.037, -0.05}, {0.06, -0.04}, {0.06, 0}};
}

inline void RailSection(FReporter& Out)
{
	const auto Rail = SyntheticRail();
	const auto Upright = MeasureRail(Rail, 0, 0.014);
	Out.True("upright rail is measured", Upright.has_value());
	if (!Upright) return;
	Out.Near("head", Upright->HeadWidth, 0.06, 1e-15);
	Out.Near("foot", Upright->FootReach, 0.085, 1e-15);

	// Inclined: closed formula for both vertical sides of the head and the outer corner of the foot.
	const double A = 0.05, C = std::cos(A), S = std::sin(A);
	const auto Inclined = MeasureRail(Rail, A, 0.014);
	Out.True("inclined rail is measured", Inclined.has_value());
	if (!Inclined) return;
	const auto Side = [&](double X) { const double Y = (-0.014 - X * S) / C; return X * C - Y * S; };
	Out.Near("inclined head", Inclined->HeadWidth, Side(0.06) - Side(0), 1e-15);
	Out.Near("inclined foot", Inclined->FootReach, 0.085 * C + 0.13 * S - Side(0), 1e-15);

	auto Reversed = Rail;
	std::reverse(Reversed.begin(), Reversed.end());
	const auto Again = MeasureRail(Reversed, A, 0.014);
	Out.True("order of the points does not matter", Again && std::abs(Again->HeadWidth - Inclined->HeadWidth) < 1e-15);

	const double NaN = std::numeric_limits<double>::quiet_NaN();
	Out.True("above the rail", !MeasureRail(Rail, 0, -0.01));
	Out.True("below the rail", !MeasureRail(Rail, 0, 0.5));
	Out.True("not finite", !MeasureRail(Rail, NaN, 0.014) && !MeasureRail(Rail, 0, NaN) && !MeasureRail({}, 0, 0.014));
	const std::vector<Track::FTrackVec2> Grooved = {{0, 0}, {0, -0.1}, {0.12, -0.1}, {0.12, 0}, {0.1, 0}, {0.1, -0.04}, {0.06, -0.04}, {0.06, 0}};
	Out.True("a grooved rail has no single width", !MeasureRail(Grooved, 0, 0.014));
}
}

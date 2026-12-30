#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Turnouts
{
// Halves a bracket of a sign change until it cannot become smaller at the magnitude of Scale. Zero counts as positive, so a
// root on a shared border belongs to exactly one of two cells. False if MaxSteps was not enough or F is not finite.
template <typename FunctionType>
bool Bisect(FunctionType F, double Low, double High, double Scale, int MaxSteps, double& Root)
{
	const bool bLowNegative = F(Low) < 0;
	const double Resolution = std::numeric_limits<double>::epsilon() * (std::max)(1.0, std::abs(Scale));
	for (int Step = 0; Step < MaxSteps; ++Step)
	{
		const double Middle = Low + 0.5 * (High - Low);
		Root = Middle;
		if (High - Low <= Resolution || Middle == Low || Middle == High) return true;
		const double Value = F(Middle);
		if (!std::isfinite(Value)) return false;
		((Value < 0) == bLowNegative ? Low : High) = Middle;
	}
	return false;
}
}

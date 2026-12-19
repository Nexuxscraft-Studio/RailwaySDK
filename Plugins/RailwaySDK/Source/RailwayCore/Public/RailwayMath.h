#pragma once

#include "RailwayUnits.h"
#include <cmath>

namespace Railway::Math
{
// sin(x)/x with the removable singularity filled and a small-angle expansion.
inline double Sinc(Units::FRadians Angle)
{
	const double X = Angle.Value;
	if (std::abs(X) < 1e-3)
	{
		const double X2 = X * X;
		return 1.0 + X2 * (X2 / 120.0 - 1.0 / 6.0);
	}
	return std::sin(X) / X;
}

// (1 - cos(x))/x without subtracting nearly equal numbers near zero.
inline double Cosc(Units::FRadians Angle)
{
	const Units::FRadians Half(Angle.Value * 0.5);
	return std::sin(Half.Value) * Sinc(Half);
}
}

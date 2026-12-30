#include "TurnoutCore/BladeMotion.h"
#include "TurnoutCore/TurnoutConstants.h"
#include <cmath>

namespace Railway::Turnouts
{
namespace
{
bool IsShapeInput(double Q, double Zone)
{
	return Q >= 0 && Q <= 1 && Zone >= 0 && Zone <= 1;
}
}

double BladeShape(double Q, double ZoneRatio)
{
	if (!IsShapeInput(Q, ZoneRatio)) return K_NaN;
	const double Lever = 1 - ZoneRatio / 2;
	return Q < ZoneRatio ? Q * (Q / ZoneRatio) / (2 * Lever) : (Q - ZoneRatio / 2) / Lever;
}

double BladeShapeSlope(double Q, double ZoneRatio)
{
	if (!IsShapeInput(Q, ZoneRatio)) return K_NaN;
	return (Q < ZoneRatio ? Q / ZoneRatio : 1) / (1 - ZoneRatio / 2);
}

double BladeRotationAngle(double Opening, double Arm)
{
	return Arm > 0 ? 2 * std::asin(Opening / (2 * Arm)) : K_NaN;
}

double LoweredTop(double Depth, double Length, double Distance)
{
	if (std::isnan(Distance)) return K_NaN;
	return Distance >= 0 && Distance < Length ? -Depth * (1 - Distance / Length) : 0;
}
}

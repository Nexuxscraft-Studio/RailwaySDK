#include "TurnoutCore/InclinedPlane.h"
#include <cmath>

namespace Railway::Turnouts
{
double FInclinedPlane::HeightAt(double X) const { return Elevation + Grade * X; }
double FInclinedPlane::GradeAt(double Heading) const { return Grade * std::cos(Heading); }

double FInclinedPlane::CantAngleAt(double Heading) const
{
	return std::asin(Grade * std::sin(Heading) / std::hypot(1.0, Grade));
}

double FInclinedPlane::CantHeightAt(double Heading) const
{
	return CantReferenceWidth * (Grade * std::sin(Heading) / std::hypot(1.0, Grade));
}
}

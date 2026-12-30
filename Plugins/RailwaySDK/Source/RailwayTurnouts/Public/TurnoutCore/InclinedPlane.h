#pragma once

#include "TurnoutCore/TurnoutCoreApi.h"

namespace Railway::Turnouts
{
// Common running plane z = z0 + g x of both paths, x along Through in the turnout frame (MATHEMATICS section 8).
// Heading is that of a path in the turnout frame, so a left turnout gets its signs from its negative heading.
struct FInclinedPlane
{
	double Elevation = 0;          // m at Toe
	double Grade = 0;              // g, rise per horizontal metre along Through
	double CantReferenceWidth = 0; // e, m; needed only if the grade is not 0

	RAILWAYTURNOUTS_API double HeightAt(double X) const;
	RAILWAYTURNOUTS_API double GradeAt(double Heading) const;
	RAILWAYTURNOUTS_API double CantAngleAt(double Heading) const;  // rad, + left rail up
	RAILWAYTURNOUTS_API double CantHeightAt(double Heading) const; // m, + left rail up
};
}

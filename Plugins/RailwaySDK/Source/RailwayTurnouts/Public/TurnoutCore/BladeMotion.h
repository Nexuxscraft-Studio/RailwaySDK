#pragma once

#include "TurnoutCore/TurnoutCoreApi.h"

// One movement function for checks, rendering and physics (MATHEMATICS sections 5.3 and 5.5).
namespace Railway::Turnouts
{
// S(q) for q = (heel - s) / blade length in [0, 1]. ZoneRatio = bending zone / blade length: 0 is the rotation of a hinged
// blade, 0 < ratio <= 1 a zone of constant curvature at the heel with a straight-moving rest. S(0) = 0, S(1) = 1;
// S and its slope are continuous at q = ratio. Kinematic form, not a stress calculation. NaN outside the ranges.
RAILWAYTURNOUTS_API double BladeShape(double Q, double ZoneRatio);
RAILWAYTURNOUTS_API double BladeShapeSlope(double Q, double ZoneRatio); // dS/dq

// Exact angle by which the rigid part turns so that its tip moves by Opening along a chord. The pivot lies in the middle of
// the bending zone, for a hinged blade at the heel. NaN if the blade cannot reach this opening.
RAILWAYTURNOUTS_API double BladeRotationAngle(double Opening, double Arm);

// Height of a lowered top against the running plane: -Depth at Distance 0, straight up to 0 at Length.
RAILWAYTURNOUTS_API double LoweredTop(double Depth, double Length, double Distance);
}

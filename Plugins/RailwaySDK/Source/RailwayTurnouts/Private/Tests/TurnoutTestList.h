#pragma once

#include "TurnoutBladeTests.inl"
#include "TurnoutFrogTests.inl"
#include "TurnoutRailTests.inl"
#include "TurnoutSlopeTests.inl"
#include "TurnoutValidationTests.inl"

namespace Railway::Turnouts::Tests
{
// Names of the automation tests are Railway.Turnouts.<Name>.
inline constexpr FTurnoutTest K_Tests[] = {
	{"Geometry.Ports", PortsReference},
	{"Geometry.Ratio", RatioTangent},
	{"Geometry.Continuity", ContinuityG1},
	{"Geometry.Gauges", GaugesFree},
	{"Geometry.Mirror", MirrorImage},
	{"Frog.Reference", FrogReference},
	{"Frog.LimitAngle", FrogAtLimitAngle},
	{"Frog.ClosedAgainstSearch", ClosedAgainstSearch},
	{"Frog.GuardRails", GuardRails},
	{"Crossing.OtherTypes", CrossingsOtherTypes},
	{"Crossing.Special", CrossingsSpecial},
	{"Crossing.Conditioning", Conditioning},
	{"Blade.Reference", BladeReference},
	{"Blade.Movement", MovementShape},
	{"Blade.DenseFlangeway", DenseFlangeway},
	{"Blade.Positions", BladePositions},
	{"Blade.LoweredTops", LoweredTops},
	{"Slope.Ports", SlopePorts},
	{"Slope.CommonPlane", CommonPlane},
	{"Slope.StoredTable", StoredTable},
	{"Slope.StoredInRoute", StoredInRoute},
	{"Slope.RigidMotion", RigidMotion},
	{"Slope.ReadStoredPaths", ReadStoredPaths},
	{"Rail.Section", RailSection},
	{"Validation.SyntheticErrors", SyntheticErrors},
	{"Validation.FurtherCodes", FurtherCodes},
	{"Validation.NonFinite", NonFiniteFields},
	{"Validation.FreePaths", FreePaths},
	{"Validation.Wheelset", WheelsetChecks},
};
}

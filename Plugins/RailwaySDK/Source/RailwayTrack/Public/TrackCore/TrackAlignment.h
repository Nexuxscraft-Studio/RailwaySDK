#pragma once

#include "TrackCore/TrackTypes.h"

namespace Railway::Track
{
struct FTrackBasis
{
	FTrackVec3 T, R, U;
}; // orthonormal, Cross(T,R)=U

struct FTrackCurvature
{
	double Horizontal = 0;	   // κ, 1/m per station metre, + right
	double HorizontalRate = 0; // dκ/ds, 1/m²
	double Vertical = 0;
}; // κ_v, 1/m, + sag

struct FTrackCant
{
	double Height = 0; // h, m, + left rail up
	double Angle = 0;  // φ, rad
	double Gradient = 0;
}; // dh/ds, m/m

struct FTrackFrame
{
	FStation Station;			   // evaluated (possibly clamped) station
	FTrackVec3 Origin;			   // track centre point C(s) incl. pivot offset, m
	FTrackVec3 ReferencePoint;	   // P(s) on alignment + profile (before pivot offset), m
	FTrackBasis Basis;			   // T, R, U (canted)
	double Heading = 0, Pitch = 0; // ψ, θ rad
	double Grade = 0;			   // g
	FTrackCurvature Curvature;
	FTrackCant Cant;
	FTrackDistance Distance; // d(s) of the reference line P, m
	std::int32_t HorizontalElement = -1, ProfileElement = -1, CantInterval = -1;
	bool bAtStart = false, bAtEnd = false; // station within ε_s of 0 / L (informational)
};
static_assert(std::is_default_constructible_v<FTrackFrame>);

// Route-local X forward, Y right, Z up. Angles in radians, heights and widths in metres.
// Invalid input returns a zero basis/default frame, NaN for WrapAngle or InvalidInput with zero output.
RAILWAYTRACK_API FTrackBasis MakeTrackBasis(double Heading, double Pitch, double CantAngle);
RAILWAYTRACK_API ETrackStatus CantHeightToAngle(double Height, double Width, double &OutAngle);
RAILWAYTRACK_API ETrackStatus CantAngleToHeight(double Angle, double Width, double &OutHeight);
RAILWAYTRACK_API double WrapAngle(double Angle);
RAILWAYTRACK_API FTrackFrame OrientFrame(const FTrackFrame &Frame, ETrackDirection Direction);
}

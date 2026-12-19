#include "TrackCore/TrackTypes.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
FTrackVec2 operator+(FTrackVec2 A, FTrackVec2 B) { return {A.X + B.X, A.Y + B.Y}; }
FTrackVec2 operator-(FTrackVec2 A, FTrackVec2 B) { return {A.X - B.X, A.Y - B.Y}; }
FTrackVec2 operator*(FTrackVec2 A, double Scale) { return {A.X * Scale, A.Y * Scale}; }
double Dot(FTrackVec2 A, FTrackVec2 B) { return A.X * B.X + A.Y * B.Y; }
double Cross(FTrackVec2 A, FTrackVec2 B) { return A.X * B.Y - A.Y * B.X; }
double Length(FTrackVec2 A) { return std::hypot(A.X, A.Y); }

FTrackVec2 Normalize(FTrackVec2 A)
{
	const double Scale = (std::max)({std::abs(A.X), std::abs(A.Y)});
	if (Scale == 0 || !std::isfinite(A.X) || !std::isfinite(A.Y))
	{
		return {};
	}
	const FTrackVec2 Scaled{A.X / Scale, A.Y / Scale};
	return Scaled * (1.0 / Length(Scaled));
}

FTrackVec3 operator+(FTrackVec3 A, FTrackVec3 B) { return {A.X + B.X, A.Y + B.Y, A.Z + B.Z}; }
FTrackVec3 operator-(FTrackVec3 A, FTrackVec3 B) { return {A.X - B.X, A.Y - B.Y, A.Z - B.Z}; }
FTrackVec3 operator*(FTrackVec3 A, double Scale) { return {A.X * Scale, A.Y * Scale, A.Z * Scale}; }
double Dot(FTrackVec3 A, FTrackVec3 B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
FTrackVec3 Cross(FTrackVec3 A, FTrackVec3 B)
{
	return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
}
double Length(FTrackVec3 A) { return std::hypot(A.X, A.Y, A.Z); }

FTrackVec3 Normalize(FTrackVec3 A)
{
	const double Scale = (std::max)({std::abs(A.X), std::abs(A.Y), std::abs(A.Z)});
	if (Scale == 0 || !std::isfinite(A.X) || !std::isfinite(A.Y) || !std::isfinite(A.Z))
	{
		return {};
	}
	const FTrackVec3 Scaled{A.X / Scale, A.Y / Scale, A.Z / Scale};
	return Scaled * (1.0 / Length(Scaled));
}
}

#pragma once

#include "TrackCore/TrackCoreApi.h"
#include <compare>
#include <cstdint>
#include <type_traits>

namespace Railway::Track
{
// Track-local strong scalar. RailwayCore's Units::TQuantity has no default constructor or
// comparisons, so it cannot be a member of default-initialized result structs.
template <typename Tag> struct TTrackScalar
{
	double Value = 0.0;
	constexpr TTrackScalar() = default;
	explicit constexpr TTrackScalar(double V) : Value(V) {}
	friend constexpr auto operator<=>(TTrackScalar, TTrackScalar) = default;
	friend constexpr TTrackScalar operator+(TTrackScalar A, double D) { return TTrackScalar(A.Value + D); }
	friend constexpr TTrackScalar operator-(TTrackScalar A, double D) { return TTrackScalar(A.Value - D); }
	friend constexpr double operator-(TTrackScalar A, TTrackScalar B) { return A.Value - B.Value; }
}; // no Station+Station, no implicit conversion, no mixing of tags
using FStation = TTrackScalar<struct FStationTag>;			   // horizontal station, m
using FTrackDistance = TTrackScalar<struct FTrackDistanceTag>; // 3D length along reference line, m
static_assert(std::is_trivially_copyable_v<FStation>);

struct FTrackVec2
{
	double X = 0, Y = 0;
}; // route-local plan, m
struct FTrackVec3
{
	double X = 0, Y = 0, Z = 0;
}; // route-local, m (or unitless for directions)
// Arithmetic follows IEEE floating point. Normalize returns zero for zero or non-finite vectors.

enum class ETrackStatus : std::uint8_t
{
	Ok,			  // value valid
	Clamped,	  // station outside [0, L] beyond tolerance, policy Clamp: value at nearest end
	OutOfRange,	  // station outside [0, L] beyond tolerance, policy Reject: value is default-initialized
	InvalidInput, // NaN/Inf or otherwise invalid argument: value is default-initialized
	NotConverged, // iterative solve hit its cap: value is best estimate, flagged
	NoCandidate,  // projection found nothing within limits
};

template <typename T> struct TTrackResult
{
	T Value{};
	ETrackStatus Status = ETrackStatus::InvalidInput;
	bool IsOk() const { return Status == ETrackStatus::Ok; }
};

enum class EOutOfRangePolicy : std::uint8_t
{
	Reject,
	Clamp
}; // default Reject
enum class ETrackSide : std::uint8_t
{
	After,
	Before
}; // boundary ownership, default After
enum class ETrackDirection : std::uint8_t
{
	Forward,
	Reverse
};
enum class ERailSide : std::uint8_t
{
	Left,
	Right
}; // relative to alignment direction
enum class ERailReference : std::uint8_t
{
	RunningSurface,
	GaugePoint
};
enum class ECantPivot : std::uint8_t
{
	Centerline,
	LowRail
};
enum class EHorizontalElementType : std::uint8_t
{
	Straight,
	Arc,
	Clothoid
}; // extensible (MATHEMATICS §4.7)
enum class ECantRampShape : std::uint8_t
{
	Linear
}; // Bloss etc. later

struct FTrackElementId
{
	std::uint64_t Hi = 0, Lo = 0; // 0/0 = invalid
	friend constexpr auto operator<=>(const FTrackElementId &, const FTrackElementId &) = default;
	constexpr bool IsValid() const { return Hi != 0 || Lo != 0; }
};

RAILWAYTRACK_API FTrackVec2 operator+(FTrackVec2 A, FTrackVec2 B);
RAILWAYTRACK_API FTrackVec2 operator-(FTrackVec2 A, FTrackVec2 B);
RAILWAYTRACK_API FTrackVec2 operator*(FTrackVec2 A, double Scale);
RAILWAYTRACK_API double Dot(FTrackVec2 A, FTrackVec2 B);
RAILWAYTRACK_API double Cross(FTrackVec2 A, FTrackVec2 B);
RAILWAYTRACK_API double Length(FTrackVec2 A);
RAILWAYTRACK_API FTrackVec2 Normalize(FTrackVec2 A);

RAILWAYTRACK_API FTrackVec3 operator+(FTrackVec3 A, FTrackVec3 B);
RAILWAYTRACK_API FTrackVec3 operator-(FTrackVec3 A, FTrackVec3 B);
RAILWAYTRACK_API FTrackVec3 operator*(FTrackVec3 A, double Scale);
RAILWAYTRACK_API double Dot(FTrackVec3 A, FTrackVec3 B);
RAILWAYTRACK_API FTrackVec3 Cross(FTrackVec3 A, FTrackVec3 B);
RAILWAYTRACK_API double Length(FTrackVec3 A);
RAILWAYTRACK_API FTrackVec3 Normalize(FTrackVec3 A);
}

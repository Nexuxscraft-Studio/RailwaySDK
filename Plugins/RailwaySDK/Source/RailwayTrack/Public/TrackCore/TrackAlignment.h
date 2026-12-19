#pragma once

#include "TrackCore/TrackElements.h"
#include "TrackCore/CantProfile.h"
#include "TrackCore/TrackProjection.h"
#include <vector>
#include <span>

namespace Railway::Track
{
struct FProfileElement;
struct FCantInterval;
struct FHorizontalElement;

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

// Derivatives per metre of horizontal station (rad/m), in route-local axes.
struct FTrackFrameRates
{
	double HeadingRate = 0, PitchRate = 0, CantRate = 0;
	FTrackVec3 AngularVelocity;
};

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

struct FTrackCursor
{
	std::uint64_t AlignmentSerial = 0;
	std::int32_t Horizontal = -1, Profile = -1, Cant = -1;
};

struct FTrackElementLocation
{
	std::int32_t Index = -1;
	FTrackElementId Id;
	EHorizontalElementType Type = EHorizontalElementType::Straight;
	FStation StartStation;
	double Length = 0, LocalStation = 0; // m
};

struct FTrackCurvatureJump
{
	FStation Station;
	double Delta = 0; // after minus before, 1/m
};

class FTrackAlignment
{
	struct FPassKey { explicit FPassKey() = default; };
	friend class FTrackAlignmentBuilder;
	friend class FTrackConstruction;

public:
	explicit FTrackAlignment(FPassKey);
	RAILWAYTRACK_API ~FTrackAlignment();
	FTrackAlignment(const FTrackAlignment&) = delete;
	FTrackAlignment& operator=(const FTrackAlignment&) = delete;

	RAILWAYTRACK_API TTrackResult<FTrackElementLocation> FindElementById(const FTrackElementId& Id) const;
	std::span<const FTrackCurvatureJump> GetCurvatureJumps() const { return CurvatureJumps; }

	RAILWAYTRACK_API double GetHorizontalLength() const;
	RAILWAYTRACK_API std::int32_t GetElementCount() const;
	RAILWAYTRACK_API TTrackResult<FTrackElementLocation> GetElement(std::int32_t Index) const;
	RAILWAYTRACK_API TTrackResult<FTrackElementLocation> FindElementAtStation(FStation S,
		ETrackSide Side = ETrackSide::After, EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject,
		FTrackCursor* Cursor = nullptr) const;

	// Route-local plan coordinates in metres, independent of elevation and cant.
	RAILWAYTRACK_API TTrackResult<FTrackVec2> EvaluatePlanPosition(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<double> EvaluateHeading(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

	// Station follows the plan. Distance follows the uncanted reference line in 3D.
	RAILWAYTRACK_API FTrackDistance GetLength3D() const;
	RAILWAYTRACK_API TTrackResult<double> EvaluateElevation(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<double> EvaluateGradient(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<double> EvaluatePitch(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const; // rad
	RAILWAYTRACK_API TTrackResult<FTrackDistance> StationToDistance(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FStation> DistanceToStation(FTrackDistance D,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

	RAILWAYTRACK_API TTrackResult<FTrackVec3> EvaluateTangent(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackCurvature> EvaluateCurvature(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

	RAILWAYTRACK_API TTrackResult<FTrackVec3> EvaluatePosition(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackVec3> EvaluateReferencePosition(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackBasis> EvaluateOrientation(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackCant> EvaluateCant(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackFrame> EvaluateTrackFrame(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackVec3> EvaluateRail(FStation S, ERailSide Rail, ERailReference Ref = ERailReference::RunningSurface,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackVec3> EvaluateLeftRail(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackVec3> EvaluateRightRail(FStation S,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;
	RAILWAYTRACK_API TTrackResult<FTrackFrameRates> EvaluateFrameRates(FStation S, ETrackSide Side = ETrackSide::After,
		EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject, FTrackCursor* Cursor = nullptr) const;

	RAILWAYTRACK_API ETrackStatus EvaluateTrackFrames(std::span<const FStation> Stations, std::span<const ETrackSide> Sides,  // Sides empty = all After
                                     std::span<FTrackFrame> OutFrames, std::span<ETrackStatus> OutStatus,
                                     EOutOfRangePolicy Policy = EOutOfRangePolicy::Reject) const;
	RAILWAYTRACK_API ETrackStatus SampleStations(FStation S0, FStation S1, double MaxChordError, double MaxSpacing,
                                std::vector<FStation>& OutStations) const;   // clears and fills OutStations

	RAILWAYTRACK_API ETrackStatus ProjectPoint(const FTrackVec3& Q, const FTrackProjectionOptions& Options,
                              std::span<FTrackProjection> Out, std::int32_t& OutCount) const;
	RAILWAYTRACK_API ETrackStatus ProjectPointNear(const FTrackVec3& Q, FStation Hint, double Window, const FTrackProjectionOptions& Options,
                                  std::span<FTrackProjection> Out, std::int32_t& OutCount, FTrackCursor* Cursor = nullptr) const;

	// Metres. InvalidInput for non-arcs, invalid indices or unrepresentable results.
	RAILWAYTRACK_API TTrackResult<double> GetArcRadius(std::int32_t Index) const;
	RAILWAYTRACK_API TTrackResult<FTrackVec2> GetArcCentre(std::int32_t Index) const;

private:
	struct FProfileLocation
	{
		std::int32_t Index = 0;
		double LocalStation = 0;
	};
	TTrackResult<FProfileLocation> LocateProfile(FStation S, ETrackSide Side,
		EOutOfRangePolicy Policy, FTrackCursor* Cursor) const;

	TTrackResult<std::int32_t> LocateCant(FStation& S, ETrackSide Side,
		EOutOfRangePolicy Policy, FTrackCursor* Cursor) const;

	std::vector<FCantInterval> Cant;
	FTrackGaugeDesc GaugeParams;
	ECantPivot CantPivot = ECantPivot::Centerline;
	std::vector<FProfileElement> Profile;
	FTrackDistance Length3D;
	std::vector<std::int32_t> IdIndex;
	std::vector<FTrackCurvatureJump> CurvatureJumps;
	std::vector<FHorizontalElement> Horizontal;
	double HorizontalLength = 0;
	const std::uint64_t Serial;
};
}

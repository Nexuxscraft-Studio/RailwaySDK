#pragma once
#include "GeoCore/Ellipsoid.h"

namespace Railway::Geo
{
enum class ERouteProjectionScaleMode : std::uint8_t { Ellipsoid, GroundAtOrigin };
struct FRouteFrameSpec
{
    bool bHasGeographicReference;
    FEllipsoid Ellipsoid;
    double OriginLatRad, OriginLonRad, OriginHeightM;
    double HeadingRad; // clockwise from true north to route +X
    double ProjectionScaleFactor;
};

struct FGridFactors { double ConvergenceRad, PointScale; };

class RAILWAYGEO_API FTransverseMercator
{
public:
    static TGeoResult<FTransverseMercator> Create(const FEllipsoid&, double Lat0Rad, double Lon0Rad,
                                                 double K0, double FalseEastingM, double FalseNorthingM);
    TGeoResult<FGeoVec2> Forward(double LatRad, double LonRad) const;
    // X = latitude, Y = longitude, both in radians.
    TGeoResult<FGeoVec2> Inverse(double EastingM, double NorthingM) const;
    TGeoResult<FGridFactors> Factors(double LatRad, double LonRad) const;
private:
    FTransverseMercator(const FEllipsoid&, double Lon, double K, double East, double North);
    TGeoResult<FGeoVec2> Project(double Lat, double Lon, FGridFactors*) const;
    FEllipsoid Shape;
    double Central, Scale, East0, North0, Radius, Meridian0 = 0;
    double Alpha[6], Beta[6];
};

// Authoring only. The caller must supply ellipsoidal height, never an unconverted physical height.
RAILWAYGEO_API TGeoResult<double> ComputeGroundScaleFactor(const FEllipsoid&, double OriginLatRad,
                                                           double EllipsoidalHeightM);

class RAILWAYGEO_API FRouteFrame
{
public:
    static TGeoResult<FRouteFrame> Create(const FRouteFrameSpec&);
    TGeoResult<FGeoVec3> FromGeographic(const FGeoPoint&) const;
    TGeoResult<FGeoPoint> ToGeographic(const FGeoVec3& RouteM) const;
    TGeoResult<double> TrueAzimuth(const FGeoVec3& RouteM, double DirectionInRouteFrameRad) const;
    TGeoResult<FGridFactors> Distortion(const FGeoVec3& RouteM) const;
private:
    explicit FRouteFrame(const FRouteFrameSpec& In) : Spec(In) {}
    FRouteFrameSpec Spec;
    std::optional<FTransverseMercator> Projection;
};
}

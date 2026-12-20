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
}

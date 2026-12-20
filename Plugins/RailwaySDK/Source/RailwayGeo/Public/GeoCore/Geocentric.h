#pragma once
#include "GeoCore/Ellipsoid.h"

namespace Railway::Geo
{
// Heights here must be ellipsoidal. All Cartesian positions are in metres.
RAILWAYGEO_API TGeoResult<FGeoVec3> GeodeticToEcef(const FEllipsoid&, const FGeoPoint&);
RAILWAYGEO_API TGeoResult<FGeoPoint> EcefToGeodetic(const FEllipsoid&, const FGeoVec3&);
RAILWAYGEO_API TGeoResult<FGeoVec3> EcefToEnu(const FEllipsoid&, const FGeoPoint&, const FGeoVec3&);
RAILWAYGEO_API TGeoResult<FGeoVec3> EnuToEcef(const FEllipsoid&, const FGeoPoint&, const FGeoVec3&);
}

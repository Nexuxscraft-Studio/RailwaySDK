#pragma once
#include "GeoCore/Ellipsoid.h"
#include <string>

namespace Railway::Geo
{
enum class EHeightKind : std::uint8_t { None, Ellipsoidal, Orthometric, Normal, NormalOrthometric, LocalUnspecified };
enum class ECrsResolution : std::uint8_t { Unresolved, MigratedFromToken, AssignedByUser, Resolved };
struct FCrsDescriptor
{
    std::string Authority, Code, Kind;
    std::optional<FEllipsoid> Ellipsoid;
    std::string Unit, AxisOrder, Wkt2;
    EHeightKind HeightKind = EHeightKind::None;
    ECrsResolution Resolution = ECrsResolution::Unresolved;
    std::optional<double> CoordinateEpochYear;
};
}

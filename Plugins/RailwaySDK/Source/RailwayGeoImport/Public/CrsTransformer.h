#pragma once
#include "CoreMinimal.h"
#include "RailwayGeoDefinitionTypes.h"
#include "GeoCore/CrsDescriptor.h"
#include "ImportCore/GeoImportStatus.h"

namespace Railway::Geo
{
struct FCrsInfo
{
    FCrsDescriptor Descriptor;
    FString Name, GeographicCode, HorizontalCode, VerticalCode, Area;
    TOptional<FGeoBox2> AreaDegrees;
    TArray<double> AxisToSI;
};

struct FCrsOperationPolicy
{
    bool bRequireHeight = false;
    TOptional<double> AcceptedWgs84Etrs89AccuracyM;
    FString Gcg2016Path, Gcg2016Sha256;
    TOptional<FGeoBox2> AreaDegrees;
};

template<typename T> struct FGeoImportResult
{
    EGeoImportStatus Status;
    T Value{};
    FString Detail{};
};

// Single-threaded. Normalized XY (longitude, latitude in degrees or easting,
// northing in CRS units). Two-dimensional operations preserve ancillary Z.
class ICoordinateOperation
{
public:
    virtual ~ICoordinateOperation() = default;
    virtual EGeoImportStatus TransformInPlace(TArrayView<FGeoVec3> Points) const = 0;
    virtual double AccuracyM() const = 0;
    virtual FString Description() const = 0;
};

class RAILWAYGEOIMPORT_API ICrsTransformer
{
public:
    virtual ~ICrsTransformer() = default;
    static TUniquePtr<ICrsTransformer> Make();
    virtual FGeoImportResult<FCrsInfo> Describe(const FRailwayCrsReference& Ref) const = 0;
    virtual FGeoImportResult<TUniquePtr<ICoordinateOperation>> Create(
        const FRailwayCrsReference& Src, const FRailwayCrsReference& Dst,
        const FCrsOperationPolicy& Policy = {}) const = 0;
};
}

// Geographic input uses the base datum of the projected CRS, in radians.
// Only conformal transverse Mercator grids explicitly recognized here are accepted.
namespace Railway::Geo
{
RAILWAYGEOIMPORT_API FGeoImportResult<double> HeadingFromGridBearing(
    const FCrsInfo& Projected, const FGeoPoint& Origin, double GridBearingRad);
}

#pragma once
#include "CoreMinimal.h"
#include "CrsTransformer.h"
#include "GeoCore/RasterGrid.h"
#include "RailwayGeoDefinitionTypes.h"

struct FRailwayGeoFrame;
class URailwayGeoDefinition;

// Shared by the 005.5 raster import and the 005.8 corridor analysis, so both use the same
// readers, CRS checks and coordinate operations.
namespace RailwayRaster
{
constexpr int64 MaxFileBytes = 268435456;

/** GeoTIFF by content, otherwise ASC, or XYZ by extension. Does not resolve CRS. */
bool Decode(TConstArrayView<uint8> Bytes, const FString& Extension, const FIntVector& XYZColumns,
    Railway::Geo::FRasterGrid& Out, FString& Error, TFunctionRef<bool()> Cancelled);

/** Fills an empty CRS from the embedded EPSG id and rejects unresolved or conflicting ones. */
bool ResolveCrs(FRailwayCrsReference& Crs, const std::string& Embedded, bool bHeight);

/** Writes the resolved CRS ids and height kind into a decoded grid. */
void ApplyCrs(Railway::Geo::FRasterGrid& Grid, const FRailwayCrsReference& Horizontal, const FRailwayCrsReference& Vertical);

/** Route frame to source CRS and source height to route height. Not thread safe: one instance per worker. */
struct FOperations
{
    TSharedPtr<const FRailwayGeoFrame> Frame;
    TUniquePtr<Railway::Geo::ICoordinateOperation> XY, Vertical;

    bool Create(const FRailwayCrsReference& Horizontal, const FRailwayCrsReference& SourceVertical,
        const FRailwayRasterSettings& Settings, const URailwayGeoDefinition& Geo, FString& Error, const FString* GeoidGrid=nullptr /* already resolved path, for other threads */);
    Railway::Geo::TGeoResult<Railway::Geo::FGeoPoint> Geographic(Railway::Geo::FGeoVec2 RouteM) const;
    Railway::Geo::TGeoResult<Railway::Geo::FGeoVec2> ToSource(Railway::Geo::FGeoVec2 RouteM) const;
    Railway::Geo::TGeoResult<double> ToRouteHeight(Railway::Geo::FGeoVec2 RouteM, double SourceZ) const;
};
}

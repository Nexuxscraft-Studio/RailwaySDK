#pragma once
#include "CoreMinimal.h"

class URailwayTerrainDataAsset;

namespace Railway::Geo
{
struct FRasterGrid;

// Route metres, positive X columns and Y rows. Caller owns origin-group,
// vertical CRS and source settings metadata. Outputs change only on success.
RAILWAYGEO_API bool PackRaster(const FRasterGrid&, URailwayTerrainDataAsset&, FString& Error);
RAILWAYGEO_API bool UnpackRaster(const URailwayTerrainDataAsset&, FRasterGrid&, FString& Error);
}

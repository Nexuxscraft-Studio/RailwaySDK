#pragma once
#include "CoreMinimal.h"
#include "GeoCore/RasterGrid.h"

namespace Railway::Geo
{
RAILWAYGEOIMPORT_API bool ReadGeoTiffBytes(TConstArrayView<uint8> Bytes, FRasterGrid& Out, FString& Error, TFunctionRef<bool()> Cancelled);
RAILWAYGEOIMPORT_API bool ReadGeoTiff(const FString& Path, FRasterGrid& Out, FString& Error, TFunctionRef<bool()> Cancelled);
}

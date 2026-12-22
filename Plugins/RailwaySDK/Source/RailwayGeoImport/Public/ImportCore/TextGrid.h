#pragma once
#include "GeoCore/RasterGrid.h"
#include <functional>
#include <string_view>

namespace Railway::Geo
{
struct FTextGridOptions
{
    int X = 0, Y = 1, Z = 2;
    std::size_t MaxCells = 16000000;
    std::function<bool()> Cancel;
};
// Geometry only. The import service must resolve both datums before use.
#if !defined(RAILWAYGEO_STANDALONE_TESTS)
RAILWAYGEOIMPORT_API
#endif
bool ReadTextGrid(std::string_view Bytes, bool XYZ, const FTextGridOptions& Options,
                  FRasterGrid& Out, std::string& Error);
}

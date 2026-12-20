#pragma once
#include "RenderGeometry/RailProfile.h"
#include <string_view>

namespace Railway::Rendering
{
RAILWAYRENDERING_API ERenderStatus ParseRailProfileCsv(std::string_view Text, FRailProfileDesc& Out, FRenderReport& Report);
RAILWAYRENDERING_API ERenderStatus ParseRailProfileJson(std::string_view Text, FRailProfileDesc& Out, FRenderReport& Report);
}

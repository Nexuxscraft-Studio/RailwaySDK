#pragma once
#include "CoreMinimal.h"

class URailwayGeoDefinition;
class URailwayTerrainDefinition;
class URailwayRouteDefinition;

// Creates a new linked set from authoring templates. Never updates existing assets.
class RAILWAYGEOEDITOR_API IGeoAssetWriter
{
public:
    virtual ~IGeoAssetWriter() = default;
    static IGeoAssetWriter& Get();
    virtual bool CreateRouteSet(const FString& Folder, const URailwayGeoDefinition& Geo,
        const URailwayTerrainDefinition& Terrain, const URailwayRouteDefinition& Route, FText& Error) = 0;
};

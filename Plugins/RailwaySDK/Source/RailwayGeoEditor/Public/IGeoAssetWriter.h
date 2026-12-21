#pragma once
#include "CoreMinimal.h"

class URailwayGeoDefinition;
class URailwayTerrainDefinition;
class URailwayRouteDefinition;
class URailwayGeoSourceDefinition;

// Creates new assets from authoring templates. Never updates existing assets.
// Creation is atomic and not undoable: on any failure no package file remains.
class RAILWAYGEOEDITOR_API IGeoAssetWriter
{
public:
    virtual ~IGeoAssetWriter() = default;
    static IGeoAssetWriter& Get();
    virtual bool CreateRouteSet(const FString& Folder, const URailwayGeoDefinition& Geo,
        const URailwayTerrainDefinition& Terrain, const URailwayRouteDefinition& Route, FText& Error) = 0;
    // Validates and saves one new GeoSource package. Returns the created asset or null.
    virtual URailwayGeoSourceDefinition* CreateGeoSource(const FString& Folder, const URailwayGeoSourceDefinition& Source, FText& Error) = 0;
};

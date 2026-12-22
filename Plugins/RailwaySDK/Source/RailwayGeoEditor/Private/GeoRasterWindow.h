#pragma once
#include "CoreMinimal.h"
#include "RailwayGeoDefinitionTypes.h"
#include "GeoRasterWindow.generated.h"

class URailwayRouteDefinition;
class URailwayTerrainDataAsset;

USTRUCT()
struct FRailwayRasterRequest
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, Category="Target")
    TSoftObjectPtr<URailwayRouteDefinition> Route;
    UPROPERTY(EditAnywhere, Category="Source")
    TArray<FFilePath> Files;
    UPROPERTY(EditAnywhere, Category="Source")
    FName DataRoot;
    UPROPERTY(EditAnywhere, Category="Source")
    FRailwayCrsReference Horizontal;
    UPROPERTY(EditAnywhere, Category="Source")
    FRailwayCrsReference Vertical;
    UPROPERTY(EditAnywhere, Category="Source")
    FRailwayGeoDataProvenance Provenance;
    UPROPERTY(EditAnywhere, Category="Grid")
    FRailwayRasterSettings Settings;
    UPROPERTY(EditAnywhere, Category="Asset")
    FString Folder = TEXT("/Game/Railway/Geo");
    UPROPERTY(EditAnywhere, Category="Asset")
    FName DefinitionId;
    UPROPERTY(EditAnywhere, Category="Asset")
    TSoftObjectPtr<URailwayGeoSourceDefinition> Existing;
    UPROPERTY(EditAnywhere, Category="Asset")
    TSoftObjectPtr<URailwayTerrainDataAsset> TerrainOutput;
    UPROPERTY(EditAnywhere, Category="Query")
    FVector2D QueryMeters = FVector2D::ZeroVector;
};
void OpenRailwayRasterWindow();

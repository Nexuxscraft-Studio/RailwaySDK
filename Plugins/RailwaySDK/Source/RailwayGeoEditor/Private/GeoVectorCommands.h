#pragma once
#include "CoreMinimal.h"
#include "GeoVectorImportService.h"

class UWorld;
class URailwayGeoSourceDefinition;

// Shared helpers of the console commands and the import window.
namespace RailwayGeoVector
{
bool ParseCrs(const FString& Text, bool bVertical, FRailwayCrsReference& Out, FString& Error);
bool ApplyOptions(const TMap<FString, FString>& Options, FRailwayVectorImportRequest& Request, FString& Error);
FString DescribeProbe(const Railway::Geo::FVectorFileProbe& Probe);
FString DescribeCorridor(const Railway::Geo::FVectorCorridorRegion& Corridor);
FString DescribeSource(UWorld* World, const URailwayGeoSourceDefinition& Source);
void OpenImportWindow();
}

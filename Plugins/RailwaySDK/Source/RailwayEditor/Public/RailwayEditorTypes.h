#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ARailwayRouteAnchor;
class URailwayGeoDefinition;
class URailwayRouteDefinition;
class URailwayTerrainDefinition;

enum class ERailwayIssueSeverity : uint8 { Info, Warning, Error };

/** One message of the validation list: what is wrong, where, and what to do next. Never contains local folders. */
struct FRailwayEditorIssue
{
	ERailwayIssueSeverity Severity = ERailwayIssueSeverity::Error;
	FName Code; // stable, for tests and documentation
	FText What;
	FText Fix;
	FSoftObjectPath Asset;
	TOptional<FVector> World; // cm
	FName Track; // SegmentId, if the issue belongs to one track
};

/** Stable reference to something in a route. Id is an asset path or a data ID, never an array index. */
struct FRailwaySelectionItem
{
	FName Kind;
	FString Id;
	bool operator==(const FRailwaySelectionItem&) const = default;
	friend uint32 GetTypeHash(const FRailwaySelectionItem& Item) { return HashCombine(GetTypeHash(Item.Kind), GetTypeHash(Item.Id)); }
};

namespace RailwaySelection
{
	inline const FName Route = TEXT("Route");
	inline const FName Anchor = TEXT("Anchor");
	inline const FName Geo = TEXT("Geo");
	inline const FName Reference = TEXT("Reference");
	inline const FName Terrain = TEXT("Terrain");
	inline const FName Source = TEXT("Source");
	inline const FName Corridor = TEXT("Corridor");
	inline const FName Tracks = TEXT("Tracks");
	inline const FName Track = TEXT("Track"); // Id: persistent ID of the track
	inline const FName Section = TEXT("Section"); // Id: GUID
	inline const FName Segment = TEXT("Segment"); // Id: GUID of the element
}

/** The open route as found in its assets and in the current level. Assets may be deleted at any time. */
struct FRailwayRouteContext
{
	TWeakObjectPtr<URailwayRouteDefinition> Route;
	TWeakObjectPtr<URailwayGeoDefinition> Geo;
	TWeakObjectPtr<URailwayTerrainDefinition> Terrain;
	TArray<TWeakObjectPtr<ARailwayRouteAnchor>> Anchors; // of this route in the current level
	int32 TerrainBlocks = 0; // generated Landscapes of this route in the current level, also with unloaded proxies

	ARailwayRouteAnchor* Anchor() const { return Anchors.Num() == 1 ? Anchors[0].Get() : nullptr; }
};

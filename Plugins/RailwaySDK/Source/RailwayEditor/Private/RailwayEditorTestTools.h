#pragma once

// Shared by the tests of the editor that need a route in memory.
#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "Misc/AutomationTest.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/StrongObjectPtr.h"

namespace RailwayEditorTest
{
/** Synthetic route in memory and an empty level. Nothing is saved. */
struct FTestRoute
{
	TStrongObjectPtr<URailwayGeoDefinition> Geo;
	TStrongObjectPtr<URailwayTerrainDefinition> Terrain;
	TStrongObjectPtr<URailwayRouteDefinition> Route;
	UWorld* World = nullptr;

	FTestRoute()
	{
		World = FAutomationEditorCommonUtils::CreateNewMap();
		const FString Id = TEXT("EditorTest") + FGuid::NewGuid().ToString();
		Geo.Reset(NewObject<URailwayGeoDefinition>(GetTransientPackage(), NAME_None, RF_Transactional));
		Geo->DefinitionId = FName(Id);
		Geo->DisplayName = INVTEXT("Test geo");
		Geo->GeographicCrs.Authority = Geo->VerticalCrs.Authority = TEXT("EPSG");
		Geo->GeographicCrs.Code = TEXT("4258");
		Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
		Geo->VerticalCrs.Code = TEXT("7837");
		Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
		Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
		Geo->GeographicCrs.Resolution = Geo->VerticalCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
		Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
		Geo->LatitudeDegrees = 51;
		Geo->LongitudeDegrees = 9;
		Geo->ElevationMeters = 200;
		Terrain.Reset(NewObject<URailwayTerrainDefinition>(GetTransientPackage(), NAME_None, RF_Transactional));
		Terrain->DefinitionId = FName(Id);
		Terrain->DisplayName = INVTEXT("Test terrain");
		Terrain->Geo = Geo.Get();
		Route.Reset(NewObject<URailwayRouteDefinition>(GetTransientPackage(), NAME_None, RF_Transactional));
		Route->DefinitionId = FName(Id);
		Route->DisplayName = INVTEXT("Synthetic test route");
		Route->Geo = Geo.Get();
		Route->Terrain = Terrain.Get();
	}

	~FTestRoute()
	{
		if (auto* Editor = URailwayEditorSubsystem::Get()) Editor->CloseRoute();
	}

	ARailwayRouteAnchor* Place(const FVector& Location = FVector::ZeroVector)
	{
		FActorSpawnParameters Args;
		Args.ObjectFlags |= RF_Transactional;
		auto* Anchor = World->SpawnActor<ARailwayRouteAnchor>(Location, FRotator::ZeroRotator, Args);
		Anchor->Route = Route.Get();
		FText Error;
		Anchor->RegisterRoute(Error);
		return Anchor;
	}
};
}
#endif

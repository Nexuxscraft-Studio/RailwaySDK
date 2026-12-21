#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "Misc/ScopeExit.h"
#include "Engine/World.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "RailwayDefinitions.h"
#include "TrackUnreal/RailwayTrackConversion.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeoPlacementTest, "Railway.Geo.Placement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayGeoPlacementTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	if (!TestNotNull(TEXT("World subsystem"), Registry)) return false;

	auto* Geo = NewObject<URailwayGeoDefinition>();
	Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Geo->DefinitionId = TEXT("SyntheticGeo");
	Geo->DisplayName = FText::FromName(Geo->DefinitionId);
	Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
	Geo->GeographicCrs.Authority = TEXT("TEST");
	Geo->GeographicCrs.Code = TEXT("Synthetic");
	Geo->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
	Geo->VerticalCrs = Geo->GeographicCrs;
	Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
	Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
	auto* Terrain = NewObject<URailwayTerrainDefinition>();
	Terrain->DefinitionId = TEXT("SyntheticTerrain");
	Terrain->DisplayName = FText::FromName(Terrain->DefinitionId);
	Terrain->Geo = Geo;
	auto* Route = NewObject<URailwayRouteDefinition>();
	Route->DefinitionId = TEXT("RouteA");
	Route->DisplayName = FText::FromName(Route->DefinitionId);
	Route->Geo = Geo;
	Route->Terrain = Terrain;

	auto* A = World->SpawnActor<ARailwayRouteAnchor>();
	auto* B = World->SpawnActor<ARailwayRouteAnchor>();
	if (!TestNotNull(TEXT("First anchor"), A) || !TestNotNull(TEXT("Second anchor"), B)) return false;
	TestFalse(TEXT("Non-spatial"), A->GetIsSpatiallyLoaded());
	TestFalse(TEXT("Cannot opt in to distance streaming"), A->CanChangeIsSpatiallyLoadedFlag());
	FText Error;
	TestFalse(TEXT("Missing route"), A->RegisterRoute(Error));
	A->Route = Route;
	A->SetActorScale3D(FVector(2));
	TestFalse(TEXT("Scale rejected"), A->RegisterRoute(Error));
	A->SetActorScale3D(FVector::OneVector);
	A->SetActorRotation(FRotator(2, 0, 0));
	TestFalse(TEXT("Landscape tilt rejected"), A->RegisterRoute(Error));
	A->SetActorTransform(FTransform(FRotator(0, 23.7, 0), FVector(12345, -450, 76)));
	Terrain->Geo = NewObject<URailwayGeoDefinition>();
	TestFalse(TEXT("Mismatched terrain reference"), A->RegisterRoute(Error));
	FDataValidationContext RouteContext;
	TestTrue(TEXT("Validator rejects mismatched reference"), Route->IsDataValid(RouteContext) == EDataValidationResult::Invalid);
	Terrain->Geo = Geo;
	auto* Manifest = NewObject<URailwayTerrainDataAsset>();
	Terrain->RuntimeData = Manifest;
	Manifest->OriginGroupHash = TEXT("stale");
	TestFalse(TEXT("Stale terrain manifest"), A->RegisterRoute(Error));
	FDataValidationContext TerrainContext;
	TestTrue(TEXT("Validator rejects stale manifest"), Terrain->IsDataValid(TerrainContext) == EDataValidationResult::Invalid);
	Terrain->RuntimeData.Reset();
	if (!A->RegisterRoute(Error))
	{
		AddError(Error.ToString());
		return false;
	}
	B->Route = Route;
	TestFalse(TEXT("Duplicate ID"), B->RegisterRoute(Error));
	auto* Second = DuplicateObject<URailwayRouteDefinition>(Route, GetTransientPackage(), MakeUniqueObjectName(
		GetTransientPackage(), URailwayRouteDefinition::StaticClass(), TEXT("RouteB")));
	Second->DefinitionId = TEXT("RouteB");
	B->Route = Second;
	TestTrue(TEXT("Independent second route"), B->RegisterRoute(Error));
	TestTrue(TEXT("Second placement"), Registry->GetRouteToWorld(Second->DefinitionId).IsSet());

	const auto Id = Route->DefinitionId;
	for (const Railway::Geo::FGeoVec3 P : {Railway::Geo::FGeoVec3{0,0,0}, {135.2,-4,70}, {1234,100,-4}})
	{
		const auto Point = Registry->RouteToWorldCm(Id, P);
		if (!TestTrue(TEXT("Known route"), Point.IsSet())) return false;
		const FVector Expected = Railway::Track::Unreal::ToUnrealPosition({P.X,P.Y,P.Z}, A->GetActorTransform());
		TestTrue(TEXT("Track placement"), Expected == *Point);
		const auto Back = Registry->WorldCmToRoute(Id, *Point);
		TestTrue(TEXT("Metre round trip"), Back && FVector::Dist(FVector(Back->X,Back->Y,Back->Z), FVector(P.X,P.Y,P.Z)) <= 5.5e-12);
	}

		TestFalse(TEXT("Unknown ellipsoid has no geographic frame"), Registry->GetRouteFrame(Id).IsValid());
	Geo->GeographicCrs.Authority = TEXT("EPSG");
	Geo->GeographicCrs.Code = TEXT("4258");
	Geo->VerticalCrs.Authority = TEXT("EPSG");
	Geo->VerticalCrs.Code = TEXT("7837");
	Geo->LatitudeDegrees = 51;
	Geo->LongitudeDegrees = 9;
	Geo->ElevationMeters = 200;
	Geo->HeadingRadians = UE_DOUBLE_HALF_PI;
	if (!TestTrue(TEXT("Register ETRS89"), A->RegisterRoute(Error))) return false;
	const Railway::Geo::FGeoPoint Input{FMath::DegreesToRadians(51.), FMath::DegreesToRadians(10.), 205};
	const auto Cm = Registry->GeographicToWorldCm(Id, Input);
	if (!TestTrue(TEXT("Projected world point"), Cm.IsSet())) return false;
	const auto BackGeo = Registry->WorldToGeographic(Id, *Cm);
	if (!TestTrue(TEXT("Inverse world point"), BackGeo.IsSet())) return false;
	TestTrue(TEXT("Geographic round trip"), FMath::Abs(BackGeo->Geographic.LatRad - Input.LatRad) < 1.e-13 &&
		FMath::Abs(BackGeo->Geographic.LonRad - Input.LonRad) < 1.e-13 &&
		FMath::Abs(BackGeo->Geographic.HeightM - Input.HeightM) < 1.e-8);
	TestTrue(TEXT("Physical height in centimetres"), FMath::Abs(Cm->Z - 576) < 1.e-8);
	TestTrue(TEXT("Grid north"), BackGeo->GridNorthWorld.Equals(-A->GetActorRightVector(), 1.e-12));
	TestTrue(TEXT("True north west of grid north"), FVector::DotProduct(BackGeo->TrueNorthWorld, A->GetActorForwardVector()) < 0);
	TestFalse(TEXT("Other anchor snapshot unaffected"), Registry->GetRouteFrame(Second->DefinitionId).IsValid());
	const FTransform Local(FVector(100, 0, 0));
	FTransform Block = Local * A->GetActorTransform();
	TestTrue(TEXT("Expected placement"), Registry->ValidatePlacement(Id, Block, Local, Error));
	Block.AddToTranslation(FVector(1, 0, 0));
	TestFalse(TEXT("Moved actor"), Registry->ValidatePlacement(Id, Block, Local, Error));
	A->Destroy();
	TestFalse(TEXT("Destroyed anchor removed"), Registry->GetRouteToWorld(Id).IsSet());
	TestTrue(TEXT("Other route preserved"), Registry->GetRouteToWorld(Second->DefinitionId).IsSet());
	return true;
}
#endif

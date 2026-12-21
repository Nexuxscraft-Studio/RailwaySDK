#if WITH_DEV_AUTOMATION_TESTS
// Opt-in editor fixture for the practical Build 005.4 vector import check: one GeoDefinition,
// two routes and a map with two differently placed route anchors. Persists packages, so run it
// only in a disposable project copy with -GeoVectorDemo (see BUILD005_04_VALIDATION.md).
#include "Editor.h"
#include "IGeoAssetWriter.h"
#include "LevelEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "RailwayDefinitions.h"
#include "UObject/SavePackage.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoVectorDemoFixture, "Railway.Geo.Vector.DemoFixture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoVectorDemoFixture::RunTest(const FString&)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("GeoVectorDemo")))
	{
		AddInfo(TEXT("Skipped persistent demo fixture. Use a disposable project copy and -GeoVectorDemo."));
		return true;
	}
	const FString Folder = TEXT("/Game/GeoVectorDemo");
	const FString Map = Folder / TEXT("DemoMap");
	auto* Geo = NewObject<URailwayGeoDefinition>();
	auto* Terrain = NewObject<URailwayTerrainDefinition>();
	auto* Route = NewObject<URailwayRouteDefinition>();
	Geo->DefinitionId = TEXT("DemoGeo504");
	Terrain->DefinitionId = TEXT("DemoTerrain504");
	Route->DefinitionId = TEXT("DemoRouteA");
	Geo->DisplayName = Terrain->DisplayName = Route->DisplayName = FText::FromString(TEXT("Synthetic vector demo"));
	// Same synthetic origin as Tests/GeoVector (not survey data).
	Geo->LatitudeDegrees = 51.;
	Geo->LongitudeDegrees = 11.;
	Geo->ElevationMeters = 200.;
	Geo->HeadingRadians = 0.3;
	Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Geo->GeographicCrs.Authority = TEXT("EPSG");
	Geo->GeographicCrs.Code = TEXT("4258");
	Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
	Geo->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
	Geo->VerticalCrs = Geo->GeographicCrs;
	Geo->VerticalCrs.Code = TEXT("7837");
	Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
	Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
	FText Error;
	if (!IGeoAssetWriter::Get().CreateRouteSet(Folder, *Geo, *Terrain, *Route, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	// Second route on the same GeoDefinition.
	auto* RouteA = LoadObject<URailwayRouteDefinition>(nullptr, *(Folder / TEXT("DemoRouteA.DemoRouteA")));
	if (!TestNotNull(TEXT("Route A"), RouteA)) return false;
	UPackage* PackageB = CreatePackage(*(Folder / TEXT("DemoRouteB")));
	auto* RouteB = DuplicateObject<URailwayRouteDefinition>(RouteA, PackageB, TEXT("DemoRouteB"));
	RouteB->SetFlags(RF_Public | RF_Standalone);
	RouteB->DefinitionId = TEXT("DemoRouteB");
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(PackageB, RouteB, *FPackageName::LongPackageNameToFilename(PackageB->GetName(),
		FPackageName::GetAssetPackageExtension()), Args)) return false;

	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	if (FPackageName::DoesPackageExist(Map) || !Levels->NewLevel(Map, false)) return false;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	auto* A = World->SpawnActor<ARailwayRouteAnchor>();
	auto* B = World->SpawnActor<ARailwayRouteAnchor>(FVector(0, 200000, 0), FRotator(0, 90, 0));
	A->Route = RouteA;
	B->Route = RouteB;
	if (!A->RegisterRoute(Error) || !B->RegisterRoute(Error))
	{
		AddError(Error.ToString());
		return false;
	}
	// Top-down overview of both placements (stored editor camera of the map).
	if (World->EditorViews.Num() > LVT_Perspective)
		World->EditorViews[LVT_Perspective] = FLevelViewportInfo(FVector(40000, 160000, 260000), FRotator(-89.9, 0, 0), DEFAULT_ORTHOZOOM);
	World->MarkPackageDirty();
	return Levels->SaveCurrentLevel();
}
#endif

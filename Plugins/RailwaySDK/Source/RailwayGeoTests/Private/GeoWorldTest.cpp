#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "GeoUnreal/GeoCoordinateDisplay.h"
#include "Tests/AutomationCommon.h"
#include "WorldPartition/WorldPartition.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "IGeoAssetWriter.h"
#include "LevelEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "RailwayDefinitions.h"
#include "Tests/AutomationEditorCommon.h"

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckGeoPIE, FAutomationTestBase*, Test);
bool FCheckGeoPIE::Update()
{
    UWorld* World = GEditor->PlayWorld;
    Test->TestTrue(TEXT("Partitioned PIE world"), World && World->GetWorldPartition());
    auto* Registry = World ? World->GetSubsystem<URailwayGeoSubsystem>() : nullptr;
    Test->TestTrue(TEXT("PIE registration"), Registry && Registry->GetRouteToWorld(TEXT("SyntheticRoute502")).IsSet());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoWorldTest, "Railway.Geo.WorldFixture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoWorldTest::RunTest(const FString&)
{
    // Explicit opt-in only: changes the current map and persists synthetic packages.
    const bool Create = FParse::Param(FCommandLine::Get(), TEXT("GeoCreateFixture"));
    if (!Create && !FParse::Param(FCommandLine::Get(), TEXT("GeoLoadFixture")))
    {
        AddInfo(TEXT("Skipped persistent fixture. Use a disposable project copy and -GeoCreateFixture or -GeoLoadFixture."));
        return true;
    }
    const FString Folder = TEXT("/Game/GeoWorld502");
    const FString Map = Folder / TEXT("SyntheticMap");
    auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
    if (Create)
    {
        auto* Geo = NewObject<URailwayGeoDefinition>();
        auto* Terrain = NewObject<URailwayTerrainDefinition>();
        auto* Route = NewObject<URailwayRouteDefinition>();
        Geo->DefinitionId = TEXT("SyntheticGeo502");
        Terrain->DefinitionId = TEXT("SyntheticTerrain502");
        Route->DefinitionId = TEXT("SyntheticRoute502");
        Geo->DisplayName = Terrain->DisplayName = Route->DisplayName = FText::FromString(TEXT("Synthetic"));
        Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
        Geo->GeographicCrs.Authority = TEXT("TEST");
        Geo->GeographicCrs.Code = TEXT("Horizontal");
        Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
        Geo->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
        Geo->VerticalCrs = Geo->GeographicCrs;
        Geo->VerticalCrs.Code = TEXT("Physical");
        Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
        Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
        TestTrue(TEXT("CRS labelled"), FGeoCoordinateDisplay::Origin(*Geo).ToString().Contains(TEXT("TEST:Physical")));
        FText Error;
        auto& Writer = IGeoAssetWriter::Get();
        Terrain->DisplayName = FText::GetEmpty();
        TestFalse(TEXT("Reject invalid set"), Writer.CreateRouteSet(Folder,*Geo,*Terrain,*Route,Error));
        Terrain->DisplayName = Geo->DisplayName;
        TStrongObjectPtr<URailwayGeoDefinition> KeepGeo(Geo);
        TStrongObjectPtr<URailwayTerrainDefinition> KeepTerrain(Terrain);
        TStrongObjectPtr<URailwayRouteDefinition> KeepRoute(Route);
        CollectGarbage(RF_NoFlags);
        if (!Writer.CreateRouteSet(Folder,*Geo,*Terrain,*Route,Error))
        {
            AddError(Error.ToString());
            return false;
        }
        TestFalse(TEXT("Refuse replacement"), Writer.CreateRouteSet(Folder,*Geo,*Terrain,*Route,Error));
        if (FPackageName::DoesPackageExist(Map) || !Levels->NewLevel(Map,true)) return false;
        auto* Anchor = GEditor->GetEditorWorldContext().World()->SpawnActor<ARailwayRouteAnchor>();
        Anchor->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(Folder / TEXT("SyntheticRoute502.SyntheticRoute502")));
        Anchor->MarkPackageDirty();
        if (!Anchor->RegisterRoute(Error)) { AddError(Error.ToString()); return false; }
        return Levels->SaveCurrentLevel();
    }
    if (!Levels->LoadLevel(Map)) return false;
    auto* World = GEditor->GetEditorWorldContext().World();
    TestNotNull(TEXT("World Partition"), World->GetWorldPartition());
    auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
    TestTrue(TEXT("Reloaded route"), Registry && Registry->GetRouteToWorld(TEXT("SyntheticRoute502")).IsSet());
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.f));
    ADD_LATENT_AUTOMATION_COMMAND(FCheckGeoPIE(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif

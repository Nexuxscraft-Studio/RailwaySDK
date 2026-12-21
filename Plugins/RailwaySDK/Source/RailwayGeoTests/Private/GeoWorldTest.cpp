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

#include "Camera/CameraActor.h"
#include "HAL/IConsoleManager.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "Engine/LevelStreaming.h"
#include "EngineUtils.h"

namespace
{
const FVector ProbePosition(2020000, 2020000, 100);
const FName ProbeTag(TEXT("GeoSpatialProbe"));

class FCheckGeoPIE final : public IAutomationLatentCommand
{
    enum class EPhase { Start, Load, Unload, Reload };
    EPhase Phase = EPhase::Start;
    FAutomationTestBase* Test;
    TWeakObjectPtr<UWorldPartitionStreamingSourceComponent> Source;
    TWeakObjectPtr<ULevelStreaming> Cell;
    TWeakObjectPtr<ARailwayRouteAnchor> Anchor;
    double Deadline = 0;

public:
    explicit FCheckGeoPIE(FAutomationTestBase* InTest) : Test(InTest) {}

    bool Update() override
    {
        UWorld* World = GEditor->PlayWorld;
        if (!World || !World->GetWorldPartition() || !World->GetWorldPartition()->IsStreamingEnabled())
        {
            Test->AddError(TEXT("PIE requires enabled World Partition streaming"));
            return true;
        }
        auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
        const FName Id(TEXT("SyntheticRoute502"));
        if (!Registry || !Registry->GetRouteToWorld(Id).IsSet())
        {
            Test->AddError(TEXT("Lost route registration during WP streaming"));
            return true;
        }
        if (Phase == EPhase::Start)
        {
            for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It) Anchor = *It;
            auto* Owner = World->SpawnActor<ACameraActor>(ProbePosition, FRotator::ZeroRotator);
            if (!Test->TestNotNull(TEXT("Streaming source owner"), Owner)) return true;
            Source = NewObject<UWorldPartitionStreamingSourceComponent>(Owner);
            Source->RegisterComponent();
            Phase = EPhase::Load;
            Deadline = FPlatformTime::Seconds() + 30;
        }
        if (!Anchor.IsValid() || !Source.IsValid() || FPlatformTime::Seconds() > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("WP phase %d timed out or lost anchor/source"), int32(Phase)));
            return true;
        }
        ACameraActor* Probe = nullptr;
        for (TActorIterator<ACameraActor> It(World); It; ++It)
            if (It->ActorHasTag(ProbeTag)) Probe = *It;

        if (Phase == EPhase::Unload)
        {
            if (Probe || !Cell.IsValid() || Cell->GetLoadedLevel()) return false;
            Test->AddInfo(TEXT("Spatial cell unloaded, original anchor and registration retained"));
            Source->EnableStreamingSource();
            Phase = EPhase::Reload;
            Deadline = FPlatformTime::Seconds() + 30;
            return false;
        }
        if (!Probe) return false;
        for (ULevelStreaming* Level : World->GetStreamingLevels())
        {
            if (!Level || Level->GetLoadedLevel() != Probe->GetLevel()) continue;
            if (Phase == EPhase::Reload)
            {
                Test->TestTrue(TEXT("Same spatial cell reloaded"), Cell.Get() == Level);
                Test->AddInfo(TEXT("Spatial probe returned after re-enabling streaming source"));
                return true;
            }
            Cell = Level;
            Test->AddInfo(FString::Printf(TEXT("Loaded spatial probe in %s"), *Level->GetName()));
            Source->DisableStreamingSource();
            Phase = EPhase::Unload;
            Deadline = FPlatformTime::Seconds() + 30;
            return false;
        }
        Test->AddError(TEXT("Probe must belong to a streamed level"));
        return true;
    }
};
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
        Geo->GeographicCrs.Authority = TEXT("EPSG");
        Geo->GeographicCrs.Code = TEXT("4258");
        Geo->LatitudeDegrees = 51.;
        Geo->LongitudeDegrees = 9.;
        Geo->ElevationMeters = 200.;
        Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
        Geo->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
        Geo->VerticalCrs = Geo->GeographicCrs;
        Geo->VerticalCrs.Code = TEXT("7837");
        Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
        Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
        TestTrue(TEXT("CRS labelled"), FGeoCoordinateDisplay::Origin(*Geo).ToString().Contains(TEXT("EPSG:7837")));
        FText Error;
        auto& Writer = IGeoAssetWriter::Get();
        Terrain->DisplayName = FText::GetEmpty();
        TestFalse(TEXT("Reject invalid set"), Writer.CreateRouteSet(Folder,*Geo,*Terrain,*Route,Error));
        Terrain->DisplayName = Geo->DisplayName;
        // Retry the same names without forcing a global garbage collection.
        if (!Writer.CreateRouteSet(Folder,*Geo,*Terrain,*Route,Error))
        {
            AddError(Error.ToString());
            return false;
        }
        TestFalse(TEXT("Refuse replacement"), Writer.CreateRouteSet(Folder,*Geo,*Terrain,*Route,Error));
        if (FPackageName::DoesPackageExist(Map) || !Levels->NewLevel(Map,true)) return false;
        auto* FixtureWorld = GEditor->GetEditorWorldContext().World();
        auto* Partition = FixtureWorld->GetWorldPartition();
        if (!Partition) return false;
        Partition->SetEnableStreaming(true);
        FixtureWorld->MarkPackageDirty();
        auto* Probe = FixtureWorld->SpawnActor<ACameraActor>(ProbePosition, FRotator::ZeroRotator);
        if (!Probe || !Probe->GetIsSpatiallyLoaded()) return false;
        Probe->Tags.Add(ProbeTag);
        Probe->MarkPackageDirty();
        auto* Anchor = FixtureWorld->SpawnActor<ARailwayRouteAnchor>();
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
    for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
    {
        GEditor->SelectNone(false, true);
        GEditor->SelectActor(*It, true, false);
        TestTrue(TEXT("Selected host command"), IConsoleManager::Get().ProcessUserConsoleInput(
            TEXT("Railway.Geo.CheckSelected SyntheticRoute502"), *GLog, World));
        TestTrue(TEXT("Selected geographic probe"), IConsoleManager::Get().ProcessUserConsoleInput(
            TEXT("Railway.Geo.Probe 51.01 9.02 205 25832"), *GLog, World));
        GEditor->SelectNone(false, true);
    }

    // Only alter a synthetic, in-memory migration target in this opt-in editor session.
    TStrongObjectPtr<URailwayGeoDefinition> Legacy(NewObject<URailwayGeoDefinition>());
    Legacy->MigrateSchemaOne();
    const FString OriginalHash = Legacy->OriginGroupHash;
    const FString Command = FString::Printf(TEXT("Railway.Geo.ResolveCrs %s %s/SyntheticGeo502.SyntheticGeo502"),
        *Legacy->GetPathName(), *Folder);
    if (!IConsoleManager::Get().ProcessUserConsoleInput(*Command, *GLog, World) ||
        Legacy->OriginGroupHash == OriginalHash)
    {
        AddError(TEXT("ResolveCrs did not update locked migration target"));
        return false;
    }
    const FString ResolvedHash = Legacy->OriginGroupHash;
    TestTrue(TEXT("Undo restores unresolved CRS and lock"), GEditor->UndoTransaction() &&
        Legacy->bOriginLocked && Legacy->OriginGroupHash == OriginalHash &&
        Legacy->GeographicCrs.Resolution == ERailwayCrsResolution::Unresolved);
    TestTrue(TEXT("Redo restores CRS and matching lock"), GEditor->RedoTransaction() &&
        Legacy->OriginGroupHash == ResolvedHash && Legacy->ComputeOriginGroupHash() == ResolvedHash);
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.f));
    ADD_LATENT_AUTOMATION_COMMAND(FCheckGeoPIE(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif

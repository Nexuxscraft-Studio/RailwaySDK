#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "IGeoAssetWriter.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "RailwayDefinitions.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoRollbackTest, "Railway.Geo.PublishRollback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoRollbackTest::RunTest(const FString&)
{
    auto* Geo = NewObject<URailwayGeoDefinition>();
    auto* Terrain = NewObject<URailwayTerrainDefinition>();
    auto* Route = NewObject<URailwayRouteDefinition>();
    Geo->bHasGeographicReference = false;
    Geo->DefinitionId = TEXT("TestGeo");
    Terrain->DefinitionId = TEXT("TestTerrain");
    Route->DefinitionId = TEXT("TestRoute");
    Geo->DisplayName = Terrain->DisplayName = Route->DisplayName = FText::FromString(TEXT("Synthetic"));
    auto& Files = IFileManager::Get();
    for (const FName Blocked : {Terrain->DefinitionId, Route->DefinitionId})
    {
        const FString Folder = TEXT("/Game/GeoRollback_") + FGuid::NewGuid().ToString();
        const FString Directory = FPackageName::LongPackageNameToFilename(Folder);
        const FString Obstacle = Directory / (Blocked.ToString() + TEXT(".uasset"));
        // A directory at the second/third filename allows staging but refuses the OS rename.
        if (Files.DirectoryExists(*Directory) || !Files.MakeDirectory(*Obstacle, true)) return false;
        ON_SCOPE_EXIT
        {
            Files.DeleteDirectory(*Obstacle, false, false);
            Files.DeleteDirectory(*Directory, false, false);
        };
        FText Error;
        TestFalse(TEXT("Expected publish failure"),
            IGeoAssetWriter::Get().CreateRouteSet(Folder, *Geo, *Terrain, *Route, Error));
        TestTrue(TEXT("Reached blocked target"), Error.ToString().Contains(TEXT("Cannot publish ") + (Folder / Blocked.ToString())));
        TestTrue(TEXT("Obstacle preserved"), Files.DirectoryExists(*Obstacle));
        TArray<FString> Leftovers;
        Files.FindFiles(Leftovers, *(Directory / TEXT("*")), true, false);
        TestEqual(TEXT("No staged or published files remain"), Leftovers.Num(), 0);
        for (const auto Id : {Geo->DefinitionId, Terrain->DefinitionId, Route->DefinitionId})
            TestNull(TEXT("No in-memory package remains"), FindPackage(nullptr, *(Folder / Id.ToString())));
        AddInfo(Error.ToString());
        // Retrying must reach the same OS failure, never an occupied package guard.
        Error = FText::GetEmpty();
        TestFalse(TEXT("Retry still blocked by directory"),
            IGeoAssetWriter::Get().CreateRouteSet(Folder, *Geo, *Terrain, *Route, Error));
        TestTrue(TEXT("Retry reached publication"), Error.ToString().Contains(TEXT("Cannot publish ") + (Folder / Blocked.ToString())));
        Leftovers.Reset();
        Files.FindFiles(Leftovers, *(Directory / TEXT("*")), true, false);
        TestEqual(TEXT("Retry also rolled back"), Leftovers.Num(), 0);
    }
    return true;
}
#endif

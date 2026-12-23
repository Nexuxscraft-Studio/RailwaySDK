#include "GeoRasterWindow.h"
#include "GeoLandscapeGenerator.h"
#include "GeoTerrainCorridor.h"
#include "Modules/ModuleManager.h"
#include "GeoVectorCommands.h"
#include "ToolMenus.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/GeoCoordinateDisplay.h"
#include "HAL/IConsoleManager.h"

namespace
{
void CheckSelectedHosts(const TArray<FString>& Args)
{
    if (!GEditor || Args.Num() != 1)
    {
        UE_LOG(LogTemp, Warning, TEXT("Usage: Railway.Geo.CheckSelected <RouteDefinitionId>"));
        return;
    }
    const FName Id(*Args[0]);
    for (FSelectionIterator It(*GEditor->GetSelectedActors()); It; ++It)
    {
        const auto* Host = Cast<AActor>(*It);
        if (!Host) continue;
        const auto* Registry = UWorld::GetSubsystem<URailwayGeoSubsystem>(Host->GetWorld());
        FText Error;
        if (!Registry || !Registry->ValidatePlacement(Id, Host->GetActorTransform(), FTransform::Identity, Error))
        {
            UE_LOG(LogTemp, Warning, TEXT("%s does not match %s. %s"), *Host->GetPathName(), *Args[0], *Error.ToString());
        }
        else
        {
            UE_LOG(LogTemp, Display, TEXT("%s matches %s."), *Host->GetPathName(), *Args[0]);
        }
    }
}

FAutoConsoleCommand CheckHosts(TEXT("Railway.Geo.CheckSelected"),
    TEXT("Compare selected host transforms with a route anchor by DefinitionId."),
    FConsoleCommandWithArgsDelegate::CreateStatic(CheckSelectedHosts));
}

namespace
{
class FRailwayGeoEditorModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        if (IsRunningCommandlet()) return;
        UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([this]
        {
            FToolMenuOwnerScoped Owner(this);
            UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
            FToolMenuSection& Section = Menu->FindOrAddSection("Railway", NSLOCTEXT("RailwayGeo", "RailwaySection", "Railway"));
            Section.AddMenuEntry("RailwayGeoRaster", NSLOCTEXT("RailwayGeo","Raster","Import Terrain Raster..."),
                NSLOCTEXT("RailwayGeo","RasterTip","Validate and sample elevation grids."), FSlateIcon(),
                FUIAction(FExecuteAction::CreateStatic(&OpenRailwayRasterWindow)));
            Section.AddMenuEntry("RailwayGeoLandscape", NSLOCTEXT("RailwayGeo","Landscape","Generate Landscape from Terrain..."),
                NSLOCTEXT("RailwayGeo","LandscapeTip","Create native Unreal Landscape blocks from an imported height field."), FSlateIcon(),
                FUIAction(FExecuteAction::CreateStatic(&OpenRailwayLandscapeWindow)));
            Section.AddMenuEntry("RailwayGeoCorridor", NSLOCTEXT("RailwayGeo","Corridor","Terrain Corridor..."),
                NSLOCTEXT("RailwayGeo","CorridorTip","Plan terrain tiles along a KML reference, assign elevation files and generate streamed Landscape."), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([]{ OpenRailwayCorridorWindow(); })));
            Section.AddMenuEntry("RailwayGeoVectorImport", NSLOCTEXT("RailwayGeo", "VectorImport", "Import Geo Vector Reference..."),
                NSLOCTEXT("RailwayGeo", "VectorImportTip", "Import KML, KMZ, GeoJSON, GPX or CSV reference geometry into a GeoSource and draw it."),
                FSlateIcon(), FUIAction(FExecuteAction::CreateStatic(&RailwayGeoVector::OpenImportWindow)));
        }));
    }

    virtual void ShutdownModule() override
    {
        if (UObjectInitialized() && UToolMenus::TryGet())
        {
            UToolMenus::UnRegisterStartupCallback(this);
            UToolMenus::UnregisterOwner(this);
        }
    }
};
}

IMPLEMENT_MODULE(FRailwayGeoEditorModule, RailwayGeoEditor)

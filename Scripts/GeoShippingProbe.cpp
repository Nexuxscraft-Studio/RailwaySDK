// Test-only alternative game entry point for a disposable copy. Never compile into a release.
#include "RailwaySDK.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "WorldPartition/WorldPartition.h"

class FGeoProbeGameModule final : public FDefaultGameModuleImpl
{
public:
    void StartupModule() override
    {
        FDefaultGameModuleImpl::StartupModule();
        FTSTicker::GetCoreTicker().AddTicker(TEXT("GeoShippingProbe"), 0.25f,
            [Attempts = 0](float) mutable
            {
                if (GEngine)
                {
                    for (const FWorldContext& Context : GEngine->GetWorldContexts())
                    {
                        UWorld* World = Context.World();
                        if (!World || !World->IsGameWorld() || !World->HasBegunPlay()) continue;
                        const auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
                        const auto* Partition = World->GetWorldPartition();
                        if (!Registry || !Partition || !Partition->IsStreamingEnabled()) continue;
                        const auto Point = Registry->RouteToWorldCm(TEXT("SyntheticRoute502"), {1,2,3});
                        if (!Point || !Point->Equals(FVector(100,200,300), 1.e-9)) continue;
                        const auto& Modules = FModuleManager::Get();
                        if (Modules.IsModuleLoaded(TEXT("RailwayGeoImport")) ||
                            Modules.IsModuleLoaded(TEXT("RailwayGeoEditor")) ||
                            Modules.IsModuleLoaded(TEXT("RailwayGeoTests")) ||
                            Modules.IsModuleLoaded(TEXT("UnrealEd"))) break;
                        const bool Written = FFileHelper::SaveStringToFile(
                            TEXT("SyntheticRoute502: BeginPlay, WP streaming, route (1,2,3) m -> (100,200,300) cm, runtime only"),
                            *(FPaths::ProjectSavedDir() / TEXT("GeoShippingProbe.txt")));
                        FPlatformMisc::RequestExitWithStatus(false, Written ? 0 : 43, TEXT("GeoShippingProbe"));
                        return false;
                    }
                }
                if (++Attempts < 120) return true;
                FPlatformMisc::RequestExitWithStatus(false, 42, TEXT("GeoShippingProbe"));
                return false;
            });
    }
};

IMPLEMENT_PRIMARY_GAME_MODULE(FGeoProbeGameModule, RailwaySDK, "RailwaySDK");

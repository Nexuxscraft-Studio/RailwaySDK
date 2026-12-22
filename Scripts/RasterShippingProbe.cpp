// Disposable game entry point for the Build 005.5 cooked manifest check only.
#include "RailwaySDK.h"
#include "Containers/Ticker.h"
#include "GeoUnreal/RasterManifest.h"
#include "GeoCore/RasterGrid.h"
#include "RailwayDefinitions.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

class FRasterProbeModule final : public FDefaultGameModuleImpl
{
public:
    void StartupModule() override
    {
        FDefaultGameModuleImpl::StartupModule();
        FTSTicker::GetCoreTicker().AddTicker(TEXT("RasterCookProbe"),1.f,[](float)
        {
            using namespace Railway::Geo;
            auto* Asset=LoadObject<URailwayTerrainDataAsset>(nullptr,TEXT("/Game/RasterCook505/Height505.Height505"));
            FRasterGrid Grid;
            FString Error;
            bool Passed=Asset && UnpackRaster(*Asset,Grid,Error);
            if (Passed)
            {
                FRouteHeightField Field(MoveTemp(Grid),1);
                const auto Z=Field.HeightAt(0,0);
                Passed=Z.IsOk() && Z.Value().ZM==15. && Field.HeightAt(10,10).Status()==EGeoStatus::NoData;
            }
            for (const TCHAR* Name:{TEXT("RailwayGeoImport"),TEXT("RailwayGeoEditor"),TEXT("RailwayGeoTests"),TEXT("UnrealEd")})
                if (FModuleManager::Get().IsModuleLoaded(Name)) Passed=false;
            const bool Written=FFileHelper::SaveStringToFile(
                Passed ? FString(TEXT("PASS cooked Z=15 m, mask and runtime modules")) : FString(TEXT("FAIL "))+Error,
                *(FPaths::ProjectSavedDir()/TEXT("RasterCookProbe.txt")));
            FPlatformMisc::RequestExitWithStatus(false,Passed && Written ? 0 : 42,TEXT("RasterCookProbe"));
            return false;
        });
    }
};
IMPLEMENT_PRIMARY_GAME_MODULE(FRasterProbeModule,RailwaySDK,"RailwaySDK");

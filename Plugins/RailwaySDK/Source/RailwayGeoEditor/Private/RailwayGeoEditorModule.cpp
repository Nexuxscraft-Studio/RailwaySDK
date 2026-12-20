#include "Modules/ModuleManager.h"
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

IMPLEMENT_MODULE(FDefaultModuleImpl, RailwayGeoEditor)

#include "GeoUnreal/GeoCoordinateDisplay.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "ScopedTransaction.h"

namespace
{
void ResolveCrs(const TArray<FString>& Args)
{
    if (!GEditor || Args.Num() != 2)
    {
        UE_LOG(LogTemp, Warning, TEXT("Usage: Railway.Geo.ResolveCrs <target Geo path> <confirmed Geo path>"));
        return;
    }
    auto* Target = LoadObject<URailwayGeoDefinition>(nullptr, *Args[0]);
    const auto* Confirmed = LoadObject<URailwayGeoDefinition>(nullptr, *Args[1]);
    TArray<FText> Errors;
    if (!Target || !Confirmed || Target == Confirmed || !Confirmed->bHasGeographicReference ||
        !Confirmed->Validate(Errors))
    {
        UE_LOG(LogTemp, Warning, TEXT("Choose a target and a separate valid geographic reference asset."));
        return;
    }
    FScopedTransaction Transaction(NSLOCTEXT("RailwayGeo", "Resolve", "Resolve route CRS"));
    Target->SetFlags(RF_Transactional);
    if (!Target->ResolveCrs(Confirmed->GeographicCrs, Confirmed->VerticalCrs))
    {
        Transaction.Cancel();
        UE_LOG(LogTemp, Warning, TEXT("Resolution refused. Check origin lock and existing CRS assignments."));
        return;
    }
    Target->PostEditChange();
    UE_LOG(LogTemp, Display, TEXT("Review and explicitly save %s. %s"), *Target->GetPathName(),
        *FGeoCoordinateDisplay::Origin(*Target).ToString());
}

FAutoConsoleCommand ResolveCommand(TEXT("Railway.Geo.ResolveCrs"),
    TEXT("Fill unknown CRS from an explicitly confirmed Geo asset. Does not save."),
    FConsoleCommandWithArgsDelegate::CreateStatic(ResolveCrs));
}

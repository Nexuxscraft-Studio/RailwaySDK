#include "IGeoAssetWriter.h"
#include "RailwayDefinitions.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "UObject/SavePackage.h"

namespace
{
class FGeoAssetWriter final : public IGeoAssetWriter
{
public:
    bool CreateRouteSet(const FString& Folder, const URailwayGeoDefinition& Geo,
        const URailwayTerrainDefinition& Terrain, const URailwayRouteDefinition& Route, FText& Error) override
    {
        Error = FText::FromString(TEXT("Invalid or occupied route package path."));
        if (!IsInGameThread() || !Folder.StartsWith(TEXT("/Game/"))) return false;
        TArray<FString> Names;
        const URailwayDefinition* Templates[] = {&Geo, &Terrain, &Route};
        for (const auto* Template : Templates)
        {
            const FString Name = Folder / Template->DefinitionId.ToString();
            if (Template->DefinitionId.IsNone() || Template->DefinitionId.ToString().Contains(TEXT("/")) || Names.ContainsByPredicate([&](const FString& Other)
                { return Other.Equals(Name, ESearchCase::IgnoreCase); }) ||
                !FPackageName::IsValidLongPackageName(Name) || FindPackage(nullptr,*Name) ||
                FPackageName::DoesPackageExist(Name)) return false;
            Names.Add(Name);
        }

        TArray<URailwayDefinition*> Assets;
        TArray<FString> Staged, Published;
        bool Committed = false;
        ON_SCOPE_EXIT
        {
            if (!Committed)
            {
                for (const FString& File : Staged) IFileManager::Get().Delete(*File);
                for (const FString& File : Published) IFileManager::Get().Delete(*File);
                for (auto* Asset : Assets)
                {
                    auto* Package = Asset->GetOutermost();
                    Package->SetDirtyFlag(false);
                    Asset->ClearFlags(RF_Public | RF_Standalone);
                    Asset->MarkAsGarbage();
                    Package->MarkAsGarbage();
                }
            }
        };
        for (int32 I=0; I<Names.Num(); ++I)
        {
            auto* Package = CreatePackage(*Names[I]);
            auto* Asset = DuplicateObject<URailwayDefinition>(Templates[I], Package, Templates[I]->DefinitionId);
            Asset->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
            Assets.Add(Asset);
        }
        auto* NewGeo = CastChecked<URailwayGeoDefinition>(Assets[0]);
        auto* NewTerrain = CastChecked<URailwayTerrainDefinition>(Assets[1]);
        auto* NewRoute = CastChecked<URailwayRouteDefinition>(Assets[2]);
        NewTerrain->Geo = NewGeo;
        NewRoute->Geo = NewGeo;
        NewRoute->Terrain = NewTerrain;
        TArray<FText> Errors;
        for (const auto* Asset : Assets)
        {
            if (!Asset->Validate(Errors))
            {
                Error = FText::Join(FText::FromString(TEXT("\n")), Errors);
                return false;
            }
        }
        Error = FText::FromString(TEXT("Cannot lock origin or reuse an existing terrain manifest."));
        if (!NewTerrain->RuntimeData.IsNull() || !NewGeo->LockOrigin()) return false;
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_KeepDirty;
        TArray<FString> Targets;
        for (int32 I=0; I<Assets.Num(); ++I)
        {
            const FString Path = FPackageName::LongPackageNameToFilename(Names[I], FPackageName::GetAssetPackageExtension());
            Targets.Add(Path);
            Staged.Add(Path + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp"));
            Error = FText::FromString(TEXT("Failed to stage ") + Names[I]);
            if (!UPackage::SavePackage(Assets[I]->GetOutermost(), Assets[I], *Staged.Last(), Args)) return false;
        }
        for (int32 I=0; I<Assets.Num(); ++I)
        {
            Error = FText::FromString(TEXT("Cannot publish ") + Names[I]);
            if (IFileManager::Get().FileExists(*Targets[I])) return false;
            if (!IFileManager::Get().Move(*Targets[I], *Staged[I], false)) return false;
            Published.Add(Targets[I]);
        }
        Committed = true;
        for (auto* Asset : Assets)
        {
            FAssetRegistryModule::AssetCreated(Asset);
            Asset->GetOutermost()->SetDirtyFlag(false);
        }
        Error = FText::GetEmpty();
        return true;
    }
};
}

IGeoAssetWriter& IGeoAssetWriter::Get()
{
    static FGeoAssetWriter Writer;
    return Writer;
}

#include "GeoLandscapeWriter.h"
#include "Editor.h"
#include "Landscape.h"
#include "LandscapeEditLayer.h"
#include "LandscapeInfo.h"
#include "Materials/MaterialInterface.h"
#include "RHI.h"
#include "Misc/CoreMiscDefines.h"
#include "WorldPartition/Landscape/LandscapeActorDesc.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHelpers.h"

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
#include "LandscapeEditorSubsystem.h"

namespace
{
class FSubsystemLandscapeWriter final : public IRailwayLandscapeWriter
{
	static ULandscapeEditorSubsystem* Subsystem(FString& OutError)
	{
		auto* Result = GEditor ? GEditor->GetEditorSubsystem<ULandscapeEditorSubsystem>() : nullptr;
		if (!Result) OutError = TEXT("Landscape editor subsystem unavailable");
		return Result;
	}

	static bool EditorLandscape(const ALandscape& Landscape, FString& OutError)
	{
		const UWorld* World = Landscape.GetWorld();
		if (!IsValid(&Landscape) || !World || World->WorldType != EWorldType::Editor || !Landscape.GetLandscapeInfo())
		{
			OutError = TEXT("Landscape is not registered in the editor world");
			return false;
		}
		if ((Landscape.GetActorQuat().GetAxisZ() - FVector::UpVector).Size() > 1.e-9 || Landscape.GetActorScale3D().Z == 0)
		{
			OutError = TEXT("Landscape data APIs refuse tilted landscapes or zero Z scale");
			return false;
		}
		return true;
	}

	static int32 LayerIndex(const ALandscape& Landscape, FName Layer)
	{
		return Landscape.GetLayerIndex(Layer);
	}

public:
	ALandscape* Create(UWorld& World, const FVector& CentreCm, const FRotator& Rotation, const FVector& Scale,
		FIntPoint ComponentCount, int32 SectionsPerComponent, int32 QuadsPerSection, UMaterialInterface* Material,
		int32 WorldPartitionGridSize, FString& OutError) override
	{
		auto* Editor = Subsystem(OutError);
		if (!Editor) return nullptr;
		if (World.WorldType != EWorldType::Editor || &World != GEditor->GetEditorWorldContext().World())
		{
			OutError = TEXT("Landscapes are only created in the current editor world");
			return nullptr;
		}
		if (!World.GetCurrentLevel() || !World.GetCurrentLevel()->bIsVisible)
		{
			OutError = TEXT("The current level is not visible");
			return nullptr;
		}
		if (!CentreCm.ContainsNaN() && FMath::IsNearlyZero(Rotation.Pitch) && FMath::IsNearlyZero(Rotation.Roll) && Scale.GetMin() > 0)
		{
			if (ALandscape* Landscape = Editor->CreateLandscape(CentreCm, Rotation, Scale, ComponentCount,
				SectionsPerComponent, QuadsPerSection, Material, WorldPartitionGridSize))
			{
				// The engine adds this layer to each proxy when it is loaded, but not to a new Landscape. Without it here, proxies that are
				// loaded again in the same session differ from their Landscape and the editor asks to save them.
				const FName Visibility = ALandscapeProxy::VisibilityLayer ? ALandscapeProxy::VisibilityLayer->GetLayerName() : FName();
				if (const ULandscapeInfo* Info = Landscape->GetLandscapeInfo(); Info && !Visibility.IsNone())
					Info->ForEachLandscapeProxy([Visibility](ALandscapeProxy* Proxy)
					{
						if (Proxy && !Proxy->HasTargetLayer(Visibility)) Proxy->AddTargetLayer(Visibility, FLandscapeTargetLayerSettings(), false);
						return true;
					});
				return Landscape;
			}
		}
		OutError = TEXT("CreateLandscape refused the layout, placement or World Partition settings (see log)");
		return nullptr;
	}

	bool Delete(ALandscape& Landscape, FString& OutError) override
	{
		auto* Editor = Subsystem(OutError);
		if (!Editor || !EditorLandscape(Landscape, OutError)) return false;
		if (!IsFullyLoaded(Landscape))
		{
			OutError = TEXT("Cannot delete a partially loaded World Partition landscape");
			return false;
		}
		Editor->DeleteLandscape(&Landscape);
		if (IsValid(&Landscape) && !Landscape.IsActorBeingDestroyed())
		{
			OutError = TEXT("DeleteLandscape left the landscape in place");
			return false;
		}
		return true;
	}

	FIntPoint Resolution(ALandscape& Landscape) override
	{
		FString Ignored;
		auto* Editor = Subsystem(Ignored);
		return Editor && EditorLandscape(Landscape, Ignored) ? Editor->GetLandscapeResolution(&Landscape) : FIntPoint::ZeroValue;
	}

	bool IsFullyLoaded(ALandscape& Landscape) override
	{
		ULandscapeInfo* Info = Landscape.GetLandscapeInfo();
		FIntRect Extent;
		if (!Info || !Info->GetLandscapeExtent(Extent)) return false;
		UWorldPartition* Partition = Landscape.GetWorld() ? Landscape.GetWorld()->GetWorldPartition() : nullptr;
		if (!Partition) return true;
		// Same rule as ULandscapeInfo::ForEachUnloadedProxyDesc, which is not exported. HasUnloadedComponentsInRegion
		// is not enough: an unloaded proxy object lives until garbage collection and still counts as loaded there.
		bool bComplete = true;
		FWorldPartitionHelpers::ForEachActorDescInstance<ALandscapeProxy>(Partition, [&](const FWorldPartitionActorDescInstance* Instance)
		{
			if (static_cast<const FLandscapeActorDesc*>(Instance->GetActorDesc())->GridGuid != Landscape.GetOriginalLandscapeGuid()) return true;
			const auto* Proxy = Cast<ALandscapeProxy>(Instance->GetActor());
			// A proxy deleted by hand stays in the descriptors until it is saved; it is not missing.
			bComplete = Proxy && (!IsValidChecked(Proxy) || Proxy->bIsRegisteredWithLandscapeInfo);
			return bComplete;
		});
		return bComplete;
	}

	TArray<FName> LayerNames(const ALandscape& Landscape) override
	{
		TArray<FName> Names;
		for (const ULandscapeEditLayerBase* Layer : Landscape.GetEditLayers())
		{
			Names.Add(Layer ? Layer->GetLayerName() : NAME_None);
		}
		return Names;
	}

	bool EnsureLayers(ALandscape& Landscape, const TArray<FName>& Names, FString& OutError) override
	{
		if (!EditorLandscape(Landscape, OutError) || Names.IsEmpty()) return false;
		TArray<FName> Current = LayerNames(Landscape);
		if (Current.IsEmpty())
		{
			OutError = TEXT("Landscape has no edit layers");
			return false;
		}
		if (Current[0] != Names[0])
		{
			if (Current.Contains(Names[0]))
			{
				OutError = FString::Printf(TEXT("Edit layer %s is not the bottom layer"), *Names[0].ToString());
				return false;
			}
			Landscape.GetEditLayer(0)->SetLayerName(Names[0], true);
		}
		for (int32 K = 1; K < Names.Num(); ++K)
		{
			Current = LayerNames(Landscape);
			if (Current.IsValidIndex(K) && Current[K] == Names[K]) continue;
			if (Current.Contains(Names[K]))
			{
				OutError = FString::Printf(TEXT("Edit layer %s is out of the required order"), *Names[K].ToString());
				return false;
			}
			const int32 Created = Landscape.CreateLayer(Names[K]);
			if (Created == INDEX_NONE || (Created != K && !Landscape.ReorderLayer(Created, K)))
			{
				OutError = FString::Printf(TEXT("Cannot create edit layer %s"), *Names[K].ToString());
				return false;
			}
		}
		Current = LayerNames(Landscape);
		for (int32 K = 0; K < Names.Num(); ++K)
		{
			if (!Current.IsValidIndex(K) || Current[K] != Names[K])
			{
				OutError = TEXT("Edit layer order verification failed");
				return false;
			}
		}
		return true;
	}

	bool SetLocked(ALandscape& Landscape, FName Layer, bool bLocked, FString& OutError) override
	{
		const int32 Index = LayerIndex(Landscape, Layer);
		ULandscapeEditLayerBase* Edit = Index == INDEX_NONE ? nullptr : Landscape.GetEditLayer(Index);
		if (!Edit)
		{
			OutError = FString::Printf(TEXT("Missing edit layer %s"), *Layer.ToString());
			return false;
		}
		Edit->SetLocked(bLocked, true);
		return Edit->IsLocked() == bLocked;
	}

	bool IsLocked(const ALandscape& Landscape, FName Layer) override
	{
		const int32 Index = LayerIndex(Landscape, Layer);
		const ULandscapeEditLayerBase* Edit = Index == INDEX_NONE ? nullptr : Landscape.GetEditLayerConst(Index);
		return Edit && Edit->IsLocked();
	}

	bool SetSeamGroup(ALandscape& Landscape, uint32 Key, FString& OutError) override
	{
		if (!EditorLandscape(Landscape, OutError)) return false;
		if (Landscape.GetLODGroupKey() != Key)
		{
			Landscape.Modify();
			Landscape.SetLODGroupKey(Key);
			Landscape.MarkPackageDirty();
		}
		return Landscape.GetLODGroupKey() == Key;
	}

	uint32 SeamGroup(ALandscape& Landscape) override
	{
		return Landscape.GetLODGroupKey();
	}

	void FinishLayers(ALandscape& Landscape) override
	{
		// Edit layers merge on the GPU; without it the engine keeps the update pending.
		if (!FApp::CanEverRender() || IsRunningCommandlet()) return;
		Landscape.ForceLayersFullUpdate();
		// Starts the task that the engine completes while saving. Otherwise it reports the saved proxies as out of date.
		if (const ULandscapeInfo* Info = Landscape.GetLandscapeInfo())
			Info->ForEachLandscapeProxy([](ALandscapeProxy* Proxy) { if (Proxy) Proxy->BuildPhysicalMaterial(); return true; });
	}

	bool Write(ALandscape& Landscape, FName Layer, const TArray<double>& HeightsCm, FString& OutError) override
	{
		auto* Editor = Subsystem(OutError);
		if (!Editor || !EditorLandscape(Landscape, OutError)) return false;
		if (LayerIndex(Landscape, Layer) == INDEX_NONE || IsLocked(Landscape, Layer))
		{
			OutError = FString::Printf(TEXT("Edit layer %s is missing or locked"), *Layer.ToString());
			return false;
		}
		if (!IsFullyLoaded(Landscape))
		{
			OutError = TEXT("World Partition landscape has unloaded streaming proxies");
			return false;
		}
		const FIntPoint Size = Editor->GetLandscapeResolution(&Landscape);
		if (int64(Size.X) * Size.Y != HeightsCm.Num())
		{
			OutError = FString::Printf(TEXT("Expected %d x %d heights, got %d"), Size.X, Size.Y, HeightsCm.Num());
			return false;
		}
		for (const double H : HeightsCm)
		{
			if (!FMath::IsFinite(H))
			{
				OutError = TEXT("Nonfinite height");
				return false;
			}
		}
		Editor->SetHeightmapData(&Landscape, Layer, HeightsCm);
		return true;
	}

	bool Read(ALandscape& Landscape, FName Layer, TArray<double>& OutHeightsCm, FString& OutError) override
	{
		auto* Editor = Subsystem(OutError);
		if (!Editor || !EditorLandscape(Landscape, OutError)) return false;
		if (Layer.IsNone() && (IsRunningCommandlet() || !FApp::CanEverRender()))
		{
			OutError = TEXT("Merged landscape heights need a rendering editor");
			return false;
		}
		if (!Layer.IsNone() && LayerIndex(Landscape, Layer) == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("Missing edit layer %s"), *Layer.ToString());
			return false;
		}
		if (!IsFullyLoaded(Landscape))
		{
			OutError = TEXT("World Partition landscape has unloaded streaming proxies");
			return false;
		}
		const FIntPoint Size = Editor->GetLandscapeResolution(&Landscape);
		OutHeightsCm = Editor->GetHeightmapData(&Landscape, Layer);
		if (int64(Size.X) * Size.Y != OutHeightsCm.Num())
		{
			OutError = TEXT("Landscape read returned an unexpected number of heights");
			return false;
		}
		return true;
	}
};
}

IRailwayLandscapeWriter& IRailwayLandscapeWriter::Get()
{
	static FSubsystemLandscapeWriter Writer;
	return Writer;
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "RenderGeometry/Placement.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "RenderUnreal/RailwayRenderingModule.h"
#include "RenderUnreal/RailwayRenderMeshBuilder.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "RailwayVisualCompiler.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "StaticMeshResources.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
const FName RailwayGeneratedTag(TEXT("RailwayGenerated"));
}

URailwayTrackRenderComponent::URailwayTrackRenderComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	bTickInEditor = true;
	SetMobility(EComponentMobility::Static);
}

void URailwayTrackRenderComponent::Reconcile(bool bClear)
{
#if WITH_EDITOR
	TGuardValue<ITransaction*> Guard(GUndo, nullptr);
#endif
	if (bClear)
	{
		for (UStaticMeshComponent* Part : ChunkMeshComponents)
		{
			if (IsValid(Part)) Part->DestroyComponent();
		}
		ChunkMeshComponents.Reset();
		for (UStaticMeshComponent* Part : InstanceComponents)
			if (IsValid(Part)) Part->DestroyComponent();
		InstanceComponents.Reset();
		InstanceChunkIndices.Reset();
		Chunks.Reset();
	}
	// Undo can restore attachment references independently of non-transactional caches.
	TArray<USceneComponent*> Children;
	GetChildrenComponents(false, Children);
	for (USceneComponent* Child : Children)
	{
		if (IsValid(Child) && Child->ComponentHasTag(RailwayGeneratedTag) &&
			!InstanceComponents.ContainsByPredicate([Child](UStaticMeshComponent* Part) { return Child == Part; }) &&
			!ChunkMeshComponents.ContainsByPredicate([Child](UStaticMeshComponent* Part) { return Child == Part; }))
		{
			Child->DestroyComponent();
		}
	}
}

#if WITH_EDITOR
void URailwayTrackRenderComponent::WatchDefinitions(URailwayTrackVisualDefinition* Definition)
{
	Watched.Reset();
	bDefinitionChanged = false;
	if (!Definition) return;
	Watched.Add(Definition);
	auto Watch = [this](const auto& Ref) { if (auto* Object = Ref.Get()) Watched.Add(Object); };
	Watch(Definition->RailMesh);
	Watch(Definition->RailProfile);
	Watch(Definition->Sleeper);
	Watch(Definition->Trackbed);
	for (const auto& Clip : Definition->Fasteners) Watch(Clip);
	if (!PropertyHandle.IsValid())
	{
		PropertyHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddWeakLambda(this,
			[this](UObject* Object, FPropertyChangedEvent&) { bDefinitionChanged |= Watched.Contains(Object); });
		TransactionHandle = FCoreUObjectDelegates::OnObjectTransacted.AddWeakLambda(this,
			[this](UObject* Object, const FTransactionObjectEvent&) { bDefinitionChanged |= Watched.Contains(Object); });
	}
}
#endif

void URailwayTrackRenderComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
#if WITH_EDITOR
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyHandle);
	FCoreUObjectDelegates::OnObjectTransacted.Remove(TransactionHandle);
#endif
	if (!bDestroyingHierarchy && !IsTemplate()) Reconcile(true);
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

int32 URailwayTrackRenderComponent::FindChunkForComponent(const UPrimitiveComponent* Component) const
{
	const int32 Index = InstanceComponents.IndexOfByPredicate([Component](UStaticMeshComponent* Part) { return Part == Component; });
	if (Index != INDEX_NONE) return InstanceChunkIndices[Index];
	return ChunkMeshComponents.IndexOfByPredicate([Component](UStaticMeshComponent* Part) { return Part == Component; });
}

void URailwayTrackRenderComponent::SetAlignment(std::shared_ptr<const Railway::Track::FTrackAlignment> Alignment,
	const FRailwayAlignmentData* SourceData)
{
	check(IsInGameThread());
	if (Alignment && Input == Alignment && Source.IsSet() == (SourceData != nullptr) &&
		(!SourceData || FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Source.GetValue(), SourceData, 0))) return;
	Input = MoveTemp(Alignment);
	Source.Reset();
	if (SourceData) Source.Emplace(*SourceData);
	Report.Issues.clear();
	LastError.Reset();
	RenderState = ERailwayRenderState::Empty;
	if (!Input) Reconcile(true);
}

void URailwayTrackRenderComponent::Fail(const FString& Message)
{
	using namespace Railway::Rendering;
	Reconcile(true);
	RenderState = ERailwayRenderState::Error;
	LastError = Message;
	if (!Report.HasErrors())
	{
		Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::InvalidSettings, 0, 0, 0, TCHAR_TO_UTF8(*Message)});
	}
	UE_LOG(LogRailwayRendering, Warning, TEXT("%s"), *Message);
}

void URailwayTrackRenderComponent::SetInputError(const FString& Message)
{
	SetAlignment(nullptr, nullptr);
	Fail(Message);
}

void URailwayTrackRenderComponent::RequestRebuild(ERailwayRebuildMode,
	const Railway::Rendering::FCompiledTrackVisual* Compiled, const Railway::Rendering::FRenderReport* Diagnostics,
	const FRailwayResolvedVisualAssets* Assets)
{
	using namespace Railway::Rendering;
	check(IsInGameThread());
	if (IsRunningCommandlet() || IsTemplate() || RenderState == ERailwayRenderState::Building) return;
#if WITH_EDITOR
	TGuardValue<ITransaction*> Guard(GUndo, nullptr);
#endif
	Reconcile(false);
	const FRailwayPreviewSampling Settings = bUseSettingsOverride ? SettingsOverride : FRailwayPreviewSampling{};
	if (!Input || !GetOwner() || !IsRegistered() || !Railway::Track::Unreal::IsValidRouteToWorld(GetComponentTransform()))
	{
		Report.Issues.clear();
		Fail(TEXT("Rails require an alignment and a registered component with unit scale."));
		return;
	}
	if (RenderState == ERailwayRenderState::Ready && !Compiled && !bBuiltWithVisual && BuiltSettings == Settings &&
		!ChunkMeshComponents.IsEmpty() && !ChunkMeshComponents.ContainsByPredicate([this](UStaticMeshComponent* Part)
		{
			return !IsValid(Part) || Part->GetAttachParent() != this || !Part->IsRegistered() || !IsValid(Part->GetStaticMesh());
		}))
	{
		for (UStaticMeshComponent* Part : ChunkMeshComponents) Part->SetVisibility(bShowRails);
		return;
	}

	RenderState = ERailwayRenderState::Building;
	Report.Issues.clear();
	LastError.Reset();
	FCompiledTrackVisual Visual;
	if (Compiled) Visual = *Compiled;
	if (Source)
	{
		Visual.Gauge = {Source->GaugeMeters, Source->GaugeMeasurementDepthMeters, Source->CantReferenceWidthMeters};
	}
	if (Visual.Sleepers && SleeperSpacingOverrideMeters != 0)
		Visual.Sleepers->Spacing = SleeperSpacingOverrideMeters;
	Visual.Settings.PositionScale = 100;
	Visual.Settings.Lods[0] = {Settings.ChordError, FMath::DegreesToRadians(Settings.FrameAngle),
		Settings.MaxSpacing, Settings.MinSpacing, Settings.MaxDepth};
	std::vector<FChunkRange> Ranges;
	if (PartitionVisualAlignment(*Input, Visual, Ranges, Report) != ERenderStatus::Ok || Ranges.empty())
	{
		Fail(TEXT("Cannot partition alignment into rail chunks."));
		return;
	}
	Reconcile(true);
#if !UE_BUILD_SHIPPING
	SamplerCuts = {};
#endif
	++GenerationId;
	for (const FChunkRange& Range : Ranges)
	{
		FRenderMeshBuffers Buffers;
		FSamplingStats Stats;
		auto SkipChunk = [&](const FString& Reason)
		{
			if (LastError.IsEmpty()) LastError = FString::Printf(TEXT("Chunk %d at %.3f m: %s"),
				Range.Index, Range.S0.Value, *Reason);
			Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::InvalidSettings,
				Range.S0.Value, 0, 0, TCHAR_TO_UTF8(*Reason)});
		};
		FRenderReport Local;
		// Retain a hidden rail mesh when both are off so instance batches keep their chunk.
		const bool bDrawBed = bShowTrackbed && Visual.Trackbed.has_value();
		FChunkMeshRequest Request{&Range, 0, bShowRails || !bDrawBed, bDrawBed};
#if !UE_BUILD_SHIPPING
		std::vector<Railway::Track::FStation> Cuts;
		if (bCollectSamplerCuts) Request.DebugSamplerCuts = &Cuts;
#endif
		const auto Status = BuildChunkMesh(*Input, Visual, Request, Buffers, Stats, Local);
#if !UE_BUILD_SHIPPING
		if (Status == ERenderStatus::Ok) SamplerCuts.insert(SamplerCuts.end(), Cuts.begin(), Cuts.end());
#endif
		Report.Issues.insert(Report.Issues.end(), Local.Issues.begin(), Local.Issues.end());
		if (Status != ERenderStatus::Ok)
		{
			if (!Local.HasErrors()) SkipChunk(TEXT("Rail generation failed."));
			for (const auto& Issue : Local.Issues)
			{
				if (Issue.Severity != ERenderIssueSeverity::Error || !LastError.IsEmpty()) continue;
				LastError = FString::Printf(TEXT("Chunk %d: %s at %.3f m (value %g, limit %g)."),
					Range.Index, UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit);
			}
			continue;
		}

		[[maybe_unused]] const double FinalizeStart = FPlatformTime::Seconds();
		FMeshDescription Description;
		TArray<FText> Errors;
		if (!Railway::Rendering::Unreal::ToMeshDescription(Buffers, Description, Errors))
		{
			SkipChunk(Errors[0].ToString());
			continue;
		}
		int32 SlotCount = 1;
		TArray<const FMeshDescription*> Lods{&Description};
		TArray<FMeshDescription> Coarser;
		const int32 Count = int32(Visual.Settings.Lods.size());
		if (Count > MAX_STATIC_MESH_LODS)
		{
			SkipChunk(TEXT("Too many static mesh LODs"));
			continue;
		}
		Coarser.SetNum(Count - 1);
		Request.DebugSamplerCuts = nullptr;
		for (int32 Level = 1; Level < Count; ++Level)
		{
			Request.Lod = Level;
			FRenderMeshBuffers Reduced;
			FSamplingStats ReducedStats;
			FRenderReport ReducedReport;
			const auto ReducedStatus = BuildChunkMesh(*Input, Visual, Request, Reduced, ReducedStats, ReducedReport);
			Report.Issues.insert(Report.Issues.end(), ReducedReport.Issues.begin(), ReducedReport.Issues.end());
			if (ReducedStatus != ERenderStatus::Ok ||
				!Railway::Rendering::Unreal::ToMeshDescription(Reduced, Coarser[Level - 1], Errors))
			{
				SkipChunk(FString::Printf(TEXT("LOD %d generation failed"), Level));
				break;
			}
			for (const auto& Section : Reduced.Sections)
				SlotCount = FMath::Max(SlotCount, int32(Section.MaterialSlot) + 1);
			Lods.Add(&Coarser[Level - 1]);
		}
		if (Lods.Num() != Count) continue;
		for (const auto& Section : Buffers.Sections)
			SlotCount = FMath::Max(SlotCount, int32(Section.MaterialSlot) + 1);
		TArray<UMaterialInterface*> Materials;
		Materials.Init(UMaterial::GetDefaultMaterial(MD_Surface), SlotCount);
		if (Assets)
		{
			for (int32 Slot = 0; Slot < SlotCount && Assets->Materials.IsValidIndex(Slot); ++Slot)
				if (Assets->Materials[Slot]) Materials[Slot] = Assets->Materials[Slot].Get();
		}
		UStaticMesh* Mesh = Railway::Rendering::Unreal::BuildTransientStaticMesh(GetTransientPackage(), Lods, Materials, Settings, Errors);
		if (!Mesh)
		{
			SkipChunk(Errors[0].ToString());
			continue;
		}

		if (Assets && Assets->LodScreenSizes.Num() == Count)
			for (int32 Level = 0; Level < Count; ++Level)
				Mesh->GetRenderData()->ScreenSize[Level].Default = Assets->LodScreenSizes[Level];

		auto* Part = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None,
			RF_Transient | RF_DuplicateTransient | RF_TextExportTransient);
		Part->ClearFlags(RF_Transactional);
		Part->ComponentTags.Add(RailwayGeneratedTag);
		Part->ComponentTags.Add(FName(*FString::Printf(TEXT("RailwayGeneration_%llu"), GenerationId)));
		Part->SetupAttachment(this);
		Part->SetMobility(GetMobility());
		Part->SetCanEverAffectNavigation(false);
		Part->bEnableAutoLODGeneration = false;
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetRelativeLocation(Railway::Track::Unreal::ToUnrealPosition(Buffers.Origin));
		Part->SetStaticMesh(Mesh);
		Part->SetVisibility(bShowRails || bDrawBed);
		Part->RegisterComponent();
		if (!Part->IsRegistered())
		{
			Part->DestroyComponent();
			SkipChunk(TEXT("Failed to register generated rail mesh component."));
			continue;
		}
		ChunkMeshComponents.Add(Part);
		Chunks.Add(Range);
		if (!Visual.Sleepers || (!bShowSleepers && !bShowFasteners)) continue;

		[[maybe_unused]] const int32 FirstBatch = InstanceComponents.Num();
		[[maybe_unused]] const double PlacementStart = FPlatformTime::Seconds();
		std::vector<FRenderInstance> Sleepers, Clips;
		if (PlaceSleepers(*Input, Visual, Range, Sleepers, Report) != ERenderStatus::Ok ||
			(bShowFasteners && PlaceFasteners(Visual, Sleepers, Clips, Report) != ERenderStatus::Ok))
		{
			SkipChunk(TEXT("Invalid sleeper or fastener placement."));
			continue;
		}

		[[maybe_unused]] const double PlacementEnd = FPlatformTime::Seconds();
		// Each layer has independent visibility and one material policy. Resolve slot aliases
		// before batching so duplicate variants share a component.
		auto AddLayer = [&](const std::vector<FRenderInstance>& Items, bool bSleeper)
		{
			if (Items.empty()) return true;
			if (!Assets) return false;
			TMap<uint32, const FInstanceAssetDesc*> Slots;
			if (bSleeper)
			{
				for (const auto& Variant : Visual.Sleepers->Variants) Slots.Add(Variant.AssetSlot, &Variant);
			}
			else
			{
				for (const auto& Clip : Visual.Fasteners) Slots.Add(Clip.Asset.AssetSlot, &Clip.Asset);
			}

			TMap<TPair<UStaticMesh*, int32>, TArray<FTransform>> Groups;
			for (const auto& Item : Items)
			{
				const auto* Slot = Slots.Find(Item.AssetSlot);
				if (!Slot || !Assets->Meshes.IsValidIndex(int32(Item.AssetSlot))) return false;
				UStaticMesh* SourceMesh = Assets->Meshes[Item.AssetSlot];
				if (!IsValid(SourceMesh)) return false;
				const auto& Q = (*Slot)->AssetToTrack;
				const auto& A = (*Slot)->AnchorOffset;
				const FQuat Rotation = Railway::Track::Unreal::ToUnrealRotation(Item.Basis) * FQuat(Q[0], Q[1], Q[2], Q[3]);
				const FVector Location = Railway::Track::Unreal::ToUnrealPosition(Item.Position) -
					Part->GetRelativeLocation() - Rotation.RotateVector(FVector(A[0], A[1], A[2]) * 100.);
				const int32 Policy = !bSleeper && Assets->FastenerOverrides.Contains(Item.AssetSlot)
					? int32(Item.AssetSlot) : INDEX_NONE;
				Groups.FindOrAdd(TPair<UStaticMesh*, int32>(SourceMesh, Policy)).Emplace(Rotation, Location);
			}
			for (auto& Group : Groups)
			{
				constexpr int32 MaxBatch = 20000;
				if (Group.Value.Num() > MaxBatch)
				{
					Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::InstanceBudgetExceeded,
						Range.S0.Value, double(Group.Value.Num()), double(MaxBatch), "Resolved instance group"});
					return false;
				}
			}
			for (auto& Group : Groups)
			{
				auto* Batch = NewObject<UInstancedStaticMeshComponent>(GetOwner(),
					bUseHISM ? UHierarchicalInstancedStaticMeshComponent::StaticClass() : UInstancedStaticMeshComponent::StaticClass(),
					NAME_None, RF_Transient | RF_DuplicateTransient | RF_TextExportTransient);
				Batch->ClearFlags(RF_Transactional);
				Batch->ComponentTags.Add(RailwayGeneratedTag);
				Batch->ComponentTags.Add(bSleeper ? FName(TEXT("RailwaySleeper")) : FName(TEXT("RailwayFastener")));
				Batch->SetupAttachment(this);
				Batch->SetMobility(GetMobility());
				Batch->SetCanEverAffectNavigation(false);
				Batch->bEnableAutoLODGeneration = false;
				Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Batch->SetGenerateOverlapEvents(false);
				Batch->SetRelativeLocation(Part->GetRelativeLocation());
				Batch->SetStaticMesh(Group.Key.Key);
				if (Group.Key.Value != INDEX_NONE)
				{
					for (const auto& Override : Assets->FastenerOverrides.FindChecked(Group.Key.Value))
						Batch->SetMaterial(Override.Key, Assets->Materials[Override.Value].Get());
				}
				if (bSleeper && Assets->Materials.IsValidIndex(Assets->SleeperMaterialIndex) && Assets->Materials[Assets->SleeperMaterialIndex])
				{
					for (int32 Slot = 0; Slot < Group.Key.Key->GetStaticMaterials().Num(); ++Slot)
						Batch->SetMaterial(Slot, Assets->Materials[Assets->SleeperMaterialIndex]);
				}
				const int32 Count = Group.Value.Num();
				Batch->AddInstances(Group.Value, false, false, false);
				Batch->RegisterComponent();
				if (!Batch->IsRegistered() || Batch->GetInstanceCount() != Count)
				{
					Batch->DestroyComponent();
					return false;
				}
				InstanceComponents.Add(Batch);
				InstanceChunkIndices.Add(Chunks.Num() - 1);
			}
			return true;
		};
		if ((bShowSleepers && !AddLayer(Sleepers, true)) || (bShowFasteners && !AddLayer(Clips, false)))
		{
			while (InstanceComponents.Num() > FirstBatch)
			{
				InstanceComponents.Pop()->DestroyComponent();
				InstanceChunkIndices.Pop();
			}
			SkipChunk(TEXT("Instance budget, mesh resolution or component registration failed."));
			continue;
		}
#if !UE_BUILD_SHIPPING
		if (FParse::Param(FCommandLine::Get(), TEXT("RailwayInstances")))
		{
			const double FinalizeEnd = FPlatformTime::Seconds();
			int32 NaniteBatches = 0;
			uint64 ResourceBytes = 0;
			for (int32 I = FirstBatch; I < InstanceComponents.Num(); ++I)
			{
				auto* Batch = InstanceComponents[I].Get();
				ResourceBytes += Batch->GetResourceSizeBytes(EResourceSizeMode::Exclusive);
				NaniteBatches += Batch->GetStaticMesh()->HasValidNaniteData() ? 1 : 0;
			}
			UE_LOG(LogRailwayRendering, Display,
				TEXT("RailwayInstances %s chunk=%d sleepers=%d fasteners=%d components=%d naniteData=%d placementMs=%.6f finalizeMs=%.6f componentResourceBytes=%llu"),
				bUseHISM ? TEXT("HISM") : TEXT("ISM"), Range.Index, bShowSleepers ? int32(Sleepers.size()) : 0,
				int32(Clips.size()), InstanceComponents.Num() - FirstBatch, NaniteBatches, (PlacementEnd - PlacementStart) * 1000.,
				((PlacementStart - FinalizeStart) + (FinalizeEnd - PlacementEnd)) * 1000., ResourceBytes);
		}
#endif
	}
	if (Diagnostics)
		Report.Issues.insert(Report.Issues.end(), Diagnostics->Issues.begin(), Diagnostics->Issues.end());
	bBuiltWithVisual = Compiled != nullptr;
	BuiltSettings = Settings;
	RenderState = Report.HasErrors() ? ERailwayRenderState::Error : ERailwayRenderState::Ready;
	if (Report.HasErrors() && LastError.IsEmpty())
	{
		for (const auto& Issue : Report.Issues)
			if (Issue.Severity == ERenderIssueSeverity::Error)
			{
				LastError = Issue.Code == ERenderIssueCode::RailWidthMismatch ?
					FString(TEXT("RailWidthMismatch: rail centres differ from cant reference width. Check e and gauge.")) :
					FString::Printf(TEXT("%s at %.3f m (value %g, limit %g)."),
						UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit);
				break;
			}
	}
}

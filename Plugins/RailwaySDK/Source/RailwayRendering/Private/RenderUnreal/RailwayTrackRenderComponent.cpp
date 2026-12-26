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
#include "PhysicsEngine/BodySetup.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderGeometry/RenderHash.h"
#include "RenderUnreal/RailwayStreamingStats.h"
#include "Tasks/Task.h"
#include "Engine/World.h"

namespace
{
const FName RailwayGeneratedTag(TEXT("RailwayGenerated"));
}

// Each task owns its mesh descriptions. No UObject is captured or resolved here.
struct FRailwayChunkJob
{
	Railway::Rendering::FChunkRange Range;
	Railway::Rendering::FCompiledTrackVisualPtr Visual;
	std::shared_ptr<const Railway::Track::FTrackAlignment> Track;
	uint64 Generation = 0;
	bool Rails = false, Bed = false, Instances = false, Fasteners = false, Collect = false, Success = false;
	std::atomic<bool> Cancel{false};
	double Submitted = 0, QueueMs = 0, WorkerMs = 0, PlacementMs = 0;
	std::vector<Railway::Rendering::FRenderMeshBuffers> Levels;
	std::vector<Railway::Track::FStation> Cuts;
	std::vector<Railway::Rendering::FRenderInstance> Sleepers, Clips;
	Railway::Rendering::FRenderReport Local;

	TArray<FMeshDescription> Descriptions;
	TArray<FText> ConversionErrors;

	void Run()
	{
		using namespace Railway::Rendering;
		const double Start = FPlatformTime::Seconds();
		QueueMs = (Start - Submitted) * 1000;
		Levels.resize(Visual->Settings.Lods.size());
		Descriptions.SetNum(int32(Levels.size()));
		for (int32 L = 0; L < int32(Levels.size()); ++L)
		{
			FSamplingStats Stats;
			FChunkMeshRequest Request{&Range, L, Rails, Bed, Collect && !L ? &Cuts : nullptr};
			FRenderReport Issues;
			const auto Status = BuildChunkMesh(*Track, *Visual, Request, Levels[L], Stats, Issues, &Cancel);
			Local.Issues.insert(Local.Issues.end(), Issues.Issues.begin(), Issues.Issues.end());
			if (Cancel || Status != ERenderStatus::Ok) return;
			if (!Railway::Rendering::Unreal::ToMeshDescription(Levels[L], Descriptions[L], ConversionErrors)) return;
		}
		const double Placement = FPlatformTime::Seconds();
		if (Instances && (PlaceSleepers(*Track, *Visual, Range, Sleepers, Local) != ERenderStatus::Ok ||
			(Fasteners && PlaceFasteners(*Visual, Sleepers, Clips, Local) != ERenderStatus::Ok))) return;
		const double Finish = FPlatformTime::Seconds();
		PlacementMs = (Finish - Placement) * 1000;
		WorkerMs = (Finish - Start) * 1000;
		Success = true;
	}
};

struct FRailwayStreamState
{
	struct FPending
	{
		std::shared_ptr<FRailwayChunkJob> Job;
		UE::Tasks::FTask Task;
		// Only the game thread sees partially built meshes, never a worker.
		TStrongObjectPtr<UStaticMesh> Mesh;
		int32 NextLod = 0;
	};
	struct FSlot
	{
		uint64 Hash = 0;
		FBox Bounds{ForceInit};
		bool Wanted = false, Dirty = true, Failed = false, Previewed = false;
		uint32 Vertices = 0, Triangles = 0, Instances = 0;
		Railway::Rendering::FRenderReport Issues;
		FString Error;
		std::vector<Railway::Track::FStation> Cuts;
	};
	TArray<FSlot> Slots;
	TArray<FPending> Pending;
	Railway::Rendering::FCompiledTrackVisualPtr Visual;
	std::shared_ptr<const Railway::Track::FTrackAlignment> Committed;
	FRailwayPreviewOptions Preview;
	TArray<FRailwayStationRange> Highlights;
	uint32 Cancelled = 0, Stale = 0, Regenerated = 0;
	uint8 Flags = 0;
	Railway::Rendering::FRenderReport BaseReport;
	bool Rebuilding = false;

	void Abort(int32 Index = INDEX_NONE)
	{
		for (auto& P : Pending)
			if ((Index == INDEX_NONE || Index == P.Job->Range.Index) && !P.Job->Cancel.exchange(true)) ++Cancelled;
	}
	~FRailwayStreamState()
	{
		Abort();
		for (auto& P : Pending) P.Task.Wait();
	}
};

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
		Stream.reset();
		HighlightMaterial = nullptr;
		ResolvedAssets = {};
		PreviewMaterial = nullptr;
		for (UStaticMeshComponent* Part : ChunkMeshComponents)
		{
			if (IsValid(Part)) Part->DestroyComponent();
		}
		ChunkMeshComponents.Reset();
		for (UStaticMeshComponent* Part : InstanceComponents)
			if (IsValid(Part)) Part->DestroyComponent();
		InstanceComponents.Reset();
		InstanceChunkIndices.Reset();
		InstancePolicies.Reset();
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
	PropertyHandle.Reset(); // undo brings the component back, which has to watch again
	TransactionHandle.Reset();
#endif
	Stream.reset();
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
	if (Stream) { Stream->Abort(); Stream->Committed.reset(); }
	PreviewMaterial = nullptr;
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
	if (IsRunningCommandlet() || IsTemplate() || (Stream && Stream->Rebuilding)) return;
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
	if (!Stream) Stream = std::make_shared<FRailwayStreamState>();
	auto& State = *Stream;
	State.Abort();
	State.Regenerated = 0;
	const int32 N = int32(Ranges.size());
	for (int32 I = N; I < Chunks.Num(); ++I) ReleaseChunk(I);
	ChunkMeshComponents.SetNum(N);
	State.Slots.SetNum(N);
	Chunks.Reset(N);
	const uint8 Flags = int32(bShowRails) | (bShowTrackbed << 1) | (bShowSleepers << 2) |
		(bShowFasteners << 3) | (bUseHISM << 4)
#if !UE_BUILD_SHIPPING
		| (bCollectSamplerCuts << 5)
#endif
		;
	const FRailwayResolvedVisualAssets Empty;
	const auto& NewAssets = Assets ? *Assets : Empty;
	const bool CommonChange = !State.Visual || Flags != State.Flags ||
		ResolvedAssets.Meshes != NewAssets.Meshes || ResolvedAssets.LodScreenSizes != NewAssets.LodScreenSizes ||
		(Visual.Sleepers && (!State.Visual->Sleepers || State.Visual->Sleepers->Spacing != Visual.Sleepers->Spacing)) ||
		ResolvedAssets.FastenerOverrides.Num() != NewAssets.FastenerOverrides.Num() ||
		[&]() {
			for (const auto& Pair : NewAssets.FastenerOverrides)
			{
				const auto* Old = ResolvedAssets.FastenerOverrides.Find(Pair.Key);
				if (!Old || !Old->OrderIndependentCompareEqual(Pair.Value)) return true;
			}
			return false;
		}();
	const bool MaterialsChanged = ResolvedAssets.Materials != NewAssets.Materials;
	bool Changed = CommonChange;
	for (const auto& Range : Ranges)
	{
		const int32 Index = Chunks.Add(Range);
		auto& Slot = State.Slots[Index];
		const uint64 Hash = HashChunk(Range, Visual, 0);
		auto* Part = ChunkMeshComponents[Index].Get();
		const auto& Window = State.Preview.StationWindow;
		const bool Previewing = State.Committed && (Window.S1Meters <= Window.S0Meters ||
			(Range.S1.Value >= Window.S0Meters && Range.S0.Value <= Window.S1Meters));
		Slot.Dirty |= Previewing || Slot.Previewed || Slot.Failed || CommonChange || Slot.Hash != Hash || !IsValid(Part) || Part->GetAttachParent() != this ||
			!Part->IsRegistered() || !IsValid(Part->GetStaticMesh());
		Slot.Failed = false;
		if (Slot.Dirty)
		{
			Slot.Issues.Issues.clear();
			Slot.Error.Reset();
			if (Previewing && State.Preview.StaleChunkPolicy == ERailwayStaleChunkPolicy::Hide)
				ReleaseChunk(Index);
		}
		Changed |= Slot.Dirty;
		Slot.Hash = Hash;
		if (!Slot.Dirty && (MaterialsChanged || (bBuiltWithVisual && !State.Committed)))
		{
			Part->EmptyOverrideMaterials();
			for (int32 M = 0; M < Part->GetStaticMesh()->GetStaticMaterials().Num(); ++M)
			{
				auto* Material = NewAssets.Materials.IsValidIndex(M) ? NewAssets.Materials[M].Get() : nullptr;
				if (MaterialsChanged)
				{
					auto* Surface = Material ? Material : UMaterial::GetDefaultMaterial(MD_Surface);
					Part->GetStaticMesh()->GetStaticMaterials()[M].MaterialInterface = Surface;
					Part->MarkRenderStateDirty();
				}
			}
			++MeshRevision;
		}
		if (!Slot.Dirty) continue;
		// Every centreline point lies in the ellipsoid with the two
		// endpoints as foci and total path length as major diameter.
		const auto Begin = Input->EvaluateTrackFrame(Range.S0);
		const auto End = Input->EvaluateTrackFrame(Range.S1);
		if (!Begin.IsOk() || !End.IsOk()) return Fail(TEXT("Invalid streaming boundary frame"));
		const FVector A = Railway::Track::Unreal::ToUnrealPosition(Begin.Value.Origin);
		const FVector B = Railway::Track::Unreal::ToUnrealPosition(End.Value.Origin);
		const FVector HalfChord = (B - A) * .5;
		const double Minor = FMath::Sqrt(FMath::Max(0., FMath::Square(50. * (Range.D1.Value - Range.D0.Value)) - HalfChord.SizeSquared()));
		// Include a provisional 5 m visual margin until precise component bounds exist.
		Slot.Bounds = FBox(A.ComponentMin(B), A.ComponentMax(B)).ExpandBy(Minor + 500.);
	}
	if (MaterialsChanged && !CommonChange)
	{
		for (int32 I = 0; I < InstanceComponents.Num(); ++I)
		{
			auto* Batch = InstanceComponents[I].Get();
			if (!IsValid(Batch)) { State.Slots[InstanceChunkIndices[I]].Dirty = true; continue; }
			Batch->EmptyOverrideMaterials();
			if (Batch->ComponentHasTag(TEXT("RailwaySleeper")))
			{
				if (NewAssets.Materials.IsValidIndex(NewAssets.SleeperMaterialIndex))
					for (int32 M = 0; M < Batch->GetStaticMesh()->GetStaticMaterials().Num(); ++M)
						Batch->SetMaterial(M, NewAssets.Materials[NewAssets.SleeperMaterialIndex]);
			}
			else if (auto* Map = NewAssets.FastenerOverrides.Find(InstancePolicies[I]))
				for (const auto& Pair : *Map) Batch->SetMaterial(Pair.Key, NewAssets.Materials[Pair.Value]);
		}
	}
	ResolvedAssets = NewAssets;
	State.Visual = std::make_shared<const FCompiledTrackVisual>(MoveTemp(Visual));
	State.Flags = Flags;
	BuiltSettings = Settings;
	bBuiltWithVisual = Compiled != nullptr;
	if (Diagnostics && Diagnostics != &Report)
		Report.Issues.insert(Report.Issues.end(), Diagnostics->Issues.begin(), Diagnostics->Issues.end());
	State.BaseReport = Report;
	if (Changed || GenerationId == 0) ++GenerationId;
	PumpStreaming(StreamingViewLocation);
}

void URailwayTrackRenderComponent::FinalizeChunk(FRailwayChunkJob& Job, UStaticMesh* Prepared)
{
	using namespace Railway::Rendering;
	const auto& Range = Job.Range;
	const auto& Visual = *Job.Visual;
	const auto* Assets = &ResolvedAssets;
	const auto& Settings = BuiltSettings;
	const bool bDrawBed = Job.Bed;
	{
		auto SkipChunk = [&](const FString& Reason)
		{
			if (LastError.IsEmpty()) LastError = FString::Printf(TEXT("Chunk %d at %.3f m: %s"),
				Range.Index, Range.S0.Value, *Reason);
			Report.Issues.push_back({ERenderIssueSeverity::Error, ERenderIssueCode::InvalidSettings,
				Range.S0.Value, 0, 0, TCHAR_TO_UTF8(*Reason)});
		};
		auto& Local = Job.Local;
		Report.Issues.insert(Report.Issues.end(), Local.Issues.begin(), Local.Issues.end());
		if (!Job.Success)
		{
			if (!Job.ConversionErrors.IsEmpty()) return SkipChunk(Job.ConversionErrors[0].ToString());
			if (!Local.HasErrors()) SkipChunk(TEXT("Rail generation failed."));
			for (const auto& Issue : Local.Issues)
			{
				if (Issue.Severity != ERenderIssueSeverity::Error || !LastError.IsEmpty()) continue;
				LastError = FString::Printf(TEXT("Chunk %d: %s at %.3f m (value %g, limit %g)."),
					Range.Index, UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit);
			}
			return;
		}

		[[maybe_unused]] const double FinalizeStart = FPlatformTime::Seconds();
		auto& Buffers = Job.Levels[0];
		TArray<FText> Errors;
		TArray<const FMeshDescription*> Lods;
		const int32 Count = Job.Descriptions.Num();
		int32 SlotCount = 1;
		for (int32 Level = 0; Level < Count; ++Level)
		{
			Lods.Add(&Job.Descriptions[Level]);
			for (const auto& Section : Job.Levels[Level].Sections)
				SlotCount = FMath::Max(SlotCount, int32(Section.MaterialSlot) + 1);
		}
		TArray<UMaterialInterface*> Materials;
		Materials.Init(UMaterial::GetDefaultMaterial(MD_Surface), SlotCount);
		if (Assets)
		{
			for (int32 Slot = 0; Slot < SlotCount && Assets->Materials.IsValidIndex(Slot); ++Slot)
				if (Assets->Materials[Slot]) Materials[Slot] = Assets->Materials[Slot].Get();
		}
		UStaticMesh* Mesh = Prepared ? Prepared : Railway::Rendering::Unreal::BuildTransientStaticMesh(GetTransientPackage(), Lods, Materials, Settings, Errors);
		if (!Mesh)
		{
			SkipChunk(Errors[0].ToString());
			return;
		}

		if (Assets && Assets->LodScreenSizes.Num() == Count)
			for (int32 Level = 0; Level < Count; ++Level)
				Mesh->GetRenderData()->ScreenSize[Level].Default = Assets->LodScreenSizes[Level];

		SCOPE_CYCLE_COUNTER(STAT_RRRegistration);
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
			return;
		}
		ReleaseChunk(Range.Index);
		ChunkMeshComponents[Range.Index] = Part;
		++MeshRevision;
		if (!Visual.Sleepers || (!bShowSleepers && !bShowFasteners)) return;

		[[maybe_unused]] const int32 FirstBatch = InstanceComponents.Num();
		[[maybe_unused]] const double PlacementStart = FPlatformTime::Seconds();
		const auto& Sleepers = Job.Sleepers;
		const auto& Clips = Job.Clips;
		[[maybe_unused]] const double PlacementEnd = PlacementStart;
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

			using FBatchKey = TPair<UStaticMesh*, int32>;
			TMap<FBatchKey, TArray<FTransform>> Groups;
			TMap<FBatchKey, TArray<float>> Distances;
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
				const FBatchKey Key(SourceMesh, Policy);
				Groups.FindOrAdd(Key).Emplace(Rotation, Location);
				const auto& Grid = *Visual.Sleepers;
				Distances.FindOrAdd(Key).Add(float(Grid.GridOffset + double(Item.GridIndex) * Grid.Spacing - Range.D0.Value));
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
				Batch->SetNumCustomDataFloats(1);
				Batch->AddInstances(Group.Value, false, false, false);
				const auto& LocalD = Distances.FindChecked(Group.Key);
				for (int32 J = 0; J < Count; ++J)
					Batch->SetCustomDataValue(J, 0, LocalD[J]);
				Batch->RegisterComponent();
				if (!Batch->IsRegistered() || Batch->GetInstanceCount() != Count)
				{
					Batch->DestroyComponent();
					return false;
				}
				InstanceComponents.Add(Batch);
				InstanceChunkIndices.Add(Range.Index);
				InstancePolicies.Add(Group.Key.Value);
			}
			return true;
		};
		if ((bShowSleepers && !AddLayer(Sleepers, true)) || (bShowFasteners && !AddLayer(Clips, false)))
		{
			while (InstanceComponents.Num() > FirstBatch)
			{
				InstanceComponents.Pop()->DestroyComponent();
				InstanceChunkIndices.Pop();
				InstancePolicies.Pop();
			}
			SkipChunk(TEXT("Instance budget, mesh resolution or component registration failed."));
			return;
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
				int32(Clips.size()), InstanceComponents.Num() - FirstBatch, NaniteBatches, Job.PlacementMs,
				((PlacementStart - FinalizeStart) + (FinalizeEnd - PlacementEnd)) * 1000., ResourceBytes);
		}
#endif
	}
}

void URailwayTrackRenderComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Reconcile(true);
	RenderState = ERailwayRenderState::Empty;
	Super::EndPlay(Reason);
}

void URailwayTrackRenderComponent::ReleaseChunk(int32 Index)
{
	auto& Part = ChunkMeshComponents[Index];
	if (IsValid(Part)) { Part->DestroyComponent(); ++MeshRevision; }
	Part = nullptr;
	for (int32 I = InstanceComponents.Num() - 1; I >= 0; --I)
	{
		if (InstanceChunkIndices[I] != Index) continue;
		if (IsValid(InstanceComponents[I])) InstanceComponents[I]->DestroyComponent();
		InstanceComponents.RemoveAtSwap(I);
		InstanceChunkIndices.RemoveAtSwap(I);
		InstancePolicies.RemoveAtSwap(I);
	}
}

bool URailwayTrackRenderComponent::IsChunkActive(int32 I) const
{
	return ChunkMeshComponents.IsValidIndex(I) && IsValid(ChunkMeshComponents[I]);
}

bool URailwayTrackRenderComponent::IsChunkPending(int32 I) const
{
	return Stream && Stream->Slots.IsValidIndex(I) && Stream->Slots[I].Wanted && Stream->Slots[I].Dirty;
}

int32 URailwayTrackRenderComponent::GetActiveChunkCount() const
{
	int32 Count = 0;
	for (UStaticMeshComponent* Part : ChunkMeshComponents) Count += IsValid(Part);
	return Count;
}

int32 URailwayTrackRenderComponent::GetRunningJobCount() const
{
	return Stream ? Stream->Pending.Num() : 0;
}

void URailwayTrackRenderComponent::PumpStreaming(FVector WorldViewLocation)
{
	check(IsInGameThread());
	StreamingViewLocation = WorldViewLocation;
	if (!Stream || Stream->Rebuilding || !Input || !IsRegistered() || !GetWorld() ||
		GetWorld()->bIsTearingDown || RenderState == ERailwayRenderState::Empty) return;
#if WITH_EDITOR
	TGuardValue<ITransaction*> Guard(GUndo, nullptr);
#endif
	auto& State = *Stream;
	TGuardValue<bool> Busy(State.Rebuilding, true);
	const double Start = FPlatformTime::Seconds();
	const auto Eye = GetComponentTransform().InverseTransformPosition(WorldViewLocation);
	const double Load = FMath::Max(0., LoadDistanceMeters);
	const double Unload = FMath::Max(Load + .01, UnloadDistanceMeters);
	int32 Actions = 0;
	auto Budget = [&]()
	{
		if (!bStreaming && !bAsyncGeneration && !State.Committed) return true;
		if (State.Committed && Actions >= FMath::Max(1, State.Preview.MaxChunksPerFrame)) return false;
		return !Actions || (FPlatformTime::Seconds() - Start) * 1000 < GameThreadBudgetMs;
	};
	TArray<int32> Wanted;
	auto Distance = [&](int32 I) { return State.Slots[I].Bounds.ComputeSquaredDistanceToPoint(Eye); };
	bool More = false;
	for (int32 I = 0; I < Chunks.Num(); ++I)
	{
		auto& Slot = State.Slots[I];
		const auto& Window = State.Preview.StationWindow;
		const bool Inside = !State.Committed || Window.S1Meters <= Window.S0Meters ||
			(Chunks[I].S1.Value >= Window.S0Meters && Chunks[I].S0.Value <= Window.S1Meters);
		Slot.Wanted = Inside && (!bStreaming || Distance(I) <= FMath::Square(100. * (Slot.Wanted ? Unload : Load)));
		if (!Slot.Wanted)
		{
			State.Abort(I);
			if (IsChunkActive(I) && Inside)
			{
				if (Budget())
				{
					ReleaseChunk(I);
					Slot.Cuts.clear();
					Slot.Dirty = true;
					Slot.Issues.Issues.clear();
					Slot.Error.Reset();
					++Actions;
				}
				else More = true;
			}
			continue;
		}
		if (Slot.Dirty && !Slot.Failed) Wanted.Add(I);
	}
	if (bStreaming) Wanted.StableSort([&](int32 A, int32 B){ return Distance(A) < Distance(B); });
	auto Apply = [&](FRailwayChunkJob& Job, UStaticMesh* Prepared = nullptr)
	{
		const int32 Index = Job.Range.Index;
		auto& Slot = State.Slots[Index];
		SET_FLOAT_STAT(STAT_RRQueueMs, Job.QueueMs);
		SET_FLOAT_STAT(STAT_RRWorkerMs, bAsyncGeneration ? Job.WorkerMs : 0.);
		const auto Revision = MeshRevision;
		Report.Issues.clear();
		LastError.Reset();
		FinalizeChunk(Job, Prepared);
		Slot.Issues = MoveTemp(Report);
		Slot.Error = MoveTemp(LastError);
		++Actions;
		Slot.Failed = MeshRevision == Revision || !Slot.Error.IsEmpty();
		Slot.Dirty = false;
		if (Slot.Failed) { ReleaseChunk(Index); return; }
		++State.Regenerated;
		Slot.Previewed = State.Committed != nullptr;
		Slot.Cuts = MoveTemp(Job.Cuts);
		Slot.Vertices = Slot.Triangles = 0;
		for (const auto& L : Job.Levels)
		{
			Slot.Vertices += L.VertexCount();
			Slot.Triangles += uint32(L.Indices.size() / 3);
		}
		Slot.Instances = uint32((bShowSleepers ? Job.Sleepers.size() : 0) + Job.Clips.size());
		auto* Part = ChunkMeshComponents[Index].Get();
		Slot.Bounds = Part->CalcBounds(Part->GetRelativeTransform()).GetBox();
		for (int32 I = 0; I < InstanceComponents.Num(); ++I)
			if (InstanceChunkIndices[I] == Index)
				Slot.Bounds += InstanceComponents[I]->CalcBounds(InstanceComponents[I]->GetRelativeTransform()).GetBox();
		if (bStreaming && Distance(Index) > FMath::Square(100. * Unload)) More = true;
		if (State.Committed)
		{
			Part->SetForcedLodModel(FMath::Clamp(State.Preview.Lod + 1, 1, int32(Job.Levels.size())));
			if (PreviewMaterial)
				for (int32 M = 0; M < Part->GetNumMaterials(); ++M) Part->SetMaterial(M, PreviewMaterial);
		}
	};
	for (int32 I = State.Pending.Num() - 1; I >= 0; --I)
	{
		auto& P = State.Pending[I];
		if (!P.Task.IsCompleted()) continue;
		P.Task.Wait();
		if (P.Job->Cancel || P.Job->Generation != GenerationId) ++State.Stale;
		else continue;
		State.Pending.RemoveAtSwap(I);
	}

	// Build one unpublished LOD at a time. A cancelled slot releases the
	// private mesh before it can ever be assigned to a component.
	for (int32 Index : Wanted)
	{
		if (!Budget()) break;
		const int32 At = State.Pending.IndexOfByPredicate([Index](const auto& Entry)
		{
			return Entry.Job->Range.Index == Index && !Entry.Job->Cancel && Entry.Task.IsCompleted();
		});
		if (At == INDEX_NONE) continue;
		auto& P = State.Pending[At];
		P.Task.Wait();
		auto& Job = *P.Job;
		const int32 Count = Job.Descriptions.Num();
		if (Job.Success && Count > 0 && Count <= MAX_STATIC_MESH_LODS)
		{
			SCOPE_CYCLE_COUNTER(STAT_RRStaticMesh);
			if (!P.Mesh.IsValid())
			{
				P.Mesh.Reset(NewObject<UStaticMesh>(GetTransientPackage(), NAME_None,
					RF_Transient | RF_DuplicateTransient | RF_TextExportTransient));
				int32 Slots = 1;
				for (const auto& Level : Job.Levels)
					for (const auto& Section : Level.Sections)
						Slots = FMath::Max(Slots, int32(Section.MaterialSlot) + 1);
				for (int32 M = 0; M < Slots; ++M)
				{
					auto* Mat = ResolvedAssets.Materials.IsValidIndex(M) ? ResolvedAssets.Materials[M].Get() : nullptr;
					P.Mesh->GetStaticMaterials().Emplace(Mat ? Mat : UMaterial::GetDefaultMaterial(MD_Surface),
						FName(*FString::Printf(TEXT("RailwaySlot_%d"), M)));
				}
				P.Mesh->NeverStream = true;
				P.Mesh->bDoFastBuild = true;
				P.Mesh->SetRenderData(MakeUnique<FStaticMeshRenderData>());
				P.Mesh->GetRenderData()->AllocateLODResources(Count);
			}
			auto* Data = P.Mesh->GetRenderData();
			if (P.NextLod < Count)
			{
				const int32 L = P.NextLod++;
				auto& Resources = Data->LODResources[L];
				Resources.VertexBuffers.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(true);
				P.Mesh->BuildFromMeshDescription(Job.Descriptions[L], Resources);
				Data->ScreenSize[L].Default = FMath::Pow(.75f, L);
#if WITH_EDITOR
				for (int32 S = 0; S < Resources.Sections.Num(); ++S)
				{
					FMeshSectionInfo Info;
					Info.MaterialIndex = Resources.Sections[S].MaterialIndex;
					Info.bEnableCollision = false;
					P.Mesh->GetSectionInfoMap().Set(L, S, Info);
				}
#endif
				++Actions;
				if (bStreaming) break;
				continue;
			}
			if (P.NextLod == Count)
			{
				Data->Bounds = Job.Descriptions[0].GetBounds();
				P.Mesh->CalculateExtendedBounds();
				if (P.Mesh->bSupportRayTracing && (WITH_EDITOR || IsRayTracingAllowed()))
					Data->InitializeRayTracingRepresentationFromRenderingLODs();
				P.Mesh->InitResources();
				P.Mesh->CreateBodySetup();
				P.Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseSimpleAsComplex;
				++P.NextLod;
				++Actions;
				if (bStreaming) break;
				continue;
			}
		}
		Apply(Job, P.Mesh.Get());
		State.Pending.RemoveAtSwap(At);
		if (bStreaming) break;
	}
	for (int32 Index : Wanted)
	{
		if (!State.Slots[Index].Dirty) continue;
		if (bAsyncGeneration && State.Pending.Num() >= FMath::Max(1, MaxConcurrentJobs)) break;
		if (!bAsyncGeneration && !Budget()) break;
		if (State.Pending.ContainsByPredicate([Index](const auto& P){ return P.Job->Range.Index == Index && !P.Job->Cancel; })) continue;
		auto Job = std::make_shared<FRailwayChunkJob>();
		Job->Range = Chunks[Index];
		Job->Generation = GenerationId;
		Job->Track = Input;
		Job->Visual = State.Visual;
		Job->Bed = bShowTrackbed && State.Visual->Trackbed.has_value();
		Job->Rails = bShowRails || !Job->Bed;
		Job->Instances = State.Visual->Sleepers && (bShowSleepers || bShowFasteners);
		Job->Fasteners = bShowFasteners;
#if !UE_BUILD_SHIPPING
		Job->Collect = bCollectSamplerCuts;
#endif
		Job->Submitted = FPlatformTime::Seconds();
		if (bAsyncGeneration)
			State.Pending.Add(FRailwayStreamState::FPending{Job, UE::Tasks::Launch(UE_SOURCE_LOCATION, [Job]{ Job->Run(); }), {}, 0});
		else { Job->Run(); Apply(*Job); }
	}
	// Reassemble in canonical order, independent of task completion order.
	Report = State.BaseReport;
	LastError.Reset();
	uint32 Pending = 0;
	[[maybe_unused]] uint32 Vertices = 0, Triangles = 0, Instances = 0;
#if !UE_BUILD_SHIPPING
	if (Actions) SamplerCuts.clear();
#endif
	for (int32 I = 0; I < Chunks.Num(); ++I)
	{
		Pending += IsChunkPending(I);
		const auto& Local = State.Slots[I].Issues.Issues;
		Report.Issues.insert(Report.Issues.end(), Local.begin(), Local.end());
		if (LastError.IsEmpty()) LastError = State.Slots[I].Error;
		if (!IsChunkActive(I)) continue;
		const auto& Slot = State.Slots[I];
		Vertices += Slot.Vertices;
		Triangles += Slot.Triangles;
		Instances += Slot.Instances;
#if !UE_BUILD_SHIPPING
		if (Actions) SamplerCuts.insert(SamplerCuts.end(), Slot.Cuts.begin(), Slot.Cuts.end());
#endif
	}
	if (Actions && !State.Highlights.IsEmpty()) SetHighlightRanges(State.Highlights);
	SET_DWORD_STAT(STAT_RRActive, GetActiveChunkCount());
	SET_DWORD_STAT(STAT_RRPending, Pending);
	SET_DWORD_STAT(STAT_RRRunning, GetRunningJobCount());
	SET_DWORD_STAT(STAT_RRCancelled, State.Cancelled);
	SET_DWORD_STAT(STAT_RRStale, State.Stale);
	SET_DWORD_STAT(STAT_RRVertices, Vertices);
	SET_DWORD_STAT(STAT_RRTriangles, Triangles);
	SET_DWORD_STAT(STAT_RRInstances, Instances);
	SET_DWORD_STAT(STAT_RREstimatedBytes, Vertices * 64u + Triangles * 12u + Instances * 64u);
	SET_DWORD_STAT(STAT_RRRegenerated, State.Regenerated);
	[[maybe_unused]] const double PumpMs = (FPlatformTime::Seconds() - Start) * 1000;
	SET_FLOAT_STAT(STAT_RRGameMs, PumpMs);
#if WITH_EDITOR
	PeakPumpMs = FMath::Max(PeakPumpMs, PumpMs);
#endif
	RenderState = More || Pending || !State.Pending.IsEmpty() ? ERailwayRenderState::Building :
		Report.HasErrors() ? ERailwayRenderState::Error : ERailwayRenderState::Ready;
	if (Report.HasErrors() && LastError.IsEmpty())
	{
		for (const auto& Issue : Report.Issues)
			if (Issue.Severity == Railway::Rendering::ERenderIssueSeverity::Error)
			{
				LastError = Issue.Code == Railway::Rendering::ERenderIssueCode::RailWidthMismatch ?
					FString(TEXT("RailWidthMismatch: rail centres differ from cant reference width. Check e and gauge.")) :
					FString::Printf(TEXT("%s at %.3f m (value %g, limit %g)."),
						UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit);
				break;
			}
	}
}


void URailwayTrackRenderComponent::InvalidateStationRange(double S0Meters, double S1Meters)
{
	if (!Stream || !FMath::IsFinite(S0Meters) || !FMath::IsFinite(S1Meters) || S1Meters < S0Meters) return;
	Stream->Regenerated = 0;
	for (const auto& Range : Chunks)
	{
		if (Range.S1.Value < S0Meters || Range.S0.Value > S1Meters) continue;
		Stream->Abort(Range.Index);
		auto& Slot = Stream->Slots[Range.Index];
		Slot.Dirty = true;
		Slot.Failed = false;
	}
	PumpStreaming(StreamingViewLocation);
}

void URailwayTrackRenderComponent::RefreshPreview()
{
	RequestRebuild(ERailwayRebuildMode::Immediate, Stream->Visual.get(), nullptr, &ResolvedAssets);
}

void URailwayTrackRenderComponent::SetPreviewOverride(
	std::shared_ptr<const Railway::Track::FTrackAlignment> Temporary, const FRailwayPreviewOptions& Options)
{
	if (!Temporary || !Stream) return;
	if (!Stream->Committed) Stream->Committed = Input;
	Input = MoveTemp(Temporary);
	Stream->Preview = Options;
	PreviewMaterial = Options.MaterialOverride;
	RefreshPreview();
}

void URailwayTrackRenderComponent::CommitPreview()
{
	if (!Stream || !Stream->Committed) return;
	Stream->Committed.reset();
	PreviewMaterial = nullptr;
	RefreshPreview();
}

void URailwayTrackRenderComponent::CancelPreview()
{
	if (!Stream || !Stream->Committed) return;
	Input = Stream->Committed;
	CommitPreview();
}

void URailwayTrackRenderComponent::SetHighlightRanges(TConstArrayView<FRailwayStationRange> Ranges)
{
	if (!Stream || !Input) return;
	if (Ranges.GetData() != Stream->Highlights.GetData() || Ranges.Num() != Stream->Highlights.Num())
	{
		Stream->Highlights = TArray<FRailwayStationRange>(Ranges);
		Ranges = Stream->Highlights;
	}
	auto Highlight = [&](UStaticMeshComponent* Part, int32 I)
	{
		if (!IsValid(Part)) return;
		const auto& C = Chunks[I];
		int32 N = 0;
		for (const auto& R : Ranges)
		{
			if (R.S1Meters < C.S0.Value || R.S0Meters > C.S1.Value || N >= 15) continue;
			if (!FMath::IsFinite(R.S0Meters) || !FMath::IsFinite(R.S1Meters) || R.S1Meters < R.S0Meters) continue;
			const auto Lo = Input->StationToDistance(Railway::Track::FStation(FMath::Max(C.S0.Value, R.S0Meters)));
			const auto Hi = Input->StationToDistance(Railway::Track::FStation(FMath::Min(C.S1.Value, R.S1Meters)));
			if (!Lo.IsOk() || !Hi.IsOk()) continue;
			Part->SetCustomPrimitiveDataFloat(2 + N * 2, float(Lo.Value.Value - C.D0.Value));
			Part->SetCustomPrimitiveDataFloat(3 + N * 2, float(Hi.Value.Value - C.D0.Value));
			++N;
		}
		if (N && !HighlightMaterial)
			HighlightMaterial = LoadObject<UMaterialInterface>(nullptr,
				TEXT("/RailwaySDK/Examples/Track/Materials/M_Railway_Highlight.M_Railway_Highlight"));
		// Translucent overlays require the classic fallback on Nanite instances.
		if (Part->IsA<UInstancedStaticMeshComponent>()) Part->bDisallowNanite = N && HighlightMaterial;
		Part->SetOverlayMaterial(N ? HighlightMaterial.Get() : nullptr);
		Part->SetCustomPrimitiveDataFloat(0, float(N));
		Part->SetCustomPrimitiveDataFloat(1, float(C.D0.Value));
		Part->MarkRenderStateDirty();
	};
	for (int32 I = 0; I < Chunks.Num(); ++I) Highlight(ChunkMeshComponents[I], I);
	for (int32 I = 0; I < InstanceComponents.Num(); ++I) Highlight(InstanceComponents[I], InstanceChunkIndices[I]);
}

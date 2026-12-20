#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "RenderUnreal/RailwayRenderingModule.h"
#include "RenderUnreal/RailwayRenderMeshBuilder.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "RailwayVisualCompiler.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "MeshDescription.h"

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
		Chunks.Reset();
	}
	// Undo can restore attachment references independently of non-transactional caches.
	TArray<USceneComponent*> Children;
	GetChildrenComponents(false, Children);
	for (USceneComponent* Child : Children)
	{
		if (IsValid(Child) && Child->ComponentHasTag(RailwayGeneratedTag) &&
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
	Visual.Settings.PositionScale = 100;
	Visual.Settings.Lods = {{Settings.ChordError, FMath::DegreesToRadians(Settings.FrameAngle),
		Settings.MaxSpacing, Settings.MinSpacing, Settings.MaxDepth}};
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
		FChunkMeshRequest Request{&Range, 0, true, false};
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

		FMeshDescription Description;
		TArray<FText> Errors;
		if (!Railway::Rendering::Unreal::ToMeshDescription(Buffers, Description, Errors))
		{
			SkipChunk(Errors[0].ToString());
			continue;
		}
		const FMeshDescription* Lods[] = {&Description};
		int32 SlotCount = 1;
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
		Part->SetVisibility(bShowRails);
		Part->RegisterComponent();
		if (!Part->IsRegistered())
		{
			Part->DestroyComponent();
			SkipChunk(TEXT("Failed to register generated rail mesh component."));
			continue;
		}
		ChunkMeshComponents.Add(Part);
		Chunks.Add(Range);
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

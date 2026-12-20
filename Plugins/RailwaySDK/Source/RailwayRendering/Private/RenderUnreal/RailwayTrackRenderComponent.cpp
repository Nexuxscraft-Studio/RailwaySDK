#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "RenderUnreal/RailwayRenderingModule.h"
#include "RenderUnreal/RailwayRenderMeshBuilder.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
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

void URailwayTrackRenderComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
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
	const Railway::Rendering::FCompiledTrackVisual* Compiled, const Railway::Rendering::FRenderReport* Diagnostics)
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
		ChunkMeshComponents.Num() == 1 && IsValid(ChunkMeshComponents[0]) &&
		ChunkMeshComponents[0]->GetAttachParent() == this && ChunkMeshComponents[0]->IsRegistered() &&
		IsValid(ChunkMeshComponents[0]->GetStaticMesh()))
	{
		ChunkMeshComponents[0]->SetVisibility(bShowRails);
		return;
	}

	RenderState = ERailwayRenderState::Building;
	Report.Issues.clear();
	LastError.Reset();
	// Preserve the single chunk and sampling controls until production extrusion.
	FCompiledTrackVisual Visual;
	if (Compiled) Visual.Rail = Compiled->Rail;
	if (Source)
	{
		Visual.Gauge = {Source->GaugeMeters, Source->GaugeMeasurementDepthMeters, Source->CantReferenceWidthMeters};
	}
	Visual.Settings.PositionScale = 100;
	Visual.Settings.Lods = {{Settings.ChordError, FMath::DegreesToRadians(Settings.FrameAngle),
		Settings.MaxSpacing, Settings.MinSpacing, Settings.MaxDepth}};
	std::vector<FChunkRange> Ranges;
	FRenderMeshBuffers Buffers;
	FSamplingStats Stats;
	if (PartitionAlignment(*Input, Visual.Settings.Chunks, Ranges, Report) != ERenderStatus::Ok ||
		Ranges.size() != 1 ||
		BuildChunkMesh(*Input, Visual, {&Ranges.front(), 0, true, false}, Buffers, Stats, Report) != ERenderStatus::Ok)
	{
		for (const auto& Issue : Report.Issues)
		{
			if (Issue.Severity != ERenderIssueSeverity::Error) continue;
			Fail(FString::Printf(TEXT("Rail geometry: %s at %.3f m (value %g, limit %g)."),
				UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit));
			return;
		}
		Fail(TEXT("Cannot generate a single preview chunk. Check alignment and sampling settings."));
		return;
	}

	FMeshDescription Description;
	TArray<FText> Errors;
	if (!Railway::Rendering::Unreal::ToMeshDescription(Buffers, Description, Errors))
	{
		Fail(Errors[0].ToString());
		return;
	}
	const FMeshDescription* Lods[] = {&Description};
	UMaterialInterface* Materials[] = {UMaterial::GetDefaultMaterial(MD_Surface)};
	UStaticMesh* Mesh = Railway::Rendering::Unreal::BuildTransientStaticMesh(GetTransientPackage(), Lods, Materials, Settings, Errors);
	if (!Mesh)
	{
		Fail(Errors[0].ToString());
		return;
	}

	Reconcile(true);
	auto* Part = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None,
		RF_Transient | RF_DuplicateTransient | RF_TextExportTransient);
	Part->ClearFlags(RF_Transactional);
	Part->ComponentTags.Add(RailwayGeneratedTag);
	Part->ComponentTags.Add(FName(*FString::Printf(TEXT("RailwayGeneration_%llu"), ++GenerationId)));
	Part->SetupAttachment(this);
	Part->SetMobility(GetMobility());
	Part->SetCanEverAffectNavigation(false);
	Part->bEnableAutoLODGeneration = false;
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetGenerateOverlapEvents(false);
	Part->SetRelativeLocation(Railway::Track::Unreal::ToUnrealPosition(Buffers.Origin));
	Part->SetStaticMesh(Mesh);
	Part->SetVisibility(bShowRails);
	ChunkMeshComponents.Add(Part);
	Chunks.Add(Ranges.front());
	Part->RegisterComponent();
	if (!Part->IsRegistered())
	{
		Fail(TEXT("Failed to register generated rail mesh component."));
		return;
	}
	if (Diagnostics)
		Report.Issues.insert(Report.Issues.end(), Diagnostics->Issues.begin(), Diagnostics->Issues.end());
	bBuiltWithVisual = Compiled != nullptr;
	BuiltSettings = Settings;
	RenderState = Report.HasErrors() ? ERailwayRenderState::Error : ERailwayRenderState::Ready;
	if (Report.HasErrors())
		LastError = TEXT("RailWidthMismatch: rail centres differ from cant reference width. Check e and gauge.");
}

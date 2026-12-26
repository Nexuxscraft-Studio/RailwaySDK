#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "RailwayDefinitions.h"
#include "RailwayVisualDefinitions.h"
#include "PreviewVisualCompiler.h"
#include "RenderUnreal/RailwayRenderingModule.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "TrackUnreal/RailwayTrackDebugDraw.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "DrawDebugHelpers.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"

namespace
{
FRailwayAlignmentData SyntheticRoute(ERailwayPreviewPreset Preset, ERailwaySyntheticGauge Variant)
{
	FRailwayAlignmentData D;
	D.SegmentId = TEXT("SYNTH_Preview");
	D.GaugeMeters = 1;
	D.GaugeMeasurementDepthMeters = .014;
	D.CantReferenceWidthMeters = 1.05;
	auto Plan = [&](double Length, double A = 0, double B = 0)
	{
		auto& E = D.HorizontalElements.AddDefaulted_GetRef();
		E.ElementId = FGuid(0x53594E54, 0, uint32(Preset), D.HorizontalElements.Num());
		E.LengthMeters = Length;
		E.StartCurvaturePerMeter = A;
		E.EndCurvaturePerMeter = B;
		using T = ERailwayHorizontalElementType;
		E.Type = A != B ? T::Clothoid : A != 0 ? T::Arc : T::Straight;
	};
	auto Height = [&](double S, double Z, double L = 0)
	{
		auto& P = D.ProfilePoints.AddDefaulted_GetRef();
		P.StationMeters = S;
		P.ElevationMeters = Z;
		P.VerticalCurveLengthMeters = L;
	};
	auto Cant = [&](double S, double C)
	{
		auto& P = D.CantPoints.AddDefaulted_GetRef();
		P.StationMeters = S;
		P.CantMeters = C;
	};
	if (Preset == ERailwayPreviewPreset::SynthR60)
	{
		constexpr double K = 1. / 60;
		Plan(40); Plan(30, 0, K); Plan(50, K, K); Plan(30, K, 0); Plan(20);
		Plan(25, 0, -K/2); Plan(40, -K/2, -K/2); Plan(25, -K/2, 0); Plan(30);
		Height(0, 10); Height(120, 13, 80); Height(290, 10.45);
		Cant(0, 0); Cant(40, 0); Cant(70, .055); Cant(120, .055); Cant(150, 0);
		Cant(170, 0); Cant(195, -.0275); Cant(235, -.0275); Cant(260, 0); Cant(290, 0);
	}
	else if (Preset == ERailwayPreviewPreset::GradeAndCant)
	{
		Plan(300);
		Height(0, 0); Height(100, 3, 60); Height(200, 0, 60); Height(300, 3);
		Cant(0, 0); Cant(50, .065); Cant(100, .065); Cant(200, -.065); Cant(250, -.065); Cant(300, 0);
	}
	else
	{
		const bool bCurve = Preset == ERailwayPreviewPreset::Curve1km;
		const double Length = bCurve ? 1000 :
			Preset == ERailwayPreviewPreset::Straight10km ? 10000 :
			Preset == ERailwayPreviewPreset::Straight50km ? 50000 :
			Preset == ERailwayPreviewPreset::Straight100km ? 100000 : 100;
		if (bCurve)
		{
			constexpr double K = 1. / 400;
			Plan(200); Plan(100, 0, K); Plan(400, K, K); Plan(100, K, 0); Plan(200);
		}
		else Plan(Length);
		Height(0, 0); Height(Length, 0);
		Cant(0, 0); Cant(Length, 0);
		if (Preset == ERailwayPreviewPreset::GaugeVariants)
		{
			constexpr double Gauges[] = {.75, 1., 1.435, 1.668};
			D.GaugeMeters = Gauges[FMath::Min(int32(Variant), 3)];
			D.CantReferenceWidthMeters = D.GaugeMeters + .065;
		}
	}
	return D;
}
}

ARailwayTrackPreviewActor::ARailwayTrackPreviewActor()
{
	Render = CreateDefaultSubobject<URailwayTrackRenderComponent>(TEXT("RailwayRender"));
	SetRootComponent(Render);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	Alignment = SyntheticRoute(ERailwayPreviewPreset::Straight100m, GaugeVariant);
}

FRailwayAlignmentData ARailwayTrackPreviewActor::Inputs() const
{
	auto D = Source == ERailwayPreviewSource::Preset ? SyntheticRoute(Preset, GaugeVariant) : Alignment;
	if (bOverrideGauge)
	{
		D.GaugeMeters = GaugeMeters;
		D.CantReferenceWidthMeters = GaugeMeters + .065;
		D.GaugeMeasurementDepthMeters = .014;
	}
	return D;
}

void ARailwayTrackPreviewActor::CopyPresetToInline()
{
	Modify();
	const auto PreviousSource = Source;
	Source = ERailwayPreviewSource::Preset;
	auto Data = Inputs();
	if ((Preset == ERailwayPreviewPreset::GaugeVariants || bOverrideGauge) && !Visual.IsNull())
	{
		Railway::Rendering::FRenderReport Report;
		FRailwayResolvedVisualAssets Assets;
		const auto* Definition = Visual.LoadSynchronous();
		const auto Snapshot = Definition ? CompilePreviewVisual(Definition,
			{Data.GaugeMeters, Data.GaugeMeasurementDepthMeters, Data.CantReferenceWidthMeters}, Report, Assets, true) : nullptr;
		if (!Snapshot)
		{
			Source = PreviousSource;
			Status = TEXT("Cannot copy preset: invalid visual.");
			return;
		}
		Data.CantReferenceWidthMeters = Snapshot->Gauge.CantReferenceWidth;
	}
	Alignment = Data;
	Source = ERailwayPreviewSource::Inline;
	bPending |= bAutoRegenerate;
}

void ARailwayTrackPreviewActor::CancelPreloads()
{
	for (auto& Handle : Preloads) Handle->CancelHandle();
	Preloads.Reset();
	RequestedPaths.Reset();
}

void ARailwayTrackPreviewActor::EndPlay(const EEndPlayReason::Type Reason)
{
	CancelPreloads();
	Super::EndPlay(Reason);
}

/** Everything the visual needs, as far as it is known; call again when the loaded assets name more. */
void AddVisualDependencies(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Selected, TArray<FSoftObjectPath>& Paths)
{
	auto Add = [&Paths](const auto& Ref)
	{
		if (!Ref.IsNull()) Paths.AddUnique(Ref.ToSoftObjectPath());
	};
	Add(Selected);
	if (const auto* Definition = Selected.Get())
	{
		if (Definition->RailGeometryMode == ERailwayRailGeometryMode::CustomStaticMesh)
		{
			Add(Definition->RailMesh);
			for (const auto& Pair : Definition->RailMeshMaterials) Add(Pair.Value);
			if (auto* Rail = Definition->RailMesh.Get())
				for (const auto& Material : Rail->Compiled.MaterialSlotDefaults) Add(Material);
		}
		else
		{
			Add(Definition->RailProfile);
			for (const auto& Pair : Definition->RailMaterials) Add(Pair.Value);
		}
		Add(Definition->Sleeper);
		if (auto* Sleeper = Definition->Sleeper.Get())
		{
			Add(Sleeper->MaterialOverride);
			for (const auto& Mesh : Sleeper->Meshes) Add(Mesh);
		}
		for (const auto& Clip : Definition->Fasteners)
		{
			Add(Clip);
			if (Clip.IsValid())
			{
				Add(Clip->Mesh);
				for (const auto& Pair : Clip->MaterialOverrides) Add(Pair.Value);
			}
		}
		Add(Definition->Trackbed);
		if (auto* Bed = Definition->Trackbed.Get())
			for (const auto& Material : Bed->Materials) Add(Material);
	}
}

// Hold completed handles until compilation has transferred the resolved assets.
// Poll on Tick so neither cancellation nor a late callback can touch a dead actor.
bool ARailwayTrackPreviewActor::QueueVisualDependencies()
{
	TArray<FSoftObjectPath> Paths;
	auto Selected = Visual;
	if (Selected.IsNull() && Source == ERailwayPreviewSource::Inline)
	{
		if (!Alignment.Track.IsNull()) Paths.AddUnique(Alignment.Track.ToSoftObjectPath());
		if (const auto* Track = Alignment.Track.Get()) Selected = Track->VisualDefinition;
	}
	AddVisualDependencies(Selected, Paths);
	for (const auto& Path : RequestedPaths) Paths.Remove(Path);
	if (Paths.IsEmpty()) return false;
	auto Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths);
	if (!Handle) return false;
	for (const auto& Path : Paths) RequestedPaths.Add(Path);
	Preloads.Add(MoveTemp(Handle));
	Status = TEXT("Loading visual assets");
	return true;
}

void ARailwayTrackPreviewActor::Regenerate()
{
	CancelPreloads();
	bPending = false;
	if (bAsyncGeneration && GetWorld() && GetWorld()->IsGameWorld() && QueueVisualDependencies()) return;
	BuildPreview();
}

void ARailwayTrackPreviewActor::BuildPreview()
{
	using namespace Railway::Track;
#if WITH_EDITOR
	if (GIsTransacting || GUndo)
	{
		bPending = true;
		return;
	}
#endif
	bPending = false;
	LastBuildTime = FPlatformTime::Seconds();
	auto Fail = [this](const FString& Reason)
	{
		Status = Reason;
		Render->SetInputError(Reason);
	};
	bInvalidTransform = !Unreal::IsValidRouteToWorld(GetActorTransform());
	if (bInvalidTransform) return Fail(TEXT("Transform.Scale must be (1, 1, 1) and transform finite."));
	auto D = Inputs();
	const bool bDeriveCantWidth = bOverrideGauge ||
		(Source == ERailwayPreviewSource::Preset && Preset == ERailwayPreviewPreset::GaugeVariants);
	auto Selected = Visual;
	if (Selected.IsNull() && !D.Track.IsNull())
	{
		const auto* TrackAsset = D.Track.LoadSynchronous();
		if (!TrackAsset) return Fail(TEXT("Alignment.Track could not be loaded"));
		Selected = TrackAsset->VisualDefinition;
	}
	Railway::Rendering::FCompiledTrackVisualPtr Compiled;
	Railway::Rendering::FRenderReport Diagnostics;
	FRailwayResolvedVisualAssets Assets;
	if (!Selected.IsNull())
	{
		const auto* Definition = Selected.LoadSynchronous();
		if (!Definition) return Fail(TEXT("Visual could not be loaded"));
		Compiled = CompilePreviewVisual(Definition,
			{D.GaugeMeters, D.GaugeMeasurementDepthMeters, D.CantReferenceWidthMeters}, Diagnostics, Assets, bDeriveCantWidth);
#if WITH_EDITOR
		Render->WatchDefinitions(Selected.Get());
#endif
		if (!Compiled)
		{
			for (const auto& Issue : Diagnostics.Issues)
				if (Issue.Severity == Railway::Rendering::ERenderIssueSeverity::Error)
					return Fail(FString::Printf(TEXT("Visual.%s (code %d, value %g, limit %g)"),
						UTF8_TO_TCHAR(Issue.Field.c_str()), int32(Issue.Code), Issue.Value, Issue.Limit));
			return Fail(TEXT("Visual could not be compiled"));
		}
	}
	if (Compiled && bDeriveCantWidth)
		D.CantReferenceWidthMeters = Compiled->Gauge.CantReferenceWidth;
	if (!Render->GetAlignment() || !FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&D, &LastInputs, 0))
	{
		FTrackAlignmentDesc Desc;
		TArray<FText> Errors;
		if (!Unreal::ToDesc(D, Desc, Errors))
			return Fail(Errors.IsEmpty() ? TEXT("Invalid Alignment") : Errors[0].ToString());
		FTrackBuildReport Report;
		auto Track = FTrackAlignmentBuilder::Build(Desc, {}, Report);
		if (!Track)
		{
			for (const auto& Issue : Report.Issues)
				if (Issue.Severity == ETrackIssueSeverity::Error)
					return Fail(FString::Printf(TEXT("Alignment.%s at %.3f m: invalid value %g (limit %g, code %d)"),
						UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit, int32(Issue.Code)));
			return Fail(TEXT("Alignment build failed"));
		}
		LastInputs = D;
		Render->SetAlignment(Track, &LastInputs);
	}
#if WITH_EDITOR
	if (Selected.IsNull()) Render->WatchDefinitions(nullptr);
#endif
#if !UE_BUILD_SHIPPING
	Render->bCollectSamplerCuts = bDrawRailMeshCutPlanes;
	DebugPlan = {};
	DebugCrown = Compiled && Compiled->RailMesh ? Compiled->RailMesh->OriginLateral :
		Compiled && Compiled->Rail ? Compiled->Rail->OriginLateral : D.CantReferenceWidthMeters / 2;
	if (Compiled && Compiled->RailMesh && (bDrawRailMeshSegmentBoundaries || bDrawRailMeshCutPlanes))
	{
		Railway::Rendering::FRenderReport DebugReport;
		Railway::Rendering::PlanRailMeshRepeat(*Compiled->RailMesh, 0,
			Render->GetAlignment()->GetLength3D().Value, DebugPlan, DebugReport);
	}
#endif
	Render->SettingsOverride = Sampling;
	Render->bUseSettingsOverride = true;
	Render->bShowRails = bShowRails;
	Render->bShowTrackbed = bShowTrackbed;
	Render->bShowSleepers = bShowSleepers;
	Render->bShowFasteners = bShowFasteners;
	Render->bUseHISM = bUseHISM;
	Render->SleeperSpacingOverrideMeters = SleeperSpacingOverrideMeters;
	Render->bAsyncGeneration = bAsyncGeneration;
	Render->bStreaming = bStreaming;
	Render->StreamingViewLocation = bStreaming ? ViewLocation() : GetActorLocation();
	Render->LoadDistanceMeters = FMath::Max(0., LoadDistanceMeters);
	Render->UnloadDistanceMeters = FMath::Max(Render->LoadDistanceMeters, UnloadDistanceMeters);
	Render->GameThreadBudgetMs = FMath::Max(.1, GameThreadBudgetMs);
	Render->MaxConcurrentJobs = FMath::Clamp(MaxConcurrentJobs, 1, 64);
	Render->RequestRebuild(ERailwayRebuildMode::Immediate, Compiled.get(), &Diagnostics, &Assets);
#if !UE_BUILD_SHIPPING
	bHasVisual = !!Compiled;
	ApplyDebugMaterials();
#endif
	Status = Render->GetState() == ERailwayRenderState::Error ? Render->GetLastError() :
		FString::Printf(TEXT("%s | %s | gauge %.3f m | %s"), bStreaming || bAsyncGeneration ? TEXT("Preview") : TEXT("Ready"), Compiled && Compiled->RailMesh ? TEXT("Custom Static Mesh") : Compiled ? TEXT("Procedural Profile") : TEXT("SYNTH_RailBox"), D.GaugeMeters,
			bShowRails ? TEXT("visible") : TEXT("hidden"));
	if (Compiled)
	{
		Status += FString::Printf(TEXT(" | compiled %s"), *Selected.GetAssetName());
		if (Compiled->Trackbed)
			Status += bShowTrackbed ? TEXT(" | trackbed visible") : TEXT(" | trackbed hidden");
		for (const auto& Issue : Diagnostics.Issues)
			if (Issue.Severity == Railway::Rendering::ERenderIssueSeverity::Warning)
				Status += FString::Printf(TEXT(" | Warning: %s (%g, limit %g)"),
					UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Value, Issue.Limit);
	}
	for (const auto& Issue : Render->GetLastReport().Issues)
	{
		if (Issue.Code == Railway::Rendering::ERenderIssueCode::TrackbedClearance)
			Status += FString::Printf(TEXT(" | Warning: %s at %.3f m"), UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station);
		else if (Issue.Code == Railway::Rendering::ERenderIssueCode::ToleranceNotMet)
		{
			Status += FString::Printf(TEXT(" | Warning: sampling tolerance not met at %.3f m (target %g m)"),
				Issue.Station, Issue.Limit);
			break;
		}
	}
	if (bOverrideGauge)
		UE_LOG(LogRailwayRendering, Verbose, TEXT("Synthetic override G=%g e=%g d_G=0.014 m"), D.GaugeMeters, D.CantReferenceWidthMeters);
}

#if !UE_BUILD_SHIPPING
void ARailwayTrackPreviewActor::ApplyDebugMaterials()
{
	DebugRevision = Render->MeshRevision;
	UMaterialInterface* DebugMaterial = nullptr;
	if (SurfaceDebug != ERailwaySurfaceDebug::Off)
	{
		const TCHAR* Path = SurfaceDebug == ERailwaySurfaceDebug::UV
			? TEXT("/RailwaySDK/Examples/Track/Materials/M_Railway_DebugUV.M_Railway_DebugUV")
			: TEXT("/RailwaySDK/Examples/Track/Materials/M_Railway_DebugRegions.M_Railway_DebugRegions");
		DebugMaterial = LoadObject<UMaterialInterface>(nullptr, Path);
	}
	TInlineComponentArray<UStaticMeshComponent*> Parts(this);
	for (auto* Part : Parts)
	{
		if (Part->IsA<UInstancedStaticMeshComponent>() || Render->FindChunkForComponent(Part) == INDEX_NONE) continue;
		Part->SetForcedLodModel(DebugForcedLod + 1);
		if (!DebugMaterial && !bHasVisual) Part->EmptyOverrideMaterials();
		if (DebugMaterial)
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
				Part->SetMaterial(Slot, DebugMaterial);
	}
}
#endif

void ARailwayTrackPreviewActor::InvalidatePreviewRange()
{
	Render->InvalidateStationRange(UpdateRangeMeters.X, UpdateRangeMeters.Y);
}

FVector ARailwayTrackPreviewActor::ViewLocation() const
{
	if (bUseViewStation)
	{
		if (auto Track = Render->GetAlignment())
		{
			auto Frame = Track->EvaluateTrackFrame(Railway::Track::FStation(ViewStationMeters));
			if (Frame.IsOk()) return GetActorTransform().TransformPosition(
				Railway::Track::Unreal::ToUnrealPosition(Frame.Value.Origin));
		}
	}
	else if (auto* World = GetWorld())
	{
		if (auto* PC = World->GetFirstPlayerController())
		{
			FVector Location;
			FRotator Rotation;
			PC->GetPlayerViewPoint(Location, Rotation);
			return Location;
		}
		if (!World->ViewLocationsRenderedLastFrame.IsEmpty()) return World->ViewLocationsRenderedLastFrame[0];
	}
	return GetActorLocation();
}

void ARailwayTrackPreviewActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	bPending |= bAutoRegenerate;
}

void ARailwayTrackPreviewActor::BeginPlay()
{
	Super::BeginPlay();
	if (bPending || Render->GetState() == ERailwayRenderState::Empty) Regenerate();
}

void ARailwayTrackPreviewActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
#if WITH_EDITOR
	if (GIsTransacting || GUndo) return;
	bPending |= Render->ConsumeDefinitionChange() && bAutoRegenerate;
#endif
	if (!Preloads.IsEmpty() && !bPending)
	{
		if (!Preloads.Last()->HasLoadCompleted() || QueueVisualDependencies()) return;
		BuildPreview();
		Preloads.Reset();
		RequestedPaths.Reset();
		return;
	}
	const bool bValid = Railway::Track::Unreal::IsValidRouteToWorld(GetActorTransform());
	if (bValid == bInvalidTransform || (bPending && (!bInteractive || FPlatformTime::Seconds() - LastBuildTime >= .1)))
		Regenerate();
	else if (bValid)
		Render->PumpStreaming(Render->bStreaming ? ViewLocation() : GetActorLocation());
	if (Render->GetState() == ERailwayRenderState::Error) Status = Render->GetLastError();
	if (bStreaming || bAsyncGeneration)
		StreamingStatus = FString::Printf(TEXT("%s | %d/%d active | %d jobs"),
			Render->GetState() == ERailwayRenderState::Building ? TEXT("Building") :
			Render->GetState() == ERailwayRenderState::Ready ? TEXT("Ready") : TEXT("Stopped"),
			Render->GetActiveChunkCount(), Render->GetChunks().Num(), Render->GetRunningJobCount());
	else StreamingStatus.Reset();
#if !UE_BUILD_SHIPPING
	if (DebugRevision != Render->MeshRevision) ApplyDebugMaterials();
	if (bValid && bDrawDebugGeometry && (!bDebugOnlyWhenSelected || IsSelected()))
		if (auto Track = Render->GetAlignment())
		{
			using namespace Railway::Track;
			if (!Render->bStreaming) Unreal::DrawTrackDebug(GetWorld(), *Track, GetActorTransform());
			auto Mark = [&](FStation Station, FColor Color, bool Axes)
			{
				auto Sample = Track->EvaluateTrackFrame(Station);
				if (!Sample.IsOk()) return;
				const auto& F = Sample.Value;
				auto WorldPoint = [&](FTrackVec3 P) { return GetActorTransform().TransformPosition(Unreal::ToUnrealPosition(P)); };
				for (double Side : {-1., 1.})
				{
					const auto P = F.Origin + F.Basis.R * (Side * DebugCrown);
					auto Line = [&](FTrackVec3 A, FTrackVec3 B, FColor C)
					{
						DrawDebugLine(GetWorld(), WorldPoint(A), WorldPoint(B), C, false, -1, 0, 1);
					};
					Line(P - F.Basis.U * .15, P + F.Basis.U * .15, Color);
					Line(P - F.Basis.R * .1, P + F.Basis.R * .1, Color);
					if (Axes)
					{
						Line(P, P + F.Basis.T * .3, FColor::Red);
						Line(P, P + F.Basis.R * (.2 * Side), FColor::Green);
						Line(P, P + F.Basis.U * .2, FColor::Blue);
					}
					if (bDrawGaugeAnchors)
					{
						const auto Gauge = F.Origin + F.Basis.R * (Side * LastInputs.GaugeMeters / 2)
							- F.Basis.U * LastInputs.GaugeMeasurementDepthMeters;
						Line(P, Gauge, FColor::Yellow);
						DrawDebugPoint(GetWorld(), WorldPoint(Gauge), 6, FColor::Yellow);
					}
				}
			};
			if (bDrawRailMeshSourceFrame || bDrawGaugeAnchors) Mark(FStation(0), FColor::White, bDrawRailMeshSourceFrame);
			if (bDrawRailMeshCutPlanes)
				for (auto Cut : Render->SamplerCuts) Mark(Cut, FColor::Magenta, false);
			if (bDrawChunkBoundaries || bDrawRailMeshCutPlanes)
				for (const auto& C : Render->GetChunks())
				{
					const FColor Color = Render->IsChunkPending(C.Index) ? FColor::Yellow :
						Render->IsChunkActive(C.Index) ? FColor::Green : FColor::Red;
					Mark(C.S0, Color, false);
					if (bDrawChunkBoundaries)
					{
						const auto Frame = Track->EvaluateTrackFrame(C.S0);
						if (Frame.IsOk())
						{
							const auto P = GetActorTransform().TransformPosition(Unreal::ToUnrealPosition(Frame.Value.Origin));
							DrawDebugLine(GetWorld(), P, P + FVector(0, 0, 500), Color, false, -1, 0, 8);
						}
					}
					if (C.bLast) Mark(C.S1, FColor::Cyan, false);
				}
			if (bDrawRailMeshSegmentBoundaries || bDrawRailMeshCutPlanes)
				for (auto K = DebugPlan.First; DebugPlan.EffectiveLength > 0 && K <= DebugPlan.Last + 1; ++K)
				{
					auto S = Track->DistanceToStation(FTrackDistance(DebugPlan.Boundary(K)));
					if (S.IsOk()) Mark(S.Value, FColor::Orange, false);
				}
			if (bDrawRailMeshStretchWarnings)
				for (const auto& Issue : Render->GetLastReport().Issues)
					if (Issue.Code == Railway::Rendering::ERenderIssueCode::ExcessiveLongitudinalStretch ||
						Issue.Code == Railway::Rendering::ERenderIssueCode::SegmentStretchExceeded)
						Mark(FStation(Issue.Station), FColor::Red, false);
		}
#endif
}

#if WITH_EDITOR
void ARailwayTrackPreviewActor::PostEditUndo()
{
	Super::PostEditUndo();
	bPending = true;
}

void ARailwayTrackPreviewActor::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	bInteractive = (Event.ChangeType & EPropertyChangeType::Interactive) != 0;
	// Moving a streaming source does not change the visual or mathematical input.
	const FName Property = Event.GetMemberPropertyName();
	const bool bSourceOnly = Property == GET_MEMBER_NAME_CHECKED(ARailwayTrackPreviewActor, ViewStationMeters) ||
		Property == GET_MEMBER_NAME_CHECKED(ARailwayTrackPreviewActor, bUseViewStation) ||
		Property == GET_MEMBER_NAME_CHECKED(ARailwayTrackPreviewActor, UpdateRangeMeters);
	const bool bWasPending = bPending;
	Super::PostEditChangeProperty(Event);
	if (bSourceOnly) bPending = bWasPending;
}

void ARailwayTrackPreviewActor::PostEditChangeChainProperty(FPropertyChangedChainEvent& Event)
{
	if (Event.ChangeType & (EPropertyChangeType::ArrayAdd | EPropertyChangeType::Duplicate | EPropertyChangeType::ValueSet))
	{
		const int32 Index = Event.GetArrayIndex(TEXT("HorizontalElements"));
		auto& Elements = Alignment.HorizontalElements;
		if (Elements.IsValidIndex(Index))
		{
			auto& E = Elements[Index];
			if (!E.ElementId.IsValid() || Elements.ContainsByPredicate([&](const auto& Other)
				{ return &Other != &E && Other.ElementId == E.ElementId; }))
				E.ElementId = FGuid::NewGuid();
			if (Event.ChangeType & EPropertyChangeType::ArrayAdd)
				E.LengthMeters = 10;
		}
	}
	Super::PostEditChangeChainProperty(Event);
}
#endif

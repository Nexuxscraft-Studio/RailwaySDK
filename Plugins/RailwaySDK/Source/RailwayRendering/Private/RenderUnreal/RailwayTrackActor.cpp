#include "RenderUnreal/RailwayTrackActor.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "PreviewVisualCompiler.h"
#include "RailwayVisualDefinitions.h"
#include "RenderUnreal/RailwayRenderingModule.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"

ARailwayTrackActor::ARailwayTrackActor()
{
	Render = CreateDefaultSubobject<URailwayTrackRenderComponent>(TEXT("RailwayRender"));
	SetRootComponent(Render);
	Render->SetMobility(EComponentMobility::Movable); // the route anchor can be moved, and static components cannot follow it
	Render->bAsyncGeneration = true;
	Render->bStreaming = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false; // chunks stream inside the component; the track may be longer than any cell
	bLockLocation = true; // the geometry says where the track is
#endif
}

void ARailwayTrackActor::BeginPlay()
{
	Super::BeginPlay();
	Update();
}

void ARailwayTrackActor::EndPlay(const EEndPlayReason::Type Reason)
{
	for (const auto& Handle : Loads) Handle->CancelHandle();
	Loads.Reset();
	Requested.Reset();
	// The component drops its meshes. A level that is only hidden can begin play again.
	Built = {};
	BuiltVisual = nullptr;
	Invalidate();
	Super::EndPlay(Reason);
}

/** In the game assets are loaded without a hitch, step by step, because an asset names the next ones. */
bool ARailwayTrackActor::IsLoading()
{
	if (!GetWorld() || !GetWorld()->IsGameWorld()) return false;
	if (!Loads.IsEmpty() && !Loads.Last()->HasLoadCompleted()) return true;
	TArray<FSoftObjectPath> Paths;
	if (!Geometry.IsNull()) Paths.Add(Geometry.ToSoftObjectPath());
	if (const auto* Asset = Geometry.Get())
		if (const auto* Track = Asset->FindTrack(TrackId)) AddVisualDependencies(Track->Visual, Paths);
	Paths.RemoveAll([this](const auto& Path) { return Requested.Contains(Path); });
	if (Paths.IsEmpty()) return false;
	Requested.Append(Paths);
	const auto Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths);
	if (!Handle) return IsLoading(); // a missing asset is reported by Build
	Loads.Add(Handle);
	return true;
}

void ARailwayTrackActor::Update()
{
	if (IsTemplate() || !GetWorld()) return;
#if WITH_EDITOR
	if (GIsTransacting || GUndo) return; // the component must not become part of a transaction; the next tick follows
#endif
	if (Geometry.IsNull())
	{
		if (Problem.IsEmpty()) Render->SetInputError(Problem = TEXT("No track geometry is set."));
		return;
	}
	const auto* Loaded = Geometry.Get();
	if (Loaded && Loaded == BuiltAsset.Get() && BuiltRevision == Loaded->GetRevision() && bScaleValid == Railway::Track::Unreal::IsValidRouteToWorld(GetActorTransform())) return;
	if (!Loaded && !Unavailable.IsNull() && Unavailable == Geometry.ToSoftObjectPath()) return;
	if (IsLoading()) return;
	const auto* Asset = Geometry.LoadSynchronous();
	if (!Asset)
	{
		UE_LOG(LogRailwayRendering, Warning, TEXT("%s: the track geometry could not be loaded: %s"), *GetName(), *Geometry.ToString());
		Unavailable = Geometry.ToSoftObjectPath();
		BuiltAsset.Reset();
		Built = {};
		Problem = TEXT("The track geometry could not be loaded.");
		Render->SetInputError(Problem);
		return;
	}
	Unavailable.Reset();
	BuiltAsset = Asset;
	BuiltRevision = Asset->GetRevision();
	Build(*Asset);
	if (!Problem.IsEmpty()) UE_LOG(LogRailwayRendering, Warning, TEXT("%s: %s"), *GetName(), *Problem);
}

void ARailwayTrackActor::Build(const URailwayTrackGeometryDefinition& Asset)
{
	const auto Fail = [this](const FString& Text)
	{
		Problem = Text;
		Built = {};
		Render->SetInputError(Text);
	};
	bScaleValid = Railway::Track::Unreal::IsValidRouteToWorld(GetActorTransform());
	const auto* Track = Asset.FindTrack(TrackId);
	if (!Track) return Fail(FString::Printf(TEXT("The asset does not contain the track %s."), *TrackId.ToString()));
	if (!bScaleValid) return Fail(TEXT("The scale of the track must be 1."));
#if WITH_EDITOR
	const bool bVisualChanged = Render->ConsumeDefinitionChange();
#else
	constexpr bool bVisualChanged = false;
#endif
	const bool bSame = Render->GetAlignment() && Problem.IsEmpty() && FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Track->Data, &Built, 0);
	if (bSame && !bVisualChanged && BuiltVisual == Track->Visual) return;

	Railway::Rendering::FCompiledTrackVisualPtr Compiled;
	Railway::Rendering::FRenderReport Report;
	FRailwayResolvedVisualAssets Assets;
	Problem.Reset();
	if (!Track->Visual.IsNull())
	{
		const auto* Visual = Track->Visual.LoadSynchronous();
		// The rails follow the gauge, the cant keeps its angle: the reference width of the geometry may differ from the distance of these rails.
		if (Visual) Compiled = CompilePreviewVisual(Visual, {Track->Data.GaugeMeters, Track->Data.GaugeMeasurementDepthMeters, Track->Data.CantReferenceWidthMeters}, Report, Assets, true);
#if WITH_EDITOR
		Render->WatchDefinitions(Track->Visual.Get());
#endif
		// The geometry is still there, so it stays visible with simple rails.
		if (!Compiled) Problem = FString::Printf(TEXT("The construction %s is missing or does not fit; simple rails are shown."), *Track->Visual.GetAssetName());
	}
#if WITH_EDITOR
	else Render->WatchDefinitions(nullptr);
#endif
	if (!bSame)
	{
		FString Error;
		const auto Alignment = URailwayTrackGeometryDefinition::BuildTrack(Track->Data, Error);
		if (!Alignment) return Fail(Error);
		Built = Track->Data;
		Render->SetAlignment(Alignment, &Built);
	}
	BuiltVisual = Track->Visual;
	Render->StreamingViewLocation = ViewLocation();
	LastView = FVector(UE_MAX_FLT);
	Render->RequestRebuild(ERailwayRebuildMode::Immediate, Compiled.get(), &Report, &Assets);
	if (Render->GetState() == ERailwayRenderState::Error) Problem = Render->GetLastError();
}

FVector ARailwayTrackActor::ViewLocation() const
{
	if (const auto* World = GetWorld())
	{
		if (const auto* Player = World->GetFirstPlayerController())
		{
			FVector Location;
			FRotator Rotation;
			Player->GetPlayerViewPoint(Location, Rotation);
			return Location;
		}
		if (EditorView) return *EditorView;
		if (!World->ViewLocationsRenderedLastFrame.IsEmpty()) return World->ViewLocationsRenderedLastFrame[0];
	}
	// Nothing was drawn yet: the start of the track, not the anchor, which may be far away.
	if (const auto Track = Render->GetAlignment())
		return GetActorTransform().TransformPosition(Railway::Track::Unreal::ToUnrealPosition(Track->EvaluatePosition(Railway::Track::FStation(0)).Value));
	return GetActorLocation();
}

void ARailwayTrackActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Advance();
}

void ARailwayTrackActor::Advance()
{
	if (LastFrame == GFrameCounter) return;
	// All tracks share the time of a frame, so that many of them do not add up. The first ones are finished first.
	static uint64 Frame = 0;
	static double Used = 0;
	if (Frame != GFrameCounter)
	{
		Frame = GFrameCounter;
		Used = 0;
	}
	constexpr double Share = 0.004; // s
	if (Used > Share) return;
	const double Began = FPlatformTime::Seconds();
	ON_SCOPE_EXIT { Used += FPlatformTime::Seconds() - Began; };
	LastFrame = GFrameCounter;
#if WITH_EDITOR
	if (GIsTransacting || GUndo) return;
	if (Render->ConsumeDefinitionChange())
	{
		BuiltVisual = nullptr;
		Built = {};
		BuiltRevision = 0;
	}
#endif
	Update();
	if (!Render->GetAlignment()) return;
	const FVector View = ViewLocation(), Local = GetActorTransform().InverseTransformPosition(View); // the track can move, too
	if (Render->GetState() == ERailwayRenderState::Ready && Local.Equals(LastView, 1)) return;
	LastView = Local;
	Render->PumpStreaming(View);
}

#if WITH_EDITOR
void ARailwayTrackActor::PostEditUndo()
{
	Super::PostEditUndo();
	// A deleted actor comes back without its meshes, which are not part of the undo history.
	Built = {};
	BuiltVisual = nullptr;
	Invalidate();
}
#endif

#include "RenderUnreal/RailwayTrackActor.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "PreviewVisualCompiler.h"
#include "RailwayAssetTracks.h"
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
	Forget();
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
	// Also the constructions of the tracks at its ends: the sleepers at the joint depend on them.
	if (const auto* Asset = Geometry.Get()) FRailwayAssetTracks::Of(*Asset)->Surround(*Asset, TrackId, &Requested, &Paths);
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
		Forget();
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

void ARailwayTrackActor::Forget()
{
	Shown = {};
	Looks.Reset();
	LookAssets.Reset();
}

void ARailwayTrackActor::Build(const URailwayTrackGeometryDefinition& Asset)
{
	using namespace Railway::Rendering;
	const auto Fail = [this](const FString& Text)
	{
		Problem = Text;
		Shown = {};
		Render->SetInputError(Text);
	};
	bScaleValid = Railway::Track::Unreal::IsValidRouteToWorld(GetActorTransform());
	Tracks = FRailwayAssetTracks::Of(Asset);
	const auto Track = Tracks->Find(Asset, TrackId);
	if (!Track) return Fail(FString::Printf(TEXT("The asset does not contain the track %s."), *TrackId.ToString()));
	if (!bScaleValid) return Fail(TEXT("The scale of the track must be 1."));
#if WITH_EDITOR
	if (Render->ConsumeDefinitionChange()) Forget();
#endif
	if (!Track->Alignment) return Fail(Track->Error);
	const auto Around = Tracks->Surround(Asset, TrackId);
	// Tracks that did not change are the same objects. Of a neighbour only its effect on this track counts.
	const bool bSame = Render->GetAlignment() && Problem.IsEmpty() && Shown.Track == Track;
	if (bSame && Shown.Around == Around.Tracks) return;
	auto Fit = Around.Values.Tracks.empty() ? FJointFit{} : FitJoints(Around.Values);
	if (bSame && Shown.Fit == Fit)
	{
		Shown.Around = Around.Tracks;
#if WITH_EDITOR
		Render->WatchDefinitions(Around.Definitions());
#endif
		return;
	}

	Problem.Reset();
	const FGaugeParams Gauge{Track->Data.GaugeMeters, Track->Data.GaugeMeasurementDepthMeters, Track->Data.CantReferenceWidthMeters};
	if (!Shown.Track || Shown.Track->Data.GaugeMeters != Track->Data.GaugeMeters || Shown.Track->Data.GaugeMeasurementDepthMeters != Track->Data.GaugeMeasurementDepthMeters ||
		Shown.Track->Data.CantReferenceWidthMeters != Track->Data.CantReferenceWidthMeters)
	{
		Looks.Reset();
		LookAssets.Reset();
	}
	FRenderReport Report;
	TArray<FRailwayTrackConstruction> Constructions;
	TArray<FLook> NewLooks;
	TArray<FRailwayResolvedVisualAssets> NewAssets;
	TArray<FString> Missing;
	for (const auto& Range : Track->Ranges)
	{
		auto& Part = Constructions.AddDefaulted_GetRef();
		Part.StartMeters = Range.FromMeters;
		Part.BlendMeters = Range.BlendMeters;
		if (Range.Visual.IsNull()) continue;
		const auto Same = [&Range](const FLook& Look) { return Look.Visual == Range.Visual; };
		int32 Index = NewLooks.IndexOfByPredicate(Same);
		if (Index == INDEX_NONE)
		{
			Index = NewLooks.Num();
			auto& Look = NewLooks.AddDefaulted_GetRef();
			auto& Assets = NewAssets.AddDefaulted_GetRef();
			if (const int32 Old = Looks.IndexOfByPredicate(Same); Old != INDEX_NONE && Looks[Old].Compiled)
			{
				Look = Looks[Old];
				Assets = LookAssets[Old];
			}
			else
			{
				Look.Visual = Range.Visual;
				// The rails follow the gauge, the cant keeps its angle: the reference width of the geometry may differ from the distance of these rails.
				if (const auto* Visual = Range.Visual.LoadSynchronous()) Look.Compiled = CompilePreviewVisual(Visual, Gauge, Look.Report, Assets, true);
			}
			if (Look.Compiled && !FitsTrackLength(*Track->Alignment, *Look.Compiled, Look.Report)) Look.Compiled = nullptr;
			Report.Issues.insert(Report.Issues.end(), Look.Report.Issues.begin(), Look.Report.Issues.end());
		}
		// The geometry is still there, so it stays visible with simple rails.
		if (!NewLooks[Index].Compiled)
		{
			Missing.AddUnique(Range.Visual.GetAssetName());
			continue;
		}
		Part.Name = Range.Visual.GetAssetName();
		Part.Visual = NewLooks[Index].Compiled;
		Part.Assets = NewAssets[Index];
	}
#if WITH_EDITOR
	Render->WatchDefinitions(Around.Definitions());
#endif
	Looks = MoveTemp(NewLooks);
	LookAssets = MoveTemp(NewAssets);
	if (Shown.Track != Track || !Render->GetAlignment()) Render->SetAlignment(Track->Alignment, &Track->Data);
	Shown = {Track, Around.Tracks, MoveTemp(Fit)};
	Render->StreamingViewLocation = ViewLocation();
	LastView = FVector(UE_MAX_FLT);
	Render->RequestRebuild(MoveTemp(Constructions), Around.Values, &Report);
	for (const auto& Name : Render->GetRejected()) Missing.AddUnique(Name);
	TArray<FString> Texts;
	for (const auto& Name : Missing) Texts.Add(FString::Printf(TEXT("The construction %s is missing or does not fit; simple rails are shown."), *Name));
	if (!Track->RangeProblem.IsEmpty()) Texts.Add(Track->RangeProblem);
	Problem = FString::Join(Texts, TEXT(" "));
	if (Render->GetState() == ERailwayRenderState::Error && (Problem.IsEmpty() || Render->GetChunks().IsEmpty())) Problem = Render->GetLastError();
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
		Forget();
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
	Forget();
	Invalidate();
}
#endif

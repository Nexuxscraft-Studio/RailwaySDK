#include "RailwayEditorSubsystem.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "Landscape.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorSettings.h"
#include "RailwayRouteOutline.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

URailwayEditorSubsystem* URailwayEditorSubsystem::Get()
{
	return GEditor ? GEditor->GetEditorSubsystem<URailwayEditorSubsystem>() : nullptr;
}

void URailwayEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FEditorDelegates::MapChange.AddUObject(this, &URailwayEditorSubsystem::OnMapChange);
	FEditorDelegates::PostPIEStarted.AddUObject(this, &URailwayEditorSubsystem::OnPie);
	FEditorDelegates::ShutdownPIE.AddUObject(this, &URailwayEditorSubsystem::OnPie);
	FEditorDelegates::OnAssetsDeleted.AddUObject(this, &URailwayEditorSubsystem::OnAssetsDeleted);
	FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(this, &URailwayEditorSubsystem::OnObjectChanged);
	GEngine->OnLevelActorAdded().AddUObject(this, &URailwayEditorSubsystem::OnActor);
	GEngine->OnLevelActorDeleted().AddUObject(this, &URailwayEditorSubsystem::OnActor);
	GEngine->OnActorMoved().AddUObject(this, &URailwayEditorSubsystem::OnActor);
	IRailwayEditorExtensions::Get().OnChanged.AddUObject(this, &URailwayEditorSubsystem::RefreshSoon);
	FWorldDelegates::LevelAddedToWorld.AddUObject(this, &URailwayEditorSubsystem::OnLevel);
	FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &URailwayEditorSubsystem::OnLevel);
	GEditor->RegisterForUndo(this);
	bLevelIsNew = true;
	RefreshSoon();
}

void URailwayEditorSubsystem::Deinitialize()
{
	FEditorDelegates::MapChange.RemoveAll(this);
	FEditorDelegates::PostPIEStarted.RemoveAll(this);
	FEditorDelegates::ShutdownPIE.RemoveAll(this);
	FEditorDelegates::OnAssetsDeleted.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	FWorldDelegates::LevelRemovedFromWorld.RemoveAll(this);
	IRailwayEditorExtensions::Get().OnChanged.RemoveAll(this);
	if (GEngine)
	{
		GEngine->OnLevelActorAdded().RemoveAll(this);
		GEngine->OnLevelActorDeleted().RemoveAll(this);
		GEngine->OnActorMoved().RemoveAll(this);
	}
	if (GEditor) GEditor->UnregisterForUndo(this);
	Current.Reset();
	Super::Deinitialize();
}

bool URailwayEditorSubsystem::OpenRoute(URailwayRouteDefinition* Route, FText& Error)
{
	if (!IsValid(Route))
	{
		Error = LOCTEXT("NoRouteAsset", "The route could not be loaded. Choose a Railway Route Definition.");
		return false;
	}
	bLevelIsNew = false; // an explicit choice wins over the route of a level that was just loaded
	Current.Emplace();
	Current->Route = Route;
	Selected.Reset();
	Refresh();
	OnSelectionChanged.Broadcast();
	return true;
}

void URailwayEditorSubsystem::CloseRoute()
{
	bLevelIsNew = false;
	Current.Reset();
	Refresh();
}

bool URailwayEditorSubsystem::CanEdit(FText& WhyNot) const
{
	const bool bAnchor = Current && Current->Anchors.ContainsByPredicate([](const auto& Anchor) { return Anchor.IsValid(); });
	if (!Current)
		WhyNot = LOCTEXT("NoRoute", "Open a route first.");
	else if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
		WhyNot = LOCTEXT("Playing", "The route cannot be changed while the game is running. Stop Play In Editor.");
	else if (!bAnchor)
		WhyNot = LOCTEXT("NoAnchor", "This level does not contain the open route. Open its level or place a Railway Route Anchor.");
	else if (!Current->Anchor())
		WhyNot = LOCTEXT("TwoAnchors", "This level contains the route more than once. Delete all but one Railway Route Anchor.");
	else
		return true;
	return false;
}

void URailwayEditorSubsystem::Select(const TArray<FRailwaySelectionItem>& Items)
{
	TArray<FRailwaySelectionItem> Known;
	if (Current)
	{
		const TArray<FRailwaySelectionItem> All = RailwayRouteOutline::Items(Parts);
		for (const auto& Item : Items)
			if (All.Contains(Item)) Known.AddUnique(Item);
	}
	if (Known == Selected) return;
	Selected = MoveTemp(Known);
	OnSelectionChanged.Broadcast();
}

void URailwayEditorSubsystem::ReadContext(URailwayRouteDefinition& Route)
{
	FRailwayRouteContext Next;
	Next.Route = &Route;
	Next.Geo = Route.Geo.LoadSynchronous();
	Next.Terrain = Route.Terrain.LoadSynchronous();
	if (UWorld* World = GEditor->GetEditorWorldContext().World())
		for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
			if (It->Route.ToSoftObjectPath() == FSoftObjectPath(&Route)) Next.Anchors.Add(*It);
	if (UWorld* World = GEditor->GetEditorWorldContext().World(); World && !Route.DefinitionId.IsNone())
		for (TActorIterator<ALandscape> It(World); It; ++It)
			if (const auto* Block = It->FindComponentByClass<URailwayGeoTerrainBlockComponent>(); Block && Block->RouteDefinitionId == Route.DefinitionId) ++Next.TerrainBlocks;
	// The world keeps a copy of the origin; without this, positions stay at the old values. Validate reports the reason of a refusal.
	FText Ignored;
	if (auto* Anchor = Next.Anchor()) Anchor->RegisterRoute(Ignored);
	Current = MoveTemp(Next);
}

void URailwayEditorSubsystem::OpenRouteOfLevel()
{
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World || !GetDefault<URailwayEditorSettings>()->bOpenRouteOfLevel) return;
	TSet<FSoftObjectPath> Routes;
	for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
		if (!It->Route.IsNull()) Routes.Add(It->Route.ToSoftObjectPath());
	if (Routes.Num() != 1) return;
	auto* Route = Cast<URailwayRouteDefinition>(Routes.CreateConstIterator()->TryLoad());
	if (!Route || (Current && Current->Route == Route)) return;
	Current.Emplace();
	Current->Route = Route;
	Selected.Reset();
}

void URailwayEditorSubsystem::Refresh()
{
	bRefreshPlanned = false;
	if (bLevelIsNew)
	{
		bLevelIsNew = false;
		OpenRouteOfLevel();
	}
	URailwayRouteDefinition* Route = Current ? Current->Route.Get() : nullptr;
	if (Route) ReadContext(*Route);
	else Current.Reset();

	Parts = Current ? RailwayRouteOutline::Build(*Current) : nullptr;
	Found.Reset();
	if (Current)
	{
		static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get()).Validate(*Current, Found);
		Found.StableSort([](const FRailwayEditorIssue& A, const FRailwayEditorIssue& B) { return A.Severity > B.Severity; });
	}
	Select(TArray<FRailwaySelectionItem>(Selected)); // drops what no longer exists
	OnChanged.Broadcast();
}

void URailwayEditorSubsystem::RefreshSoon()
{
	if (bRefreshPlanned || !GEditor || !GEditor->IsTimerManagerValid()) return;
	bRefreshPlanned = true;
	GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]
	{
		if (bRefreshPlanned) Refresh();
	}));
}

void URailwayEditorSubsystem::OnMapChange(uint32 Flags)
{
	bLevelIsNew |= (Flags & (MapChangeEventFlags::NewMap | MapChangeEventFlags::WorldTornDown)) != 0;
	RefreshSoon();
}

void URailwayEditorSubsystem::OnActor(AActor* Actor)
{
	if (Actor && (Actor->IsA<ARailwayRouteAnchor>() || Actor->IsA<ALandscape>())) RefreshSoon();
}

void URailwayEditorSubsystem::OnLevel(ULevel*, UWorld* World)
{
	if (GEditor && World == GEditor->GetEditorWorldContext().World()) RefreshSoon();
}

void URailwayEditorSubsystem::OnObjectChanged(UObject* Object, FPropertyChangedEvent& Event)
{
	if (Event.ChangeType == EPropertyChangeType::Interactive) return; // the final value follows
	if (Object && (Object->IsA<ARailwayRouteAnchor>() || Object->IsA<URailwayDefinition>())) RefreshSoon();
}

#undef LOCTEXT_NAMESPACE

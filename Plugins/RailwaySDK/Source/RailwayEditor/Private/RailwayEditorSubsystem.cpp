#include "RailwayEditorSubsystem.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "Landscape.h"
#include "LevelEditorSubsystem.h"
#include "Misc/PackageName.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorSettings.h"
#include "RailwayRouteOutline.h"
#include "RailwayRouteWizard.h"
#include "RailwayTrackEditing.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "ScopedTransaction.h"
#include "TimerManager.h"
#include "UObject/StrongObjectPtr.h"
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
	FWorldDelegates::OnWorldCleanup.AddUObject(this, &URailwayEditorSubsystem::OnWorldCleanup);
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
	FWorldDelegates::OnWorldCleanup.RemoveAll(this);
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
	Show(*Route);
	Refresh();
	return true;
}

void URailwayEditorSubsystem::Show(URailwayRouteDefinition& Route)
{
	Current.Emplace();
	Current->Route = &Route;
	RoutePath = FSoftObjectPath(&Route);
	Selected.Reset();
	bSelectRoute = true;
}

FString URailwayEditorSubsystem::LevelOf(const URailwayRouteDefinition& Route)
{
	if (Route.Level.IsNull()) return {};
	const FSoftObjectPath Path = Route.Level.ToSoftObjectPath();
	const FSoftObjectPath Now = IAssetRegistry::GetChecked().GetRedirectedObjectPath(Path);
	return (Now.IsNull() ? Path : Now).GetLongPackageName();
}

TArray<FString> URailwayEditorSubsystem::FindLevels(const URailwayRouteDefinition& Route)
{
	auto& Registry = IAssetRegistry::GetChecked();
	if (Registry.IsLoadingAssets()) return {}; // one of several levels could look like the only one
	TArray<FName> Users;
	Registry.GetReferencers(Route.GetPackage()->GetFName(), Users);
	TArray<FString> Levels;
	for (const FName User : Users)
	{
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPackageName(User, Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			// An actor with its own file names its level in the object path.
			const FString Level = Asset.GetSoftObjectPath().GetLongPackageName();
			const bool bAnchor = Level != User.ToString() && Asset.IsInstanceOf(ARailwayRouteAnchor::StaticClass(), EResolveClass::Yes);
			if ((bAnchor || Asset.IsInstanceOf(UWorld::StaticClass())) && FPackageName::DoesPackageExist(Level)) Levels.AddUnique(Level);
		}
	}
	Levels.Sort();
	return Levels;
}

bool URailwayEditorSubsystem::OpenRouteWithLevel(URailwayRouteDefinition* Route, FText& Error, const FString& InLevel)
{
	Error = {};
	if (!IsValid(Route)) return OpenRoute(Route, Error);
	const TStrongObjectPtr<URailwayRouteDefinition> Keep(Route); // the asset must survive the change of the level
	const FString Level = InLevel.IsEmpty() ? LevelOf(*Route) : InLevel;
	const UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!Level.IsEmpty() && (!World || World->GetPackage()->GetName() != Level))
	{
		if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
			Error = LOCTEXT("PlayingLevel", "The level cannot be changed while the game is running. Stop Play In Editor.");
		else if (!FPackageName::DoesPackageExist(Level))
			Error = FText::Format(LOCTEXT("LevelMissing", "The level of the route was not found: {0}. Restore it, or open the right level and use 'Use Open Level' in the properties of the route."), FText::FromString(Level));
		else if (!RailwayWizard::UnsavedLevelPackages().IsEmpty())
			Error = LOCTEXT("LevelUnsaved", "The open level has unsaved changes. Save or discard them first.");
		else if (!GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Level, ELevelEditorUnsavedChangesPolicy::Fail))
			Error = FText::Format(LOCTEXT("LevelNotLoaded", "The level of the route could not be opened: {0}. The output log contains the reason."), FText::FromString(Level));
		if (!Error.IsEmpty()) return false;
	}
	return OpenRoute(Route, Error);
}

bool URailwayEditorSubsystem::CanAssignOpenLevel(const URailwayRouteDefinition* Route, FText& WhyNot) const
{
	const UWorld* World = GEditor->GetEditorWorldContext().World();
	int32 Anchors = 0;
	if (World && Route)
		for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It) Anchors += It->Route.ToSoftObjectPath() == FSoftObjectPath(Route);
	if (!IsValid(Route) || !World) WhyNot = LOCTEXT("NoRoute", "Open a route first.");
	else if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress()) WhyNot = LOCTEXT("Playing", "The route cannot be changed while the game is running. Stop Play In Editor.");
	else if (!FPackageName::DoesPackageExist(World->GetPackage()->GetName())) WhyNot = LOCTEXT("LevelNotSaved", "The open level was never saved. Save it first.");
	else if (Anchors == 0) WhyNot = LOCTEXT("LevelWithoutRoute", "The open level does not contain this route. Open its level or place a Railway Route Anchor.");
	else if (Anchors > 1) WhyNot = LOCTEXT("TwoAnchors", "This level contains the route more than once. Delete all but one Railway Route Anchor.");
	else if (World->GetPackage()->GetName() == LevelOf(*Route)) WhyNot = LOCTEXT("LevelIsAssigned", "The open level is already the level of this route.");
	else return true;
	return false;
}

bool URailwayEditorSubsystem::AssignOpenLevel(URailwayRouteDefinition* Route, FText& Error)
{
	if (!CanAssignOpenLevel(Route, Error)) return false;
	const FScopedTransaction Transaction(LOCTEXT("AssignLevel", "Assign Level to Route"));
	FProperty* Property = FindFProperty<FProperty>(URailwayRouteDefinition::StaticClass(), GET_MEMBER_NAME_CHECKED(URailwayRouteDefinition, Level));
	Route->PreEditChange(Property);
	Route->Modify();
	Route->Level = GEditor->GetEditorWorldContext().World();
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
	Route->PostEditChangeProperty(Event);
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
		// A route may have thousands of segments, and all of them may be selected.
		const TSet<FRailwaySelectionItem> All(RailwayRouteOutline::Items(Parts));
		TSet<FRailwaySelectionItem> Taken;
		for (const auto& Item : Items)
		{
			bool bTwice = false;
			Taken.Add(Item, &bTwice);
			if (!bTwice && All.Contains(Item)) Known.Add(Item);
		}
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
	if (!Route) return;
	if (!Current || CurrentRoute() != Route) Show(*Route);
	else if (Selected.IsEmpty()) bSelectRoute = true;
}

URailwayRouteDefinition* URailwayEditorSubsystem::CurrentRoute() const
{
	if (!Current) return nullptr;
	// After a reload another object has the same path, and the old one may still exist for a while.
	if (auto* Now = Cast<URailwayRouteDefinition>(RoutePath.ResolveObject()); IsValid(Now)) return Now;
	if (auto* Known = Current->Route.Get()) return Known; // renamed
	return FPackageName::DoesPackageExist(RoutePath.GetLongPackageName()) ? Cast<URailwayRouteDefinition>(RoutePath.TryLoad()) : nullptr;
}

/** Panels must not show actors of a level that is being closed, not even until the next refresh. */
void URailwayEditorSubsystem::OnWorldCleanup(UWorld* World, bool, bool)
{
	if (!Current || !GEditor || World != GEditor->GetEditorWorldContext().World()) return;
	Current->Anchors.Reset();
	Current->TerrainBlocks = 0;
	const TFunction<void(FRailwayOutlineNode&)> Release = [&Release, World](FRailwayOutlineNode& Node)
	{
		if (const UObject* Object = Node.Object.Get(); Object && Object->GetWorld() == World) Node.Object.Reset();
		for (const auto& Child : Node.Children) Release(*Child);
	};
	if (Parts) Release(*Parts);
	OnSelectionChanged.Broadcast();
	RefreshSoon();
}

void URailwayEditorSubsystem::Refresh()
{
	bRefreshPlanned = false;
	if (bLevelIsNew)
	{
		bLevelIsNew = false;
		OpenRouteOfLevel();
	}
	URailwayRouteDefinition* Route = CurrentRoute();
	if (Route)
	{
		RoutePath = FSoftObjectPath(Route);
		ReadContext(*Route);
	}
	else Current.Reset();

	if (auto* Tracks = URailwayTrackEditing::Get()) Tracks->Reread(false); // before the outline and the checks read them
	Parts = Current ? RailwayRouteOutline::Build(*Current) : nullptr;
	Found.Reset();
	if (Current)
	{
		static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get()).Validate(*Current, Found);
		Found.StableSort([](const FRailwayEditorIssue& A, const FRailwayEditorIssue& B) { return A.Severity > B.Severity; });
	}
	if (bSelectRoute && Parts) Select({Parts->Item});
	else
	{
		TArray<FRailwaySelectionItem> Items = Selected;
		for (auto& Item : Items)
			if (Parts && Item.Kind == RailwaySelection::Route) Item = Parts->Item; // renamed
		Select(Items); // drops what no longer exists
	}
	bSelectRoute = false;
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
	if (Actor && (Actor->IsA<ARailwayRouteAnchor>() || Actor->IsA<ALandscape>() || Actor->IsA<ARailwayTrackActor>())) RefreshSoon();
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

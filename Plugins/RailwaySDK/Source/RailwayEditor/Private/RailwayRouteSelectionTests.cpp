#include "RailwayWizardTestTools.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "AssetToolsModule.h"
#include "IDetailsView.h"
#include "EditorModeManager.h"
#include "EngineUtils.h"
#include "LevelEditorViewport.h"
#include "PackageTools.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorModeToolkit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STreeView.h"

using namespace RailwayWizardTest;

namespace
{
TSharedPtr<SWidget> Panel(FName Id)
{
	const auto Tabs = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
	const auto Tab = Tabs ? Tabs->FindExistingLiveTab(Id) : nullptr;
	if (Tab) // the content of a panel changes only in the layout pass, and some checks run in the same frame
	{
		Tab->GetContent()->MarkPrepassAsDirty();
		Tab->GetContent()->SlatePrepass();
	}
	return Tab ? TSharedPtr<SWidget>(Tab->GetContent()) : nullptr;
}

TSharedPtr<SWidget> OfType(const TSharedRef<SWidget>& Root, FName Type)
{
	if (Root->GetType().ToString().StartsWith(Type.ToString())) return Root;
	FChildren* Children = Root->GetChildren();
	for (int32 I = 0; Children && I < Children->Num(); ++I)
		if (const auto Found = OfType(Children->GetChildAt(I), Type)) return Found;
	return nullptr;
}

/** What the user reads in Route Properties. */
FString Heading()
{
	const auto Root = Panel(RailwayWorkspace::PropertiesTab);
	const auto Text = Root ? Find(Root.ToSharedRef(), TEXT("Properties.Title")) : nullptr;
	return Text ? StaticCastSharedPtr<STextBlock>(Text)->GetText().ToString() : FString(TEXT("no panel"));
}

/** The objects whose values Route Properties shows. */
TArray<UObject*> Shown()
{
	TArray<UObject*> Result;
	const auto Root = Panel(RailwayWorkspace::PropertiesTab);
	const auto Details = Root ? OfType(Root.ToSharedRef(), TEXT("SDetailsView")) : nullptr;
	if (Details)
		for (const auto& Object : StaticCastSharedPtr<IDetailsView>(Details)->GetSelectedObjects()) Result.Add(Object.Get());
	return Result;
}

/** Collects steps that run in later frames. */
struct FSteps
{
	void operator()(float Wait, TFunction<void()> Do) const
	{
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Wait));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Do] { Do(); return true; }));
	}
};

/** A synthetic route with its own level, made by the wizard. The content folder is as before afterwards. */
struct FMadeRoute
{
	FScope Scope;
	TMap<FString, FString> Clean = Content();
	FRailwayRouteDraft Draft = Gernrode();
	TStrongObjectPtr<URailwayRouteDefinition> Route;
	TArray<FName> OpenBefore;

	explicit FMadeRoute(FAutomationTestBase& Test, const TCHAR* Longitude = nullptr)
	{
		if (Longitude) Draft.Longitude = Longitude;
		FText Error;
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		if (!Creation || !RunAll(*Creation, Error)) Test.AddError(TEXT("Create a route: ") + Error.ToString());
		else
		{
			Route.Reset(Creation->LoadRoute());
			Creation->Complete();
		}
	}
	~FMadeRoute()
	{
		RailwayWorkspace::Answer = nullptr;
		RailwayWorkspace::SaveDialog = nullptr;
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllAssetEditors();
		Route.Reset();
		GEditor->ResetTransaction(INVTEXT("Test"));
		Purge(Clean, Draft);
	}
	FString Level() const { return RailwayWizard::LevelPackage(Draft); }
	bool SaveRoute() const { return UEditorLoadingAndSavingUtils::SavePackages({Route->GetPackage()}, false); }
};

FString OpenLevel() { return GEditor->GetEditorWorldContext().World()->GetPackage()->GetName(); }
bool HasRouteIssue(FName Code) { return URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([Code](const auto& Issue) { return Issue.Code == Code && !Issue.Fix.IsEmpty(); }); }
bool RouteIsSelected() { const auto& Items = URailwayEditorSubsystem::Get()->Selection(); return Items.Num() == 1 && Items[0].Kind == RailwaySelection::Route; }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRouteLevelTest, "Railway.Editor.RouteLevel", RailwayWizardTest::WizardTestFlags)
bool FRailwayRouteLevelTest::RunTest(const FString&)
{
	FMadeRoute Made(*this);
	if (!Made.Route) return false;
	CheckRoute(*this, Made.Draft);
	auto* Editor = URailwayEditorSubsystem::Get();
	auto* Route = Made.Route.Get();
	const FString Level = Made.Level();
	const auto Blank = [] { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
	FText Error;

	// Open Route brings the level along.
	Blank();
	TestTrue(TEXT("Opens with its level: ") + Error.ToString(), RailwayWorkspace::OpenRoute(Route) && OpenLevel() == Level && Editor->Context() && Editor->Context()->Anchor());
	TestTrue(TEXT("The route is selected"), RouteIsSelected());
	TestFalse(TEXT("No complaint about the level"), HasRouteIssue(TEXT("Route.NoLevel")) || HasRouteIssue(TEXT("Route.LevelMissing")) || HasRouteIssue(TEXT("Route.OtherLevel")));
	TestFalse(TEXT("Opening changes nothing"), Route->GetPackage()->IsDirty());
	const UWorld* Before = GEditor->GetEditorWorldContext().World();
	TestTrue(TEXT("The open level is not loaded again"), RailwayWorkspace::OpenRoute(Route) && GEditor->GetEditorWorldContext().World() == Before);

	// No object of a closed level stays behind.
	const TWeakObjectPtr<UWorld> OldWorld(GEditor->GetEditorWorldContext().World());
	const TWeakObjectPtr<ARailwayRouteAnchor> OldAnchor(Editor->Context()->Anchor());
	Editor->Select({{RailwaySelection::Anchor, TEXT("Anchor")}});
	bool bReleased = false;
	const auto Handle = FWorldDelegates::OnPostWorldCleanup.AddLambda([&](UWorld* World, bool, bool)
	{
		if (World != OldWorld.Get(true)) return;
		const auto Row = RailwayRouteOutline::Find(Editor->Outline(), {RailwaySelection::Anchor, TEXT("Anchor")});
		bReleased = Editor->Context() && Editor->Context()->Anchors.IsEmpty() && Row && Row->Object.IsExplicitlyNull();
	});
	Blank();
	FWorldDelegates::OnPostWorldCleanup.Remove(Handle);
	TestTrue(TEXT("Actors are released while the level closes"), bReleased);
	Editor->Refresh();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("The old level is gone"), !OldWorld.IsValid(true) && !OldAnchor.IsValid(true));
	TestTrue(TEXT("The route stays open and says that it is not in this level"), Editor->Context() && Editor->Context()->Route == Route && HasRouteIssue(TEXT("Level.NoAnchor")));

	// The level is loaded normally, not with Open Route.
	GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Level);
	Editor->Select({});
	Editor->Refresh();
	TestTrue(TEXT("Level first: route is ready and selected"), Editor->Context()->Anchor() && RouteIsSelected());

	// Unsaved work in the open level.
	Blank();
	GEditor->GetEditorWorldContext().World()->SpawnActor<AStaticMeshActor>();
	GEditor->GetEditorWorldContext().World()->GetPackage()->MarkPackageDirty();
	const FString Unsaved = OpenLevel();
	Error = {};
	TestTrue(TEXT("Unsaved changes are kept"), !Editor->OpenRouteWithLevel(Route, Error) && !Error.IsEmpty() && OpenLevel() == Unsaved);

	// A route from before schema 3.
	Blank();
	Route->Level.Reset();
	TestTrue(TEXT("Save without level"), Made.SaveRoute());
	IAssetRegistry::GetChecked().ScanPathsSynchronous(ULevel::GetExternalActorsPaths(Level), true); // the editor notices new files a little later
	TestEqual(TEXT("The level is found"), URailwayEditorSubsystem::FindLevels(*Route), TArray<FString>{Level});
	int32 Questions = 0;
	const auto Reply = [&Questions](EAppReturnType::Type Value) { RailwayWorkspace::Answer = [&Questions, Value](const FText&) { ++Questions; return Value; }; };
	Editor->CloseRoute();
	Reply(EAppReturnType::Cancel);
	TestTrue(TEXT("Cancel changes nothing"), !RailwayWorkspace::OpenRoute(Route) && Questions == 1 && OpenLevel() != Level && !Editor->Context() && Route->Level.IsNull());
	Reply(EAppReturnType::No);
	TestTrue(TEXT("No opens the route only"), RailwayWorkspace::OpenRoute(Route) && Questions == 2 && OpenLevel() != Level && Editor->Context() && Route->Level.IsNull() && !Route->GetPackage()->IsDirty());
	TestTrue(TEXT("The missing level is listed"), HasRouteIssue(TEXT("Route.NoLevel")));
	TestFalse(TEXT("A level without the route is refused"), Editor->AssignOpenLevel(Route, Error));
	Reply(EAppReturnType::Yes);
	TestTrue(TEXT("Yes opens and assigns the level"), RailwayWorkspace::OpenRoute(Route) && Questions == 3 && OpenLevel() == Level && URailwayEditorSubsystem::LevelOf(*Route) == Level);
	TestTrue(TEXT("The user decides about saving"), Route->GetPackage()->IsDirty());
	Error = {};
	TestTrue(TEXT("Twice is not needed"), !Editor->CanAssignOpenLevel(Route, Error) && !Error.IsEmpty());
	TestTrue(TEXT("Undo"), GEditor->UndoTransaction() && Route->Level.IsNull());
	TestTrue(TEXT("Redo"), GEditor->RedoTransaction() && URailwayEditorSubsystem::LevelOf(*Route) == Level);
	TestTrue(TEXT("Save with level"), Made.SaveRoute());

	// A second anchor makes the assignment ambiguous.
	Route->Level.Reset();
	auto* Second = GEditor->GetEditorWorldContext().World()->SpawnActor<ARailwayRouteAnchor>();
	Second->Route = Route;
	TestFalse(TEXT("Two anchors are refused"), Editor->AssignOpenLevel(Route, Error));
	GEditor->GetEditorWorldContext().World()->DestroyActor(Second);

	// The assigned level is open, but its anchor is gone: "Open Route" would not help.
	Route->Level = GEditor->GetEditorWorldContext().World();
	const auto* Anchor = Editor->Context()->Anchor();
	if (TestNotNull(TEXT("Anchor"), Anchor)) GEditor->GetEditorWorldContext().World()->DestroyActor(const_cast<ARailwayRouteAnchor*>(Anchor));
	Editor->Refresh();
	TestTrue(TEXT("The advice fits"), Editor->Issues().ContainsByPredicate([](const auto& Issue) { return Issue.Code == TEXT("Level.NoAnchor") && Issue.Fix.ToString().Contains(TEXT("Route Anchor")); }));

	// A level that does not exist, and a wrong one.
	Route->Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/RailwayMissing/L_Gone.L_Gone")));
	Route->GetPackage()->SetDirtyFlag(false);
	Questions = 0;
	Blank();
	const FString Stays = OpenLevel();
	Error = {};
	TestTrue(TEXT("A missing level is an error"), !Editor->OpenRouteWithLevel(Route, Error) && Error.ToString().Contains(TEXT("L_Gone")) && OpenLevel() == Stays);
	Reply(EAppReturnType::Ok);
	TestTrue(TEXT("The route opens for the correction"), RailwayWorkspace::OpenRoute(Route) && Questions == 1 && Editor->Context() && HasRouteIssue(TEXT("Route.LevelMissing")));
	Route->Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry")));
	GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Level);
	Editor->Refresh();
	TestTrue(TEXT("Another level is listed"), HasRouteIssue(TEXT("Route.OtherLevel")));
	TestTrue(TEXT("It can be corrected"), Editor->AssignOpenLevel(Route, Error) && URailwayEditorSubsystem::LevelOf(*Route) == Level);
	Editor->Refresh();
	TestFalse(TEXT("Corrected"), HasRouteIssue(TEXT("Route.OtherLevel")));

	// The object of the route is replaced, as by a reload from revision control.
	TestTrue(TEXT("Save"), Made.SaveRoute());
	const FSoftObjectPath Path(Route);
	Made.Route.Reset();
	UPackageTools::ReloadPackages({Route->GetPackage()});
	Editor->Refresh();
	Route = Cast<URailwayRouteDefinition>(Path.ResolveObject());
	Made.Route.Reset(Route);
	TestTrue(TEXT("The reloaded route is used"), Route && Editor->Context() && Editor->Context()->Route == Route && Editor->Outline()->Object == Route && URailwayEditorSubsystem::LevelOf(*Route) == Level);
	if (!Route) return false;

	// The level is renamed in the Content Browser.
	auto Renamed = Made.Draft;
	Renamed.LevelName = TEXT("L_Renamed");
	Blank();
	if (UObject* World = LoadObject<UWorld>(nullptr, *(Level + TEXT(".") + FPackageName::GetShortName(Level))))
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().RenameAssets({FAssetRenameData(World, Made.Draft.Folder, Renamed.LevelName)});
	TestEqual(TEXT("The route follows a renamed level"), URailwayEditorSubsystem::LevelOf(*Route), RailwayWizard::LevelPackage(Renamed));
	Route->GetPackage()->SetDirtyFlag(false);
	Error = {};
	TestTrue(TEXT("And opens it: ") + Error.ToString(), Editor->OpenRouteWithLevel(Route, Error) && OpenLevel() == RailwayWizard::LevelPackage(Renamed) && Editor->Context()->Anchor());
	Purge(Made.Clean, Renamed);
	return true;
}

/** MQA-002: Open Route from the level of another route, with unsaved changes there. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayOpenRouteTest, "Railway.Editor.OpenRoute", RailwayWizardTest::WizardTestFlags)
bool FRailwayOpenRouteTest::RunTest(const FString&)
{
	const auto First = MakeShared<FMadeRoute>(*this), Second = MakeShared<FMadeRoute>(*this, TEXT("11.300000"));
	if (!First->Route || !Second->Route) return false;
	auto* Editor = URailwayEditorSubsystem::Get();
	RailwayWorkspace::Open();
	RailwayWorkspace::ShowPanel(RailwayWorkspace::OutlinerTab);
	RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab);
	const auto CheckOpen = [this, Editor](const TCHAR* When, const FMadeRoute& Made)
	{
		const FString Name = Made.Route->DisplayName.ToString(), Status = FRailwayEditorModeToolkit::StatusText().ToString();
		TestEqual(FString(When) + TEXT(": level"), OpenLevel(), Made.Level());
		if (!TestTrue(FString(When) + TEXT(": route"), Editor->Context() && Editor->Context()->Route == Made.Route.Get() && Editor->Context()->Anchor())) return;
		const auto Root = Panel(RailwayWorkspace::OutlinerTab);
		const auto Widget = Root ? OfType(Root.ToSharedRef(), TEXT("STreeView")) : nullptr;
		TestTrue(FString(When) + TEXT(": Route Outliner"), Widget && StaticCastSharedPtr<STreeView<FRailwayOutlineNodePtr>>(Widget)->GetRootItems().Contains(Editor->Outline()) && Editor->Outline()->Label.ToString().Contains(Name));
		TestTrue(FString(When) + TEXT(": Route Properties"), Shown() == TArray<UObject*>{Made.Route.Get()} && Heading().Contains(Name));
		TestTrue(FString(When) + TEXT(": Railway Mode with the status line"), GLevelEditorModeTools().IsModeActive(URailwayEditorMode::ModeId));
		AddInfo(FString(When) + TEXT(": ") + Status);
		TestTrue(FString(When) + TEXT(": status names the route"), Status.Contains(Name));
		TestTrue(FString(When) + TEXT(": origin of this route"), !GCurrentLevelEditingViewportClient || Status.Contains(Made.Draft.Longitude.Left(4)));
		if (GCurrentLevelEditingViewportClient)
		{
			const FText Place = RailwayRouteOutline::DescribePosition(*Editor->Context(), GCurrentLevelEditingViewportClient->GetViewLocation());
			TestTrue(FString(When) + TEXT(": camera in coordinates of the route"), !Place.IsEmpty() && Status.Contains(Place.ToString()));
		}
	};
	TestTrue(TEXT("Open the first"), RailwayWorkspace::OpenRoute(First->Route.Get()));
	CheckOpen(TEXT("First route"), *First);
	TestTrue(TEXT("Open the second"), RailwayWorkspace::OpenRoute(Second->Route.Get()));
	CheckOpen(TEXT("Second route"), *Second);

	// Unsaved changes in the level of the second route.
	const auto Edit = [] { auto* Actor = GEditor->GetEditorWorldContext().World()->SpawnActor<AStaticMeshActor>(); Actor->SetIsSpatiallyLoaded(false); Actor->SetActorLabel(TEXT("Edit")); Actor->MarkPackageDirty(); };
	const auto Edits = [] { int32 Count = 0; for (TActorIterator<AStaticMeshActor> It(GEditor->GetEditorWorldContext().World()); It; ++It) Count += It->GetActorLabel() == TEXT("Edit"); return Count; };
	int32 Dialogs = 0, Questions = 0;
	Edit();
	RailwayWorkspace::SaveDialog = [&] { ++Dialogs; return false; };
	TestTrue(TEXT("Cancel stays"), !RailwayWorkspace::OpenRoute(First->Route.Get()) && Dialogs == 1 && Edits() == 1);
	CheckOpen(TEXT("After Cancel"), *Second);
	RailwayWorkspace::SaveDialog = [&] { ++Dialogs; return true; }; // "Don't Save"
	RailwayWorkspace::Answer = [&](const FText&) { ++Questions; return EAppReturnType::No; };
	TestTrue(TEXT("Not discarded without a yes"), !RailwayWorkspace::OpenRoute(First->Route.Get()) && Questions == 1 && Edits() == 1);
	CheckOpen(TEXT("After No"), *Second);
	RailwayWorkspace::Answer = [&](const FText&) { ++Questions; return EAppReturnType::Yes; };
	TestTrue(TEXT("Discard"), RailwayWorkspace::OpenRoute(First->Route.Get()) && Questions == 2);
	CheckOpen(TEXT("After Discard"), *First);
	RailwayWorkspace::SaveDialog = [&] { ++Dialogs; return UEditorLoadingAndSavingUtils::SaveDirtyPackages(true, true); };
	TestTrue(TEXT("Back"), RailwayWorkspace::OpenRoute(Second->Route.Get()) && Dialogs == 3 && Edits() == 0);
	Edit();
	TestTrue(TEXT("Save"), RailwayWorkspace::OpenRoute(First->Route.Get()) && Dialogs == 4 && Questions == 2);
	CheckOpen(TEXT("After Save"), *First);
	TestTrue(TEXT("Back again"), RailwayWorkspace::OpenRoute(Second->Route.Get()) && Edits() == 1);
	Editor->CloseRoute();
	FSteps()(0, [First, Second] {});
	return true;
}

/** The route refers to its level since schema 3. Undo and an interrupted creation must respect that. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRouteLevelUndoTest, "Railway.Editor.RouteLevelUndo", RailwayWizardTest::WizardTestFlags)
bool FRailwayRouteLevelUndoTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Clean = Content();
	AddExpectedMessage(TEXT("Route creation stopped"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, -1);
	FText Error;
	const auto StopAt = [&](const FRailwayRouteDraft& Draft, ERailwayCreationStep Step, bool bAfter)
	{
		auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		if (!TestTrue(TEXT("Start: ") + Error.ToString(), Creation.IsValid())) return Creation;
		FRailwayRouteCreation::Fault = [=](ERailwayCreationStep At, bool bAt) { return At == Step && bAt == bAfter; };
		TestFalse(TEXT("Stops"), RunAll(*Creation, Error));
		FRailwayRouteCreation::Fault = nullptr;
		Creation = FRailwayRouteCreation::Resume(Draft.Id, Error); // only the journal survives
		TestTrue(TEXT("Resume"), Creation.IsValid());
		return Creation;
	};
	const auto Edit = [&](FRailwayRouteCreation& Creation, bool bSave)
	{
		auto* Route = Creation.LoadRoute();
		Route->Author = TEXT("Edited by the user");
		Route->MarkPackageDirty();
		if (bSave) TestTrue(TEXT("Save the edit"), UEditorLoadingAndSavingUtils::SavePackages({Route->GetPackage()}, false));
	};
	const auto NothingGoes = [](const FRailwayRouteCreation& Creation) { const auto Plan = Creation.PlanUndo(); return !Plan.IsEmpty() && !Plan.ContainsByPredicate([](const auto& Item) { return Item.bRemove || Item.Reason.IsEmpty(); }); };

	// An edited route stays, and so does the level it refers to.
	for (const bool bSave : {false, true})
	{
		const auto Draft = Gernrode();
		const auto Creation = StopAt(Draft, ERailwayCreationStep::Anchor, false);
		if (!Creation) return false;
		Edit(*Creation, bSave);
		TestTrue(TEXT("An edited route keeps its level"), NothingGoes(*Creation));
		Creation->LoadRoute()->GetPackage()->SetDirtyFlag(false);
		Purge(Clean, Draft);
		Creation->Keep();
	}
	// A crash between saving the level in the route and noting that.
	for (const bool bContinue : {false, true})
	{
		const auto Draft = Gernrode();
		const auto Creation = StopAt(Draft, ERailwayCreationStep::Count, true);
		if (!Creation) return false;
		const auto Plan = Creation->PlanUndo();
		TestTrue(TEXT("The route is marked for the user"), Plan.ContainsByPredicate([&Draft](const auto& Item) { return Item.bRemove && Item.bUnverified && FPaths::GetBaseFilename(Item.File) == Draft.RouteId; }));
		if (!bContinue) { if (!UndoAll(*this, *Creation) || !Same(*this, TEXT("Crash, undo"), Clean, Content())) return false; continue; }
		if (!TestTrue(TEXT("Continues: ") + Error.ToString(), RunAll(*Creation, Error))) return false;
		CheckRoute(*this, Draft);
		Edit(*Creation, true); // from here on the file is noted, so an edit is recognised
		TestTrue(TEXT("An edit after the continuation is protected"), NothingGoes(*Creation));
		Purge(Clean, Draft);
		Creation->Keep();
	}
	return Same(*this, TEXT("At the end"), Clean, Content());
}

/** Every row of the outliner, without the mouse, so that it also runs without rendering. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwaySelectionRowsTest, "Railway.Editor.Selection.Rows", RailwayWizardTest::WizardTestFlags)
bool FRailwaySelectionRowsTest::RunTest(const FString&)
{
	const auto Made = MakeShared<FMadeRoute>(*this);
	if (!Made->Route) return false;
	RailwayWorkspace::Open();
	RailwayWorkspace::ShowPanel(RailwayWorkspace::OutlinerTab);
	RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab);
	auto* Editor = URailwayEditorSubsystem::Get();
	const auto CheckRows = [this, Editor](const TCHAR* When)
	{
		const auto Root = Panel(RailwayWorkspace::OutlinerTab);
		const auto Widget = Root ? OfType(Root.ToSharedRef(), TEXT("STreeView")) : nullptr;
		if (!TestTrue(FString(When) + TEXT(": tree and route"), Widget && Editor->Outline())) return;
		const auto Tree = StaticCastSharedPtr<STreeView<FRailwayOutlineNodePtr>>(Widget);
		TestTrue(FString(When) + TEXT(": the route is shown first"), RouteIsSelected() && Tree->GetSelectedItems() == TArray<FRailwayOutlineNodePtr>{Editor->Outline()}
			&& Heading() == Editor->Outline()->Label.ToString() && Shown() == TArray<UObject*>{const_cast<URailwayRouteDefinition*>(Editor->Context()->Route.Get())});
		const auto Items = RailwayRouteOutline::Items(Editor->Outline());
		for (int32 I = Items.Num() - 1; I >= 0; --I)
		{
			const auto Node = RailwayRouteOutline::Find(Editor->Outline(), Items[I]);
			Tree->SetSelection(Node, ESelectInfo::OnMouseClick);
			const FString Name = FString::Printf(TEXT("%s, %s"), When, *Items[I].Kind.ToString());
			TestTrue(Name + TEXT(": selected"), Editor->Selection() == TArray<FRailwaySelectionItem>{Items[I]});
			TestTrue(Name + TEXT(": heading"), Heading().StartsWith(Node->Label.ToString()));
			UObject* Object = Node->Object.Get();
			TestTrue(Name + TEXT(": values"), Shown() == (Object ? TArray<UObject*>{Object} : TArray<UObject*>()));
			TestTrue(Name + TEXT(": row stays marked"), Tree->GetSelectedItems() == TArray<FRailwayOutlineNodePtr>{Node});
		}
		const auto Anchor = RailwayRouteOutline::Find(Editor->Outline(), {RailwaySelection::Anchor, TEXT("Anchor")});
		TestTrue(FString(When) + TEXT(": the anchor belongs to the open level"), Anchor && Anchor->Object.IsValid() && Anchor->Object->GetWorld() == GEditor->GetEditorWorldContext().World());
	};
	FText Error;
	TestTrue(TEXT("Open"), Editor->OpenRouteWithLevel(Made->Route.Get(), Error));
	CheckRows(TEXT("After opening"));
	const auto Anchor = Editor->Outline()->Children[0]->Item;
	Editor->Select({Anchor});
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TestTrue(TEXT("Level closed: no old values"), Shown().IsEmpty());
	TestTrue(TEXT("Open again"), Editor->OpenRouteWithLevel(Made->Route.Get(), Error));
	CheckRows(TEXT("After a level change"));
	Editor->CloseRoute();
	TestTrue(TEXT("Route closed: no old values"), Shown().IsEmpty() && Editor->Selection().IsEmpty());
	FSteps()(0, [Made] {}); // the panels stay for the tests that follow; the route goes with the last step
	return true;
}

/** Rows are clicked with press and release in different frames, as a hand does it. -RailwaySelectionLevel=<level> uses an existing route instead of a new one. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwaySelectionMouseTest, "Railway.Editor.Selection.Mouse", RailwayWizardTest::WizardTestFlags)
bool FRailwaySelectionMouseTest::RunTest(const FString&)
{
	if (GUsingNullRHI) { AddInfo(TEXT("NOT RUN: rows have no place on the screen without rendering. Run with -RenderOffscreen.")); return true; }
	FString Level;
	const bool bOwnLevel = FParse::Value(FCommandLine::Get(), TEXT("RailwaySelectionLevel="), Level);
	const TSharedPtr<FMadeRoute> Made = bOwnLevel ? nullptr : TSharedPtr<FMadeRoute>(MakeShared<FMadeRoute>(*this));
	if (Made && !Made->Route) return false;
	GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(bOwnLevel ? Level : Made->Level());
	RailwayWorkspace::Open();
	RailwayWorkspace::ShowPanel(RailwayWorkspace::OutlinerTab);
	RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab);
	const auto User = MakeShared<FUser>(FUser{*this, [] { return Panel(RailwayWorkspace::OutlinerTab); }});
	const FSteps Step;
	const auto Changes = MakeShared<int32>(0);
	const auto Handle = URailwayEditorSubsystem::Get()->OnChanged.AddLambda([Changes] { ++*Changes; });
	Step(3, [this, Changes, User] { AddInfo(FString::Printf(TEXT("After loading: %d updates, heading '%s'"), *Changes, *Heading())); TestTrue(TEXT("The route is selected after loading"), RouteIsSelected() && Shown().Num() == 1); User->Shot(TEXT("Selection_Start"), true); *Changes = 0; });
	Step(2, [this, Changes] { AddInfo(FString::Printf(TEXT("Idle for 2 s: %d updates"), *Changes)); });
	for (const FName Kind : {RailwaySelection::Route, RailwaySelection::Anchor, RailwaySelection::Geo, RailwaySelection::Terrain, RailwaySelection::Tracks, RailwaySelection::Route})
	{
		Step(.3f, [User, Kind] { User->Hold(Kind, true); });
		Step(.12f, [User, Kind] { User->Hold(Kind, false); });
		Step(.4f, [this, Kind, Changes, User]
		{
			const auto& Items = URailwayEditorSubsystem::Get()->Selection();
			AddInfo(FString::Printf(TEXT("%s: selected %s, heading '%s', objects %d, updates %d"), *Kind.ToString(), Items.IsEmpty() ? TEXT("nothing") : *Items[0].Id, *Heading(), Shown().Num(), *Changes));
			TestTrue(TEXT("Click selects ") + Kind.ToString(), Items.Num() == 1 && Items[0].Kind == Kind);
			const auto Node = Items.Num() == 1 ? RailwayRouteOutline::Find(URailwayEditorSubsystem::Get()->Outline(), Items[0]) : nullptr;
			TestTrue(TEXT("Values of ") + Kind.ToString(), Node && Heading().StartsWith(Node->Label.ToString()) && Shown() == (Node->Object.IsValid() ? TArray<UObject*>{Node->Object.Get()} : TArray<UObject*>()));
			User->Shot(TEXT("Selection_") + Kind.ToString(), true);
		});
	}
	// The editor may lose the mouse between press and release, for example when another window comes to the front or a panel is rebuilt.
	const auto Interrupted = [this, User, Step](const TCHAR* Name, TFunction<void()> Between)
	{
		Step(.3f, [] { URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Tracks, TEXT("Tracks")}}); });
		Step(.3f, [User] { User->Hold(RailwaySelection::Route, true); });
		Step(.1f, Between);
		Step(.1f, [User] { User->Hold(RailwaySelection::Route, false); });
		const auto Report = [this, Name](const TCHAR* When)
		{
			const auto& Items = URailwayEditorSubsystem::Get()->Selection();
			AddInfo(FString::Printf(TEXT("%s, %s: heading '%s'"), Name, When, *Heading()));
			TestTrue(FString::Printf(TEXT("%s, %s: the route is selected"), Name, When), Items.Num() == 1 && Items[0].Kind == RailwaySelection::Route && Shown().Num() == 1);
		};
		Step(.4f, [Report, User, Name] { User->Shot(FString(TEXT("Interrupted_")) + Name, true); Report(TEXT("first click")); });
		Step(.8f, [User] { User->Hold(RailwaySelection::Route, true); });
		Step(.1f, [User] { User->Hold(RailwaySelection::Route, false); });
		Step(.4f, [Report] { Report(TEXT("second click")); });
	};
	Interrupted(TEXT("CaptureLost"), [] { FSlateApplication::Get().ReleaseAllPointerCapture(); });
	Interrupted(TEXT("Refresh"), [] { URailwayEditorSubsystem::Get()->Refresh(); });
	Interrupted(TEXT("AssetWindow"), []
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(URailwayEditorSubsystem::Get()->Context()->Route.Get());
	});
	// From the asset to the level: the button in the asset editor, with another level open.
	const auto Expected = MakeShared<FString>();
	const auto Asset = MakeShared<FUser>(FUser{*this, []() -> TSharedPtr<SWidget>
	{
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		IAssetEditorInstance* Editor = Context ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(Context->Route.Get(), true) : nullptr;
		const auto Tabs = Editor ? Editor->GetAssociatedTabManager() : nullptr;
		const auto Tab = Tabs ? Tabs->GetOwnerTab() : nullptr;
		return Tab ? TSharedPtr<SWidget>(Tab->GetContent()) : nullptr;
	}});
	Step(1, [this, Asset, Expected]
	{
		*Expected = OpenLevel();
		TestEqual(TEXT("The route names this level"), URailwayEditorSubsystem::LevelOf(*URailwayEditorSubsystem::Get()->Context()->Route), *Expected);
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
	});
	Step(1, [Asset] { Asset->Shot(TEXT("AssetEditor")); Asset->Hold(TEXT("Route.Open"), true); });
	Step(.1f, [Asset] { Asset->Hold(TEXT("Route.Open"), false); });
	Step(3, [this, Expected, User]
	{
		TestEqual(TEXT("Open Route in the asset editor opens the level"), OpenLevel(), *Expected);
		TestTrue(TEXT("Panels show the route"), RouteIsSelected() && Shown().Num() == 1);
		User->Shot(TEXT("OpenedFromAsset"), true);
	});
	Step(0, [] { GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllAssetEditors(); });
	Step(0, [Handle, Made] { URailwayEditorSubsystem::Get()->OnChanged.Remove(Handle); });
	return true;
}

/** The editor was started with the level of a route: -RailwayRestartLevel=<level>. Nothing is opened by the test. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwaySelectionRestartTest, "Railway.Editor.Selection.Restart", RailwayWizardTest::WizardTestFlags)
bool FRailwaySelectionRestartTest::RunTest(const FString&)
{
	FString Level;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RailwayRestartLevel="), Level))
	{
		AddInfo(TEXT("NOT RUN: start the editor with the level of a route and -RailwayRestartLevel=<level>."));
		return true;
	}
	const auto User = MakeShared<FUser>(FUser{*this, [] { return Panel(RailwayWorkspace::OutlinerTab); }});
	RailwayWorkspace::Open();
	RailwayWorkspace::ShowPanel(RailwayWorkspace::OutlinerTab);
	RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab);
	FSteps()(2, [this, User, Level]
	{
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		TestEqual(TEXT("Level of the start"), OpenLevel(), Level);
		TestTrue(TEXT("The route of the level is open"), Context && Context->Anchor());
		if (Context) TestEqual(TEXT("The level is found for an older route"), URailwayEditorSubsystem::FindLevels(*Context->Route), TArray<FString>{Level});
		TestTrue(TEXT("The route is selected and shown"), Context && RouteIsSelected() && Shown() == TArray<UObject*>{Context->Route.Get()} && !Heading().Contains(TEXT("Select a part")));
		User->Shot(TEXT("Restart"), true);
	});
	return true;
}
#endif

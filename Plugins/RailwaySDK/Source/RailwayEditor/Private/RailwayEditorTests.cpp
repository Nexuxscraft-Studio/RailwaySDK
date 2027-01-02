#if WITH_DEV_AUTOMATION_TESTS
#include "BaseTools/SingleClickTool.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "EditorViewportClient.h"
#include "LevelEditorViewport.h"
#include "Engine/StaticMeshActor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Docking/TabManager.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "Landscape.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "InteractiveToolManager.h"
#include "LevelEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "RailwayDefinitions.h"
#include "RHIGlobals.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorModeToolkit.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteOutline.h"
#include "RailwayWorkspace.h"
#include "RailwayTrackTools.h"
#include "ToolMenu.h"
#include <algorithm>
#include "RailwayEditorTestTools.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Styling/AppStyle.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"

using RailwayEditorTest::FTestRoute;

namespace
{
constexpr auto EditorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
const FName TestOwner = TEXT("RailwayEditorTest");

bool HasIssue(FName Code)
{
	return URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([Code](const FRailwayEditorIssue& Issue) { return Issue.Code == Code; });
}

FRailwayToolDescriptor Action(FName Id, FName Area, int32 Order = 0)
{
	FRailwayToolDescriptor Tool;
	Tool.Id = Id;
	Tool.Name = FText::FromName(Id);
	Tool.Area = Area;
	Tool.Order = Order;
	Tool.Execute = [] {};
	return Tool;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEditorExtensionsTest, "Railway.Editor.Extensions", EditorTestFlags)
bool FRailwayEditorExtensionsTest::RunTest(const FString&)
{
	FRailwayEditorExtensions Extensions;
	int32 Changes = 0;
	Extensions.OnChanged.AddLambda([&Changes] { ++Changes; });
	TestTrue(TEXT("Area"), Extensions.RegisterArea(TestOwner, TEXT("Late"), INVTEXT("Late"), 5).IsValid());
	TestTrue(TEXT("Second area"), Extensions.RegisterArea(TestOwner, TEXT("Early"), INVTEXT("Early"), 1).IsValid());
	TestEqual(TEXT("An area without tools is hidden"), Extensions.VisibleAreas().Num(), 0);
	const auto Handle = Extensions.RegisterTool(TestOwner, Action(TEXT("B"), TEXT("Late"), 2));
	Extensions.RegisterTool(TEXT("Other"), Action(TEXT("A"), TEXT("Late"), 1));
	Extensions.RegisterTool(TestOwner, Action(TEXT("C"), TEXT("Early")));
	if (!TestEqual(TEXT("Areas with tools"), Extensions.VisibleAreas().Num(), 2)) return false;
	TestEqual(TEXT("Area order"), Extensions.VisibleAreas()[0].Id, FName(TEXT("Early")));
	TestEqual(TEXT("Tool order"), Extensions.ToolsIn(TEXT("Late"))[0].Id, FName(TEXT("A")));
	TestEqual(TEXT("One notification each"), Changes, 5);

	AddExpectedError(TEXT("refused"), EAutomationExpectedErrorFlags::Contains, 6);
	TestFalse(TEXT("Used ID"), Extensions.RegisterTool(TestOwner, Action(TEXT("A"), TEXT("Late"))).IsValid());
	TestFalse(TEXT("No owner"), Extensions.RegisterTool(NAME_None, Action(TEXT("D"), TEXT("Late"))).IsValid());
	TestFalse(TEXT("No area"), Extensions.RegisterTool(TestOwner, Action(TEXT("D"), NAME_None)).IsValid());
	auto Broken = Action(TEXT("D"), TEXT("Late"));
	Broken.Execute = nullptr;
	TestFalse(TEXT("Tool that does nothing"), Extensions.RegisterTool(TestOwner, Broken).IsValid());
	Broken.Builder = [](UObject*) -> UInteractiveToolBuilder* { return nullptr; };
	TestFalse(TEXT("Viewport tool without command"), Extensions.RegisterTool(TestOwner, Broken).IsValid());
	TestFalse(TEXT("Empty validator"), Extensions.RegisterValidator(TestOwner, TEXT("V"), nullptr).IsValid());
	TestEqual(TEXT("A refusal changes nothing"), Changes, 5);

	Extensions.RegisterValidator(TestOwner, TEXT("V"), [](const FRailwayRouteContext&, TArray<FRailwayEditorIssue>& Issues) { Issues.AddDefaulted(); });
	TArray<FRailwayEditorIssue> Issues;
	Extensions.Validate({}, Issues);
	TestEqual(TEXT("Validator runs"), Issues.Num(), 1);
	Extensions.Unregister(Handle);
	TestFalse(TEXT("One tool removed"), Extensions.FindTool(TEXT("B")).IsSet());
	Extensions.UnregisterOwner(TestOwner);
	Extensions.Validate({}, Issues);
	TestEqual(TEXT("Validator removed"), Issues.Num(), 1);
	TestTrue(TEXT("Tools of other owners stay"), Extensions.AllTools().Num() == 1 && Extensions.FindTool(TEXT("A")).IsSet());
	Changes = 0;
	Extensions.UnregisterOwner(TestOwner);
	TestEqual(TEXT("Nothing left to remove"), Changes, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEditorContextTest, "Railway.Editor.Context", EditorTestFlags)
bool FRailwayEditorContextTest::RunTest(const FString&)
{
	auto* Editor = URailwayEditorSubsystem::Get();
	if (!TestNotNull(TEXT("Subsystem"), Editor)) return false;
	FTestRoute Test;
	FText Why;
	Editor->CloseRoute();
	TestFalse(TEXT("No route: not editable"), Editor->CanEdit(Why));
	TestFalse(TEXT("No route: reason"), Why.IsEmpty());
	TestFalse(TEXT("Null route refused"), Editor->OpenRoute(nullptr, Why));
	TestNull(TEXT("Nothing opened"), Editor->Context());

	if (!TestTrue(TEXT("Open"), Editor->OpenRoute(Test.Route.Get(), Why)) || !TestNotNull(TEXT("Context"), Editor->Context())) return false;
	TestTrue(TEXT("Assets"), Editor->Context()->Geo == Test.Geo.Get() && Editor->Context()->Terrain == Test.Terrain.Get());
	TestTrue(TEXT("Missing anchor is reported"), HasIssue(TEXT("Level.NoAnchor")) && !Editor->CanEdit(Why));

	auto* Anchor = Test.Place(FVector(1000, 2000, 300));
	Editor->Refresh();
	TestTrue(TEXT("Anchor found"), Editor->Context()->Anchor() == Anchor);
	TestTrue(TEXT("Editable: ") + Why.ToString(), Editor->CanEdit(Why));
	for (const auto& Issue : Editor->Issues())
		TestTrue(TEXT("Only notes: ") + Issue.What.ToString(), Issue.Severity == ERailwayIssueSeverity::Info || Issue.Code == TEXT("Route.NoLevel")); // the level of the test is not saved
	TestEqual(TEXT("Position of the anchor is the origin"), RailwayRouteOutline::DescribePosition(*Editor->Context(), Anchor->GetActorLocation()).ToString(),
		FString(TEXT("51.000000 N  9.000000 E  H 200.00 m")));

	const auto Outline = RailwayRouteOutline::Build(*Editor->Context());
	TestEqual(TEXT("Rows"), RailwayRouteOutline::Items(Outline).Num(), 5);
	const auto Filtered = RailwayRouteOutline::Filter(Outline, TEXT("terr"));
	TestTrue(TEXT("Search keeps the parent"), Filtered && Filtered->Children.Num() == 1 && Filtered->Children[0]->Item.Kind == RailwaySelection::Terrain);
	TestNull(TEXT("Search without result"), RailwayRouteOutline::Filter(Outline, TEXT("nothing here")).Get());

	int32 Selections = 0;
	const auto Handle = Editor->OnSelectionChanged.AddLambda([&Selections] { ++Selections; });
	ON_SCOPE_EXIT { Editor->OnSelectionChanged.Remove(Handle); };
	const FRailwaySelectionItem Terrain{RailwaySelection::Terrain, Test.Terrain->GetPathName()};
	Editor->Select({Terrain, Terrain, {TEXT("Unknown"), TEXT("X")}});
	Editor->Select({Terrain});
	TestTrue(TEXT("Known items once"), Editor->Selection() == TArray<FRailwaySelectionItem>{Terrain});
	TestEqual(TEXT("Same selection is silent"), Selections, 1);
	Test.Route->Terrain.Reset();
	Editor->Refresh();
	TestTrue(TEXT("Removed part leaves the selection"), Editor->Selection().IsEmpty() && Selections == 2);
	TestTrue(TEXT("Terrain is optional"), HasIssue(TEXT("Route.NoTerrain")) && Editor->CanEdit(Why));

	auto* Second = Test.World->SpawnActor<ARailwayRouteAnchor>();
	Second->Route = Test.Route.Get();
	Editor->Refresh();
	TestTrue(TEXT("Two anchors: error"), HasIssue(TEXT("Level.TwoAnchors")) && Editor->Issues()[0].Severity == ERailwayIssueSeverity::Error);
	TestTrue(TEXT("Two anchors: not editable"), !Editor->Context()->Anchor() && !Editor->CanEdit(Why));
	Test.World->DestroyActor(Second);
	Anchor->SetActorScale3D(FVector(2));
	Editor->Refresh();
	TestTrue(TEXT("Scaled anchor"), HasIssue(TEXT("Level.AnchorInvalid")));
	Anchor->SetActorScale3D(FVector::OneVector);
	Test.Geo->LatitudeDegrees = 200;
	Editor->Refresh();
	TestTrue(TEXT("Wrong value is listed once"), HasIssue(TEXT("Definition.Field")) && !HasIssue(TEXT("Level.AnchorInvalid")));
	Test.Geo->LatitudeDegrees = 51;

	// A level with exactly one route opens it; two routes are ambiguous.
	Editor->CloseRoute();
	FEditorDelegates::MapChange.Broadcast(MapChangeEventFlags::NewMap);
	Editor->Refresh();
	TestTrue(TEXT("Route of the level is opened"), Editor->Context() && Editor->Context()->Route == Test.Route.Get());
	TStrongObjectPtr<URailwayRouteDefinition> Other(DuplicateObject(Test.Route.Get(), GetTransientPackage()));
	Test.World->SpawnActor<ARailwayRouteAnchor>()->Route = Other.Get();
	Editor->CloseRoute();
	FEditorDelegates::MapChange.Broadcast(MapChangeEventFlags::NewMap);
	Editor->Refresh();
	TestNull(TEXT("Two routes: the user chooses"), Editor->Context());
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FRailwayRelease, TSharedPtr<FTestRoute>, Route);
bool FRailwayRelease::Update()
{
	Route.Reset();
	return true;
}

/** Each step changes something; the check after it relies on the automatic update only. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEditorUpdateTest, "Railway.Editor.AutomaticUpdate", EditorTestFlags)
bool FRailwayEditorUpdateTest::RunTest(const FString&)
{
	const auto Test = MakeShared<FTestRoute>();
	auto* Editor = URailwayEditorSubsystem::Get();
	FText Error;
	// An explicit choice wins over the route of a level loaded in the same frame.
	TStrongObjectPtr<URailwayRouteDefinition> Other(DuplicateObject(Test->Route.Get(), GetTransientPackage()));
	auto* OtherAnchor = Test->World->SpawnActor<ARailwayRouteAnchor>();
	OtherAnchor->Route = Other.Get();
	FEditorDelegates::MapChange.Broadcast(MapChangeEventFlags::NewMap);
	Editor->OpenRoute(Test->Route.Get(), Error);
	TestTrue(TEXT("Chosen route stays open"), Editor->Context() && Editor->Context()->Route == Test->Route.Get());
	Test->World->DestroyActor(OtherAnchor);

	const auto Step = [this](TFunction<void()> Do)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Do] { Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(.3f));
	};
	const auto Anchor = MakeShared<TWeakObjectPtr<ARailwayRouteAnchor>>();
	Step([Test, Anchor] { *Anchor = Test->Place(); });
	Step([this, Test, Editor]
	{
		TestNotNull(TEXT("New anchor is noticed"), Editor->Context()->Anchor());
		Test->Geo->LatitudeDegrees = 52;
		FPropertyChangedEvent Event(FindFProperty<FProperty>(URailwayGeoDefinition::StaticClass(), GET_MEMBER_NAME_CHECKED(URailwayGeoDefinition, LatitudeDegrees)), EPropertyChangeType::ValueSet);
		Test->Geo->PostEditChangeProperty(Event);
	});
	Step([this, Test, Anchor, Editor]
	{
		TestTrue(TEXT("Position follows the changed origin"), Anchor->IsValid() && RailwayRouteOutline::DescribePosition(*Editor->Context(), (*Anchor)->GetActorLocation()).ToString().StartsWith(TEXT("52.000000 N")));
		const FScopedTransaction Transaction(INVTEXT("Delete anchor"));
		Test->World->EditorDestroyActor(Anchor->Get(), true);
	});
	Step([this, Editor] { TestTrue(TEXT("Deleted anchor is noticed"), HasIssue(TEXT("Level.NoAnchor"))); TestTrue(TEXT("Undo"), GEditor->UndoTransaction()); });
	Step([this, Editor] { TestNotNull(TEXT("Undo is noticed"), Editor->Context()->Anchor()); TestTrue(TEXT("Redo"), GEditor->RedoTransaction()); });
	// Landscapes from the corridor service count as terrain, those of another route do not.
	const auto Block = MakeShared<TWeakObjectPtr<ALandscape>>();
	const auto AddBlock = [Test](FName Route)
	{
		auto* Landscape = Test->World->SpawnActor<ALandscape>();
		Landscape->SetLandscapeGuid(FGuid::NewGuid());
		auto* Record = NewObject<URailwayGeoTerrainBlockComponent>(Landscape);
		Record->RouteDefinitionId = Route;
		Landscape->AddInstanceComponent(Record);
		Record->RegisterComponent();
		return Landscape;
	};
	const auto TerrainStatus = [Test, Editor]
	{
		const auto Row = RailwayRouteOutline::Find(Editor->Outline(), {RailwaySelection::Terrain, Test->Terrain->GetPathName()});
		return Row ? Row->Status.ToString() : FString();
	};
	Step([this, Editor, AddBlock]
	{
		TestTrue(TEXT("Redo is noticed"), HasIssue(TEXT("Level.NoAnchor")));
		AddBlock(TEXT("RailwayOtherRoute"));
	});
	Step([this, Test, Block, AddBlock]
	{
		TestTrue(TEXT("Terrain of another route does not count"), HasIssue(TEXT("Terrain.Empty")));
		*Block = AddBlock(Test->Route->DefinitionId);
	});
	Step([this, Test, Block, TerrainStatus]
	{
		TestFalse(TEXT("Generated landscape is noticed"), HasIssue(TEXT("Terrain.Empty")));
		TestEqual(TEXT("Generated landscape in the outliner"), TerrainStatus(), FString(TEXT("1 Landscape, made without a corridor")));
		Test->World->EditorDestroyActor(Block->Get(), true);
	});
	Step([this, Test, Editor, TerrainStatus]
	{
		TestTrue(TEXT("Deleted landscape is noticed"), HasIssue(TEXT("Terrain.Empty")));
		TestEqual(TEXT("No terrain in the outliner"), TerrainStatus(), FString(TEXT("no geodata")));
		Test->Terrain->RuntimeData = TSoftObjectPtr<URailwayTerrainDataAsset>(FSoftObjectPath(TEXT("/Game/RailwayMissing/Data.Data")));
		Test->Terrain->Sources.AddDefaulted_GetRef().Source = TSoftObjectPtr<URailwayGeoSourceDefinition>(FSoftObjectPath(TEXT("/Game/RailwayMissing/Source.Source")));
		Test->Terrain->Corridor.CentrelineSource = TEXT("RailwayMissingLine");
		Editor->RefreshSoon();
	});
	Step([this] { TestTrue(TEXT("Missing parts are listed"), HasIssue(TEXT("Terrain.DataMissing")) && HasIssue(TEXT("Terrain.SourceMissing")) && HasIssue(TEXT("Terrain.ReferenceMissing"))); });
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayRelease(Test));
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRailwayExpectEditable, FAutomationTestBase*, Test, bool, bExpected);
bool FRailwayExpectEditable::Update()
{
	FText Why;
	Test->TestEqual(bExpected ? TEXT("Editable after the game") : TEXT("Read-only during the game"), URailwayEditorSubsystem::Get()->CanEdit(Why), bExpected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEditorPieTest, "Railway.Editor.PlayInEditor", EditorTestFlags)
bool FRailwayEditorPieTest::RunTest(const FString&)
{
	const auto Test = MakeShared<FTestRoute>();
	Test->Place();
	FText Error;
	if (!TestTrue(TEXT("Open"), URailwayEditorSubsystem::Get()->OpenRoute(Test->Route.Get(), Error))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayExpectEditable(this, true));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(true));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayExpectEditable(this, false));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayExpectEditable(this, true));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayRelease(Test));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEditorModeTest, "Railway.Editor.Mode", EditorTestFlags)
bool FRailwayEditorModeTest::RunTest(const FString&)
{
	FTestRoute Test;
	auto* Anchor = Test.Place();
	auto* Editor = URailwayEditorSubsystem::Get();
	auto& Extensions = IRailwayEditorExtensions::Get();
	auto& Modes = GLevelEditorModeTools();
	FText Error;
	Editor->OpenRoute(Test.Route.Get(), Error);
	ON_SCOPE_EXIT
	{
		Extensions.UnregisterOwner(TestOwner);
		Modes.ActivateMode(FBuiltinEditorModes::EM_Default);
	};

	Modes.ActivateMode(URailwayEditorMode::ModeId);
	auto* Mode = Cast<URailwayEditorMode>(Modes.GetActiveScriptableMode(URailwayEditorMode::ModeId));
	if (!TestNotNull(TEXT("Railway Mode"), Mode)) return false;

	// Selection and focus behave as in Selection Mode.
	GEditor->SelectNone(true, true);
	Editor->Select({{RailwaySelection::Route, Test.Route->GetPathName()}});
	TestTrue(TEXT("F frames the route"), Mode->HasCustomViewportFocus() && Mode->ComputeCustomViewportFocus().IsInside(Anchor->GetActorLocation()));
	auto* Actor = Test.World->SpawnActor<AStaticMeshActor>();
	GEditor->SelectActor(Actor, true, true);
	TestTrue(TEXT("Actors can be selected"), Actor->IsSelected());
	TestFalse(TEXT("F frames the selected actor"), Mode->HasCustomViewportFocus());

	// A viewport tool: starts, and stops when it is blocked or its owner goes away.
	const auto Context = MakeShared<FBindingContext>(TEXT("RailwayEditorTest"), INVTEXT("Test"), NAME_None, FAppStyle::GetAppStyleSetName());
	TSharedPtr<FUICommandInfo> Command;
	FUICommandInfo::MakeCommandInfo(Context, Command, TEXT("TestTool"), INVTEXT("Test tool"), INVTEXT("Test tool"), FSlateIcon(), EUserInterfaceActionType::ToggleButton, FInputChord());
	ON_SCOPE_EXIT { FInputBindingManager::Get().RemoveInputCommand(Context, Command.ToSharedRef()); };
	FRailwayToolDescriptor Tool = Action(TEXT("TestTool"), TEXT("Route"));
	Tool.Execute = nullptr;
	Tool.Command = Command;
	Tool.Builder = [](UObject* Outer) -> UInteractiveToolBuilder* { return NewObject<USingleClickToolBuilder>(Outer); };
	const auto Start = [&Mode, &Tool]
	{
		Mode->Run(Tool.Id);
		Mode->GetInteractiveToolsContext()->Tick(GEditor->GetLevelViewportClients()[0], 0);
	};
	TestTrue(TEXT("Register while the mode is active"), Extensions.RegisterTool(TestOwner, Tool).IsValid());
	Start();
	TestTrue(TEXT("Tool runs"), Mode->IsRunning(Tool.Id));
	Editor->CloseRoute();
	TestFalse(TEXT("Closing the route stops the tool"), Mode->IsRunning(Tool.Id));
	Start();
	TestFalse(TEXT("No tool without a route"), Mode->IsRunning(Tool.Id));
	Editor->OpenRoute(Test.Route.Get(), Error);
	Start();
	TestTrue(TEXT("Tool runs again"), Mode->IsRunning(Tool.Id));
	Extensions.UnregisterOwner(TestOwner);
	TestFalse(TEXT("Removing the owner stops the tool"), Mode->IsRunning(Tool.Id));
	Extensions.RegisterTool(TestOwner, Tool);
	Mode->Run(Tool.Id);
	Editor->CloseRoute();
	Mode->GetInteractiveToolsContext()->Tick(GEditor->GetLevelViewportClients()[0], 0);
	Mode->ModeTick(0);
	TestFalse(TEXT("A start that was blocked in the same frame does not stay"), Mode->IsRunning(Tool.Id));
	Editor->OpenRoute(Test.Route.Get(), Error);
	Start();
	TestTrue(TEXT("Tool can be registered again"), Mode->IsRunning(Tool.Id));

	// Landscape Mode and Railway Mode replace each other.
	Modes.ActivateMode(FBuiltinEditorModes::EM_Landscape);
	TestTrue(TEXT("Landscape Mode only"), Modes.IsModeActive(FBuiltinEditorModes::EM_Landscape) && !Modes.IsModeActive(URailwayEditorMode::ModeId));
	Modes.ActivateMode(URailwayEditorMode::ModeId);
	TestTrue(TEXT("Railway Mode only"), Modes.IsModeActive(URailwayEditorMode::ModeId) && !Modes.IsModeActive(FBuiltinEditorModes::EM_Landscape));
	Mode = Cast<URailwayEditorMode>(Modes.GetActiveScriptableMode(URailwayEditorMode::ModeId));
	TestFalse(TEXT("No tool is left over"), !Mode || Mode->IsRunning(Tool.Id));

	// Input for the documentation: which planned keys does the engine already use?
	for (const FKey& Key : {EKeys::One, EKeys::Two, EKeys::Three, EKeys::C, EKeys::X, EKeys::Tab, EKeys::Enter, EKeys::Escape, EKeys::F, EKeys::I, EKeys::Delete})
		for (const FName Name : {FName("LevelEditor"), FName("LevelViewport"), FName("EditorViewport"), FName("MainFrame"), FName("GenericCommands"), FName("StandardToolCommands")})
			if (const auto Used = FInputBindingManager::Get().FindCommandInContext(Name, FInputChord(Key), false))
				AddInfo(FString::Printf(TEXT("Key %s is used by %s.%s"), *Key.ToString(), *Name.ToString(), *Used->GetCommandName().ToString()));
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FRailwayScreenshot, FAutomationTestBase*, Test);
bool FRailwayScreenshot::Update()
{
	const auto Window = FGlobalTabmanager::Get()->GetRootWindow();
	const auto Tabs = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
	for (const FName Id : {RailwayWorkspace::OutlinerTab, RailwayWorkspace::PropertiesTab, RailwayWorkspace::HeightProfileTab, RailwayWorkspace::ValidationTab})
	{
		const auto Tab = Tabs->FindExistingLiveTab(Id);
		if (!Test->TestTrue(TEXT("Panel stays open: ") + Id.ToString(), Tab.IsValid())) continue;
		const auto Holder = FSlateApplication::Get().FindWidgetWindow(Tab->GetContent());
		// A panel behind another tab is not part of the widget tree.
		if (Tab->IsForeground()) Test->TestTrue(TEXT("Panel is docked in the main window: ") + Id.ToString(), Window && Holder == Window);
		if (Id == RailwayWorkspace::OutlinerTab && !GUsingNullRHI) // without rendering, widgets have no size
		{
			const double Width = Tab->GetContent()->GetTickSpaceGeometry().GetLocalSize().X, Whole = Window->GetSizeInScreen().X;
			Test->TestTrue(FString::Printf(TEXT("Outliner is wide enough to read: %.0f of %.0f"), Width, Whole), Width >= .1 * Whole);
		}
	}
	FString File;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RailwayEditorScreenshot="), File)) return true;
	TArray<FColor> Pixels;
	FIntVector Size(0);
	if (!Test->TestTrue(TEXT("Screenshot"), Window && FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, Size))) return true;
	for (FColor& Pixel : Pixels) Pixel.A = 255;
	Test->TestTrue(TEXT("Screenshot saved"), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y)));
	return true;
}

namespace
{
TArray<FName> EveryPanel() { TArray<FName> Ids; for (const auto& P : RailwayWorkspace::AllPanels()) Ids.Add(P.Id); return Ids; }
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRailwayCloseWorkspace, FAutomationTestBase*, Test, TArray<FName>, OpenBefore);
bool FRailwayCloseWorkspace::Update()
{
	const auto Tabs = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
	for (const FName Id : EveryPanel())
	{
		const auto Tab = Tabs->FindExistingLiveTab(Id);
		if (!Tab && OpenBefore.Contains(Id)) RailwayWorkspace::ShowPanel(Id);
		if (Tab && !OpenBefore.Contains(Id)) Tab->RequestCloseTab();
	}
	GLevelEditorModeTools().ActivateMode(FBuiltinEditorModes::EM_Default);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEditorWorkspaceTest, "Railway.Editor.Workspace", EditorTestFlags)
bool FRailwayEditorWorkspaceTest::RunTest(const FString&)
{
	const auto Tabs = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
	if (!TestTrue(TEXT("Level editor"), Tabs.IsValid())) return false;
	const auto Test = MakeShared<FTestRoute>();
	Test->Place();
	const TArray<FName> Ids = EveryPanel();
	TArray<FName> OpenBefore;
	for (const FName Id : Ids)
		if (Tabs->FindExistingLiveTab(Id)) OpenBefore.Add(Id);

	const auto IsOpen = [&](std::initializer_list<FName> Wanted)
	{
		for (const FName Id : Ids) if (RailwayWorkspace::FindPanel(Id).IsValid() != (std::find(Wanted.begin(), Wanted.end(), Id) != Wanted.end())) return false;
		return true;
	};
	using namespace RailwayWorkspace;
	for (const FName Id : Ids) ClosePanel(Id);
	TestTrue(TEXT("Every panel can be closed"), IsOpen({}));
	RailwayWorkspace::Open(); // without a route
	TestTrue(TEXT("The first time the usual panels open, not Height Profile and Route Validation"), IsOpen({OutlinerTab, PropertiesTab, PlacementTab, SnappingTab}));
	ClosePanel(SnappingTab);
	TestTrue(TEXT("Closing one leaves the others"), IsOpen({OutlinerTab, PropertiesTab, PlacementTab}));
	RailwayWorkspace::Open();
	BringForward(SnappingTab);
	BringForward(HeightProfileTab);
	TestTrue(TEXT("What the user closed stays closed"), IsOpen({OutlinerTab, PropertiesTab, PlacementTab}));
	{
		auto* Menu = NewObject<UToolMenu>();
		FRailwayEditorModeToolkit::FillPanelMenu(Menu);
		const auto* Each = Menu->FindSection("RailwayPanels");
		if (TestTrue(TEXT("One entry for each panel"), Each && Each->Blocks.Num() == Ids.Num() && Ids.Num() == 6))
			for (int32 I = 0; I < Ids.Num(); ++I)
			{
				const FUIAction Action = FRailwayEditorModeToolkit::PanelAction(Ids[I]);
				const bool bOpen = FindPanel(Ids[I]).IsValid();
				TestEqual(TEXT("Entry: ") + Ids[I].ToString(), Each->Blocks[I].Name, Ids[I]);
				TestEqual(TEXT("Check mark: ") + Ids[I].ToString(), Action.GetCheckState() == ECheckBoxState::Checked, bOpen);
				if (bOpen && !FindPanel(Ids[I])->IsForeground())
				{
					Action.Execute();
					TestTrue(TEXT("Comes to the front: ") + Ids[I].ToString(), FindPanel(Ids[I]) && FindPanel(Ids[I])->IsForeground());
				}
				Action.Execute();
				TestEqual(TEXT("Click changes it: ") + Ids[I].ToString(), FindPanel(Ids[I]).IsValid(), !bOpen);
				TestEqual(TEXT("New check mark: ") + Ids[I].ToString(), Action.GetCheckState() == ECheckBoxState::Checked, !bOpen);
				Action.Execute();
				TestEqual(TEXT("And back: ") + Ids[I].ToString(), FindPanel(Ids[I]).IsValid(), bOpen);
			}
		const auto* All = Menu->FindSection("RailwayAllPanels");
		TestTrue(TEXT("Show All and Reset Railway Layout"), All && All->Blocks.Num() == 2);
	}
	{
		// Nothing gets lost: every tool is in a menu or on the toolbar, and buttons that hide say so.
		const auto& Tools = static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get());
		for (const TCHAR* Id : {TEXT("Railway.NewRoute"), TEXT("Railway.OpenRoute"), TEXT("Railway.ImportGeodata"), TEXT("Railway.GenerateLandscape"), TEXT("Railway.AddEnvironment"), TEXT("Railway.CloseRoute"), TEXT("Railway.ShowTracks")})
			TestTrue(FString(TEXT("In the menu Route: ")) + Id, Tools.FindTool(Id) && Tools.FindTool(Id)->bInMenu);
		for (const FName Id : {RailwayTools::Lay, RailwayTools::Select, RailwayTools::Edit, FName(TEXT("Railway.Check"))})
			TestTrue(TEXT("Always on the toolbar: ") + Id.ToString(), Tools.FindTool(Id) && !Tools.FindTool(Id)->bInMenu && !Tools.FindTool(Id)->bHideWhenOff);
		for (const TCHAR* Id : {TEXT("Railway.FinishTrack"), TEXT("Railway.CancelPlacement")})
			TestTrue(FString(TEXT("On the toolbar while track is laid: ")) + Id, Tools.FindTool(Id) && !Tools.FindTool(Id)->bInMenu && Tools.FindTool(Id)->bHideWhenOff);
		for (const auto& Tool : Tools.AllTools()) TestFalse(TEXT("Tooltip: ") + Tool.Id.ToString(), Tool.Tooltip.IsEmpty() || Tool.Name.IsEmpty());
	}
	auto* Editor = URailwayEditorSubsystem::Get();
	TestTrue(TEXT("Status without route"), FRailwayEditorModeToolkit::StatusText().ToString().Contains(TEXT("no route")));
	FText Error;
	Editor->OpenRoute(Test->Route.Get(), Error);
	Editor->Select({{RailwaySelection::Geo, Test->Geo->GetPathName()}});
	TestTrue(TEXT("Mode is active"), GLevelEditorModeTools().IsModeActive(URailwayEditorMode::ModeId));
	TestTrue(TEXT("Status names the route"), FRailwayEditorModeToolkit::StatusText().ToString().Contains(TEXT("Synthetic test route")));
	TestTrue(TEXT("Opening and selecting a route opens no panel"), IsOpen({OutlinerTab, PropertiesTab, PlacementTab}));
	RailwayWorkspace::ShowPanels();
	for (const FName Id : Ids)
	{
		TestTrue(TEXT("Panel is open: ") + Id.ToString(), Tabs->FindExistingLiveTab(Id).IsValid());
	}
	RailwayWorkspace::ShowPanels(); // again: no second copy, no error
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.f));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayScreenshot(this));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayCloseWorkspace(this, OpenBefore));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayRelease(Test));
	return true;
}
#endif

#include "RailwayWorkspace.h"
#include "RailwayEditorLog.h"
#include "Misc/ScopeExit.h"
#include "ScopedTransaction.h"
#include "ContentBrowserModule.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GeoLandscapeGenerator.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "Landscape.h"
#include "Containers/Ticker.h"
#include "Framework/Docking/LayoutExtender.h"
#include "Framework/Docking/TabManager.h"
#include "IContentBrowserSingleton.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "Interfaces/IMainFrameModule.h"
#include "Framework/Docking/LayoutService.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayEnvironment.h"
#include "RailwayRouteWizard.h"
#include "RailwayTrackDraft.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackTools.h"
#include "SRailwayGeodataPanel.h"
#include "SRailwayLandscapeWindow.h"
#include "SRailwayRouteWizard.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
/** SLevelEditor keeps this name to itself. A newer name only means that the check in ExtendLayout finds nothing. */
const FName LevelLayout = TEXT("LevelEditor_Layout_v1.8");

struct FPanel { FName Id; FText Title; FText Short; FText Tooltip; FName Icon; TSharedRef<SWidget> (*Make)(); };

TSharedPtr<FTabManager> LevelTabs() { return FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager(); }

TArray<FPanel> Panels()
{
	using namespace RailwayWorkspace;
	return {
		{OutlinerTab, LOCTEXT("OutlinerTab", "Route Outliner"), LOCTEXT("OutlinerTabShort", "Route"), LOCTEXT("OutlinerTip", "Parts of the open route."), TEXT("LevelEditor.Tabs.Outliner"), &MakeOutliner},
		{PropertiesTab, LOCTEXT("PropertiesTab", "Route Properties"), LOCTEXT("PropertiesTabShort", "Properties"), LOCTEXT("PropertiesTip", "Values of the selected part of the route."), TEXT("Icons.Settings"), &MakeProperties},
		{PlacementTab, LOCTEXT("PlacementTab", "Track Placement"), LOCTEXT("PlacementTabShort", "Place"), LOCTEXT("PlacementTip", "Geometry, height, construction and parallel tracks for Lay Track."), TEXT("Icons.Edit"), &MakePlacement},
		{SnappingTab, LOCTEXT("SnappingTab", "Track Snapping"), LOCTEXT("SnappingTabShort", "Snap"), LOCTEXT("SnappingTip2", "Track ends, grid and connections for Lay Track."), TEXT("EditorViewport.LocationGridSnap"), &MakeSnapping},
		{HeightProfileTab, LOCTEXT("ProfileTab", "Height Profile"), LOCTEXT("ProfileTabShort", "Profile"), LOCTEXT("ProfileTip2", "Heights, gradients and cant along the selected track."), TEXT("Icons.Layout"), &MakeHeightProfile},
		{ValidationTab, LOCTEXT("ValidationTab", "Route Validation"), LOCTEXT("ValidationTabShort", "Validation"), LOCTEXT("ValidationTip", "Problems of the open route and what to do about them."), TEXT("Icons.WarningWithColor"), &MakeValidation}};
}
}

void RailwayWorkspace::RegisterTabs()
{
	const TSharedRef<FWorkspaceItem> Group = WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory()->AddGroup(
		LOCTEXT("TabGroup", "Railway"), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Layout"));
	for (const FPanel& Panel : Panels())
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(Panel.Id, FOnSpawnTab::CreateLambda([Panel](const FSpawnTabArgs&)
			{
				const auto Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab).ToolTipText(FText::Format(LOCTEXT("PanelTip", "{0}\n{1}"), Panel.Title, Panel.Tooltip))[Panel.Make()];
				// Several tabs in a narrow column share its width evenly, whatever their labels are. The full title needs about 145 units.
				Tab->SetLabel(TAttribute<FText>::CreateLambda([Weak = TWeakPtr<SDockTab>(Tab), Panel]
				{
					const auto Self = Weak.Pin();
					const float Width = Self ? Self->GetTickSpaceGeometry().GetLocalSize().X : 0;
					return Width > 1 && Width < 145 ? Panel.Short : Panel.Title;
				}));
				// The beginning of a title says more than its two ends.
				Tab->SetTabLabelOverflowPolicy(ETextOverflowPolicy::Ellipsis);
				return Tab;
			}))
			.SetDisplayName(Panel.Title).SetTooltipText(Panel.Tooltip).SetGroup(Group)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), Panel.Icon));
}

void RailwayWorkspace::UnregisterTabs()
{
	for (const FPanel& Panel : Panels()) FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(Panel.Id);
}

void RailwayWorkspace::ExtendLayout(FLayoutExtender& Extender)
{
	const auto Add = [&Extender](FName Next, FName Tab)
	{
		Extender.ExtendLayout(Next, ELayoutExtensionPosition::After, FTabManager::FTab(Tab, ETabState::ClosedTab));
	};
	// The left column of a saved layout may be too narrow to read, so the outliner gets its own column next to the viewport.
	// Not if the user has moved it: the engine compares single tabs with the whole layout, but not what is added to a splitter.
	const FString Saved = FLayoutSaveRestore::LoadFromConfig(GEditorLayoutIni, FTabManager::NewLayout(LevelLayout)->AddArea(FTabManager::NewPrimaryArea()), EOutputCanBeNullptr::Never)->ToString();
	if (!Saved.Contains(OutlinerTab.ToString()))
		Extender.ExtendSplitter(LevelEditorTabIds::LevelEditorViewport, ESplitterExtensionOrientation::ParentHorizontalSplitter,
			[](TSharedRef<FTabManager::FSplitter> Splitter, TSharedRef<FTabManager::FLayoutNode> Viewport)
			{
				Splitter->InsertBefore(Viewport, FTabManager::NewStack()->SetSizeCoefficient(Viewport->GetSizeCoefficient() * .28f)->AddTab(OutlinerTab, ETabState::ClosedTab));
			});
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, PropertiesTab);
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, PlacementTab);
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, SnappingTab);
	Add(LevelEditorTabIds::Sequencer, HeightProfileTab);
	Add(LevelEditorTabIds::Sequencer, ValidationTab);
}

TArray<RailwayWorkspace::FPanelInfo> RailwayWorkspace::AllPanels()
{
	TArray<FPanelInfo> All;
	for (const FPanel& Panel : Panels()) All.Add({Panel.Id, Panel.Title, Panel.Tooltip, Panel.Icon});
	return All;
}

void RailwayWorkspace::ShowPanels()
{
	for (const FPanel& Panel : Panels())
		if (!FindPanel(Panel.Id)) ShowPanel(Panel.Id);
	for (const FName Id : {OutlinerTab, PropertiesTab, HeightProfileTab}) BringForward(Id);
}

void RailwayWorkspace::ShowPanel(FName Id)
{
	if (const auto Tabs = LevelTabs()) Tabs->TryInvokeTab(Id);
}

TSharedPtr<SDockTab> RailwayWorkspace::FindPanel(FName Id)
{
	const auto Tabs = LevelTabs();
	const auto Tab = Tabs ? Tabs->FindExistingLiveTab(Id) : nullptr;
	return Tab ? Tab : FGlobalTabmanager::Get()->FindExistingLiveTab(Id); // in a window of its own
}

void RailwayWorkspace::ClosePanel(FName Id)
{
	if (const auto Tab = FindPanel(Id)) Tab->RequestCloseTab();
}

void RailwayWorkspace::BringForward(FName Id)
{
	const auto Tab = FindPanel(Id);
	if (Tab && !Tab->IsForeground()) Tab->ActivateInParent(ETabActivationCause::SetDirectly);
}

void RailwayWorkspace::ShowSelected()
{
	// Lay Track stays on after Finish; only a chain that is being laid keeps its settings in front.
	const auto* Tool = URailwayLayTrackTool::Active();
	if ((Tool && Tool->Laying() && Tool->Laying()->IsActive()) || !URailwayEditorSubsystem::Get()->Selection().ContainsByPredicate(&RailwayTrackSelection::IsTrackItem)) return;
	BringForward(PropertiesTab); // the keyboard stays, so that Del and Ctrl + click go on in the viewport or the outliner
}

void RailwayWorkspace::Open()
{
	GLevelEditorModeTools().ActivateMode(URailwayEditorMode::ModeId);
	// Closed panels stay closed. Without any panel the command would seem to do nothing.
	if (Panels().ContainsByPredicate([](const FPanel& Panel) { return FindPanel(Panel.Id).IsValid(); })) return;
	for (const FName Id : {OutlinerTab, PlacementTab, SnappingTab, PropertiesTab}) ShowPanel(Id);
}

void RailwayWorkspace::NewRoute() { SRailwayRouteWizard::Open(); }
void RailwayWorkspace::ImportGeodata() { SRailwayGeodataWindow::Open(); }
void RailwayWorkspace::GenerateLandscape() { SRailwayLandscapeWindow::Open(); }

void RailwayWorkspace::AddEnvironment()
{
	if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("LightPlaying", "Stop Play In Editor first."));
		return;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const auto Before = RailwayEnvironment::Inspect(World);
	const FText Lines = FText::Join(INVTEXT("\n\n"), Before.Describe());
	if (Before.Missing().IsEmpty()) { FMessageDialog::Open(EAppMsgType::Ok, Lines); return; }
	if (FMessageDialog::Open(EAppMsgType::OkCancel, FText::Format(LOCTEXT("AddLight", "{0}\n\nThe new actors are saved in the folder 'Environment' of the level. They are normal Unreal actors that you can change or delete."), Lines)) != EAppReturnType::Ok) return;
	TArray<FString> Packages;
	FText Error;
	FScopedTransaction Transaction(LOCTEXT("AddLightUndo", "Add Light and Sky"));
	if (RailwayEnvironment::Create(World, Packages, Error)) return;
	Transaction.Cancel();
	FMessageDialog::Open(EAppMsgType::Ok, Error);
}

bool RailwayWorkspace::ShowTerrain(FName RouteId, const FVector& Place)
{
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const auto* Frames = UWorld::GetSubsystem<URailwayGeoSubsystem>(World);
	const TOptional<FTransform> RouteToWorld = Frames ? Frames->GetRouteToWorld(RouteId) : TOptional<FTransform>();
	auto Blocks = FRailwayLandscapeGenerator::FindBlocks(World, RouteId);
	if (!RouteToWorld || Blocks.IsEmpty()) return false;
	const FVector2D Origin = FVector2D(RouteToWorld->InverseTransformPosition(Place)) / 100;
	const auto Distance = [&Origin](const ALandscape& L) { return FRailwayLandscapeGenerator::BlockRouteBox(L).ComputeSquaredDistanceToPoint(Origin); };
	Blocks.Sort([&](const ALandscape& A, const ALandscape& B) { return Distance(A) < Distance(B); });
	constexpr int32 MaxLoaded = 4; // the rest of the route stays unloaded
	Blocks.SetNum(FMath::Min(Blocks.Num(), MaxLoaded));
	FRailwayLandscapeGenerator::LoadBlocks(World, Blocks);
	FBox Box(ForceInit);
	for (const ALandscape* L : Blocks)
		for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
			if (It->GetOriginalLandscapeGuid() == L->GetOriginalLandscapeGuid()) Box += It->GetComponentsBoundingBox(true);
	if (!Box.IsValid) return false;
	// From the south-west above the terrain, close enough to see its shape
	const FVector From = Box.GetCenter() + FVector(-.55, -.25, .35) * FMath::Max(Box.GetSize().X, Box.GetSize().Y);
	for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
		if (Client && Client->IsPerspective())
		{
			Client->SetViewLocation(From);
			Client->SetViewRotation((Box.GetCenter() - From).Rotation());
		}
	// A viewport without real-time drawing would keep the first picture, made before all heights have reached the GPU.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Left = 12](float) mutable
	{
		if (IsEngineExitRequested() || !GEditor) return false;
		GEditor->RedrawLevelEditingViewports(true);
		return --Left > 0;
	}), .5f);
	return true;
}

TFunction<EAppReturnType::Type(const FText&)> RailwayWorkspace::Answer;
TFunction<bool()> RailwayWorkspace::SaveDialog;

namespace
{
EAppReturnType::Type Ask(EAppMsgType::Type Buttons, EAppReturnType::Type Default, const FText& Text)
{
	return RailwayWorkspace::Answer ? RailwayWorkspace::Answer(Text) : FMessageDialog::Open(Buttons, Default, Text);
}
}

namespace
{
/** Left: outliners. Right: values. Below the viewport: height profile, validation and content browser, closed at first. */
TSharedRef<FTabManager::FLayout> RailwayLayout(FName Name)
{
	using namespace RailwayWorkspace;
	const auto Open = ETabState::OpenedTab, Closed = ETabState::ClosedTab;
	// One horizontal splitter around the viewport. VerticalToolbar, BottomLeftPanel and PlacementBrowser are the places that other modes look for.
	return FTabManager::NewLayout(Name)->AddArea(FTabManager::NewPrimaryArea()->SetOrientation(Orient_Horizontal)->SetExtensionId("TopLevelArea")
		->Split(FTabManager::NewStack()->SetSizeCoefficient(.1f)->SetHideTabWell(true)->SetExtensionId("VerticalToolbar"))
		->Split(FTabManager::NewSplitter()->SetSizeCoefficient(.2f)->SetOrientation(Orient_Vertical)
			->Split(FTabManager::NewStack()->SetSizeCoefficient(.5f)->AddTab(LevelEditorTabIds::PlacementBrowser, Closed))
			->Split(FTabManager::NewStack()->SetSizeCoefficient(.5f)->SetExtensionId("BottomLeftPanel")))
		->Split(FTabManager::NewStack()->SetSizeCoefficient(.16f)
			->AddTab(OutlinerTab, Open)->AddTab(LevelEditorTabIds::LevelEditorSceneOutliner, Open)->AddTab(LevelEditorTabIds::LevelEditorLayerBrowser, Closed)
			->SetForegroundTab(OutlinerTab))
		->Split(FTabManager::NewSplitter()->SetSizeCoefficient(.61f)->SetOrientation(Orient_Vertical)
			->Split(FTabManager::NewStack()->SetSizeCoefficient(.65f)->SetHideTabWell(true)->AddTab(LevelEditorTabIds::LevelEditorViewport, Open))
			->Split(FTabManager::NewStack()->SetSizeCoefficient(.35f)
				->AddTab(HeightProfileTab, Closed)->AddTab(ValidationTab, Closed)->AddTab("ContentBrowserTab1", Closed)
				->AddTab(LevelEditorTabIds::Sequencer, Closed)->AddTab(LevelEditorTabIds::OutputLog, Closed)))
		->Split(FTabManager::NewStack()->SetSizeCoefficient(.23f)
			->AddTab(PropertiesTab, Open)->AddTab(PlacementTab, Open)->AddTab(SnappingTab, Open)
			->AddTab(LevelEditorTabIds::LevelEditorSelectionDetails, Open)->AddTab(LevelEditorTabIds::WorldSettings, Closed)
			->SetForegroundTab(PropertiesTab)));
}

}

namespace
{
/**
 * The engine marks the area of the main window only when it saves an arrangement that is on the screen, and it ignores a saved one
 * without that mark. The first area is the one of the main window here.
 */
TSharedPtr<FTabManager::FLayout> WithMainArea(const TSharedRef<FTabManager::FLayout>& Made)
{
	const auto Marked = FTabManager::FLayout::NewFromString(Made->ToString().Replace(TEXT("\"PrimaryAreaIndex\": -1"), TEXT("\"PrimaryAreaIndex\": 0")));
	return Marked && Marked->GetPrimaryArea().IsValid() ? Marked : nullptr;
}

bool bArranging = false;

bool CanArrange(FText& Error)
{
	if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress()) Error = LOCTEXT("ResetPlaying", "The windows cannot be arranged while the game is running. Stop Play In Editor first.");
	else if (FRailwayTrackDraft::Get().IsActive()) Error = LOCTEXT("ResetDraft", "A change of the track is not applied yet. Press Apply or Cancel first.");
	// Their windows would be closed without their questions, also while they create, import or roll back.
	else if (SRailwayRouteWizard::Current()) Error = LOCTEXT("ResetWizard", "The window New Route is open. Finish there or close it, then arrange the windows.");
	else if (SRailwayGeodataWindow::Current()) Error = LOCTEXT("ResetGeodata", "The window Import Geodata is open. Finish there or close it, then arrange the windows.");
	else if (SRailwayLandscapeWindow::Current()) Error = LOCTEXT("ResetLandscape", "The window Generate Landscape is open. Finish there or close it, then arrange the windows.");
	else return true;
	return false;
}

void NotArranged(const FText& Why)
{
	UE_LOG(LogRailwayEditor, Warning, TEXT("The windows were not arranged: %s"), *Why.ToString());
	RailwayTrackSelection::Tell(Why);
}

void BuildWindows(const RailwayWorkspace::FMakeLayout& Make)
{
	// A few frames have passed since the user asked for it.
	FText Error;
	if (!CanArrange(Error)) return NotArranged(Error);
	const auto Tabs = LevelTabs();
	if (!Tabs) return;
	const auto Layout = WithMainArea(Make(Tabs->PersistLayout()->GetLayoutName()));
	if (!Layout)
	{
		return NotArranged(LOCTEXT("ResetRefused", "The engine did not accept the arrangement of the windows. Nothing was changed; restart the editor and try again."));
	}
	// A panel in a window of its own is remembered elsewhere and would come back twice.
	for (const FPanel& Panel : Panels()) RailwayWorkspace::ClosePanel(Panel.Id);
	FGlobalTabmanager::Get()->SaveAllVisualState();
	FLayoutSaveRestore::SaveToConfig(GEditorLayoutIni, Layout.ToSharedRef());
	GConfig->Flush(false, GEditorLayoutIni);

	auto* Assets = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	const bool bAssets = Assets && !Assets->GetAllEditedAssets().IsEmpty();
	TOptional<bool> Restore;
	if (bAssets)
	{
		Assets->SaveOpenAssetEditors(true);
		Restore = Assets->GetAutoRestoreAndDisableSavingOverride();
		Assets->SetAutoRestoreAndDisableSavingOverride(true);
	}
	FGlobalTabmanager::Get()->SetCanSavePersistentLayouts(false); // closing the old window would save the old arrangement
	FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").RecreateDefaultMainFrame(false, false);
	FGlobalTabmanager::Get()->SetCanSavePersistentLayouts(true);
	if (bAssets)
	{
		Assets->RestorePreviouslyOpenAssets();
		Assets->SetAutoRestoreAndDisableSavingOverride(Restore);
	}
}
}

void RailwayWorkspace::ApplyLayout(FMakeLayout Make)
{
	// The parts of a mode belong to the window that is closed. The engine ends a mode one or more frames after it was asked to, and a
	// mode that is started again before that would still use the old window. So: end it, wait, build the windows, start it again.
	if (bArranging) return;
	bArranging = true;
	auto& Modes = GLevelEditorModeTools();
	const TWeakObjectPtr<URailwayEditorMode> Mode = Cast<URailwayEditorMode>(Modes.GetActiveScriptableMode(URailwayEditorMode::ModeId));
	Modes.ActivateDefaultMode();
	Modes.DeactivateMode(URailwayEditorMode::ModeId);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Make = MoveTemp(Make), Mode, bMode = Mode.IsValid(), Frames = 0](float) mutable
	{
		if (IsEngineExitRequested() || !GEditor) return false;
		const bool bEnded = !Mode.IsValid() || !Mode->HasToolkit();
		if (++Frames < 3 || (!bEnded && Frames < 120)) return true;
		if (bEnded) BuildWindows(Make);
		else NotArranged(LOCTEXT("ResetMode", "The windows were not arranged, because Railway Mode did not end. Choose another mode and try again."));
		bArranging = false;
		if (bMode) FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			if (!IsEngineExitRequested() && GEditor) GLevelEditorModeTools().ActivateMode(URailwayEditorMode::ModeId);
			return false;
		}), .1f);
		return false;
	}));
}

bool RailwayWorkspace::ResetLayout(FText& Error)
{
	if (!CanArrange(Error)) return false;
	ApplyLayout(&RailwayLayout);
	return true;
}

void RailwayWorkspace::AskToResetLayout()
{
	FText Error;
	if (!CanArrange(Error)) { Ask(EAppMsgType::Ok, EAppReturnType::Ok, Error); return; }
	if (Ask(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("ResetAsk3", "Arrange the windows of the level editor for work on routes?\n\nLeft: Route Outliner and Outliner. Right: Route Properties, Track Placement, Track Snapping and Details. Height Profile, Route Validation and Content Browser are closed and open below the viewport.\n\nYour present arrangement is replaced. To keep it, press No and save it first with Window > Save Layout. Routes, tracks and levels are not changed.\n\nAll other windows are closed. Editors of saved assets open again; save new assets first.")) != EAppReturnType::Yes) return;
	if (!ResetLayout(Error)) Ask(EAppMsgType::Ok, EAppReturnType::Ok, Error);
}

bool RailwayWorkspace::AskAboutLevelChanges()
{
	if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("Playing", "This is not possible while the game is running. Stop Play In Editor first."));
		return false;
	}
	if (RailwayWizard::UnsavedLevelPackages().IsEmpty()) return true;
	const FString Level = GEditor->GetEditorWorldContext().World()->GetPackage()->GetName();
	// The normal dialog of the editor: save, do not save or cancel.
	if (!(SaveDialog ? SaveDialog() : FEditorFileUtils::SaveDirtyPackages(true, true, false))) return false;
	if (RailwayWizard::UnsavedLevelPackages().IsEmpty()) return true;
	if (Ask(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("Discard", "The open level still has unsaved changes. Discard them and continue? This cannot be undone.")) != EAppReturnType::Yes) return false;
	if (FPackageName::DoesPackageExist(Level)) UEditorLoadingAndSavingUtils::LoadMap(Level);
	else UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return RailwayWizard::UnsavedLevelPackages().IsEmpty();
}

void RailwayWorkspace::ChooseRoute()
{
	FOpenAssetDialogConfig Config;
	Config.DialogTitleOverride = LOCTEXT("ChooseRoute", "Open route");
	Config.DefaultPath = TEXT("/Game");
	Config.AssetClassNames.Add(URailwayRouteDefinition::StaticClass()->GetClassPathName());
	const TArray<FAssetData> Chosen = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().CreateModalOpenAssetDialog(Config);
	if (Chosen.IsEmpty()) return;
	OpenRoute(Cast<URailwayRouteDefinition>(Chosen[0].GetAsset()));
}

bool RailwayWorkspace::OpenRoute(URailwayRouteDefinition* Route)
{
	auto* Editor = URailwayEditorSubsystem::Get();
	const TStrongObjectPtr<URailwayRouteDefinition> Keep(Route); // the asset must survive the change of the level
	// The engine ends every mode when it loads a level. The mode has the tools and the status line with the coordinates of the camera.
	const bool bWasActive = GLevelEditorModeTools().IsModeActive(URailwayEditorMode::ModeId);
	ON_SCOPE_EXIT
	{
		const bool bOpened = Route && Editor->Context() && Editor->Context()->Route == Route;
		if ((bOpened || bWasActive) && !GLevelEditorModeTools().IsModeActive(URailwayEditorMode::ModeId))
			GLevelEditorModeTools().ActivateMode(URailwayEditorMode::ModeId);
	};
	FText Error;
	FString Level;
	bool bAssign = false;
	if (IsValid(Route))
	{
		Level = URailwayEditorSubsystem::LevelOf(*Route);
		if (Level.IsEmpty())
			if (const auto Found = URailwayEditorSubsystem::FindLevels(*Route); Found.Num() == 1)
			{
				const auto Choice = Ask(EAppMsgType::YesNoCancel, EAppReturnType::Cancel, FText::Format(LOCTEXT("OfferLevel", "The route '{0}' has no level yet, but the level {1} contains it.\n\nOpen this level and assign it to the route? The route asset is changed and has to be saved afterwards. 'No' opens the route without its level."),
					Route->DisplayName, FText::FromString(Found[0])));
				if (Choice == EAppReturnType::Cancel) return false;
				bAssign = Choice == EAppReturnType::Yes;
				if (bAssign) Level = Found[0];
			}
		const UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!Level.IsEmpty() && (!World || World->GetPackage()->GetName() != Level) && FPackageName::DoesPackageExist(Level) && !AskAboutLevelChanges()) return false;
	}
	if (!Editor->OpenRouteWithLevel(Route, Error, Level))
	{
		Ask(EAppMsgType::Ok, EAppReturnType::Ok, Error);
		return IsValid(Route) && Editor->OpenRoute(Route, Error); // so that the user can correct it in Route Properties
	}
	if (bAssign && !Editor->AssignOpenLevel(Route, Error)) Ask(EAppMsgType::Ok, EAppReturnType::Ok, Error);
	return true;
}

void RailwayWorkspace::FocusPlace(const FVector& World)
{
	constexpr double HalfSizeCm = 5000;
	GEditor->MoveViewportCamerasToBox(FBox::BuildAABB(World, FVector(HalfSizeCm)), true);
}

#undef LOCTEXT_NAMESPACE

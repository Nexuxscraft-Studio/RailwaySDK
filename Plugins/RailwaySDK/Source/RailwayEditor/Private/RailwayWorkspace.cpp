#include "RailwayWorkspace.h"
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
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayEnvironment.h"
#include "RailwayRouteWizard.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackTools.h"
#include "SRailwayGeodataPanel.h"
#include "SRailwayLandscapeWindow.h"
#include "SRailwayRouteWizard.h"
#include "Styling/AppStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
struct FPanel { FName Id; FText Title; FText Tooltip; FName Icon; TSharedRef<SWidget> (*Make)(); };

bool Contains(const TSharedRef<FTabManager::FLayoutNode>& Node, FName Tab)
{
	if (const auto Stack = Node->AsStack())
		return Stack->GetTabs().ContainsByPredicate([Tab](const FTabManager::FTab& T) { return T.TabId.TabType == Tab; });
	if (const auto Splitter = Node->AsSplitter())
		for (const auto& Child : Splitter->GetChildNodes())
			if (Contains(Child, Tab)) return true;
	return false;
}

TArray<FPanel> Panels()
{
	using namespace RailwayWorkspace;
	return {
		{OutlinerTab, LOCTEXT("OutlinerTab", "Route Outliner"), LOCTEXT("OutlinerTip", "Parts of the open route."), TEXT("LevelEditor.Tabs.Outliner"), &MakeOutliner},
		{PropertiesTab, LOCTEXT("PropertiesTab", "Route Properties"), LOCTEXT("PropertiesTip", "Values of the selected part of the route."), TEXT("LevelEditor.Tabs.Details"), &MakeProperties},
		{PlacementTab, LOCTEXT("PlacementTab", "Track Placement"), LOCTEXT("PlacementTip", "Geometry, height, construction and parallel tracks for Lay Track."), TEXT("Icons.Edit"), &MakePlacement},
		{SnappingTab, LOCTEXT("SnappingTab", "Track Snapping"), LOCTEXT("SnappingTip", "Terrain, track ends, grid and connections for Lay Track."), TEXT("EditorViewport.LocationGridSnap"), &MakeSnapping},
		{HeightProfileTab, LOCTEXT("ProfileTab", "Height Profile"), LOCTEXT("ProfileTip", "Terrain and track heights along a track."), TEXT("Icons.Layout"), &MakeHeightProfile},
		{ValidationTab, LOCTEXT("ValidationTab", "Route Validation"), LOCTEXT("ValidationTip", "Problems of the open route and what to do about them."), TEXT("Icons.WarningWithColor"), &MakeValidation}};
}
}

void RailwayWorkspace::RegisterTabs()
{
	const TSharedRef<FWorkspaceItem> Group = WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory()->AddGroup(
		LOCTEXT("TabGroup", "Railway"), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Layout"));
	for (const FPanel& Panel : Panels())
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(Panel.Id, FOnSpawnTab::CreateLambda([Make = Panel.Make](const FSpawnTabArgs&)
			{
				return SNew(SDockTab).TabRole(ETabRole::NomadTab)[Make()];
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
	Extender.ExtendSplitter(LevelEditorTabIds::LevelEditorViewport, ESplitterExtensionOrientation::ParentHorizontalSplitter,
		[](TSharedRef<FTabManager::FSplitter> Splitter, TSharedRef<FTabManager::FLayoutNode> Viewport)
		{
			if (Contains(Splitter, OutlinerTab)) return;
			Splitter->InsertBefore(Viewport, FTabManager::NewStack()->SetSizeCoefficient(Viewport->GetSizeCoefficient() * .28f)->AddTab(OutlinerTab, ETabState::ClosedTab));
		});
	// The height profile needs the width of the viewport and room of its own below it.
	Extender.ExtendSplitter(LevelEditorTabIds::LevelEditorViewport, ESplitterExtensionOrientation::ParentVerticalSplitter,
		[](TSharedRef<FTabManager::FSplitter> Splitter, TSharedRef<FTabManager::FLayoutNode> Viewport)
		{
			if (Contains(Splitter, HeightProfileTab)) return;
			Splitter->InsertAfter(Viewport, FTabManager::NewStack()->SetSizeCoefficient(Viewport->GetSizeCoefficient() * .7f)->AddTab(HeightProfileTab, ETabState::ClosedTab));
		});
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, PropertiesTab);
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, PlacementTab);
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, SnappingTab);
	Add(LevelEditorTabIds::Sequencer, ValidationTab);
}

void RailwayWorkspace::ShowPanels()
{
	for (const FPanel& Panel : Panels()) ShowPanel(Panel.Id); // Validation is last and stays in front
}

void RailwayWorkspace::ShowPanel(FName Id)
{
	if (const auto Tabs = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()) Tabs->TryInvokeTab(Id);
}

void RailwayWorkspace::ShowSelected()
{
	// Lay Track stays on after Finish; only a chain that is being laid keeps its settings in front.
	const auto* Tool = URailwayLayTrackTool::Active();
	if ((Tool && Tool->Laying() && Tool->Laying()->IsActive()) || !URailwayEditorSubsystem::Get()->Selection().ContainsByPredicate(&RailwayTrackSelection::IsTrackItem)) return;
	const auto Tabs = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
	const auto Tab = Tabs ? Tabs->FindExistingLiveTab(PropertiesTab) : nullptr;
	// The keyboard stays where it is, so that Del and Ctrl + click go on in the viewport or the outliner.
	if (Tab && !Tab->IsForeground()) Tab->ActivateInParent(ETabActivationCause::SetDirectly);
}

void RailwayWorkspace::Open()
{
	GLevelEditorModeTools().ActivateMode(URailwayEditorMode::ModeId);
	ShowPanels();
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

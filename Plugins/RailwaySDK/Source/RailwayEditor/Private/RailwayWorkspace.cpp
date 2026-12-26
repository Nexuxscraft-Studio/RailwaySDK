#include "RailwayWorkspace.h"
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
#include "SRailwayGeodataPanel.h"
#include "SRailwayLandscapeWindow.h"
#include "SRailwayRouteWizard.h"
#include "Styling/AppStyle.h"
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
	Add(LevelEditorTabIds::LevelEditorSelectionDetails, PropertiesTab);
	Add(LevelEditorTabIds::Sequencer, HeightProfileTab);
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
	if (!FEditorFileUtils::SaveDirtyPackages(true, true, false)) return false;
	if (RailwayWizard::UnsavedLevelPackages().IsEmpty()) return true;
	if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("Discard", "The open level still has unsaved changes. Discard them and continue? This cannot be undone.")) != EAppReturnType::Yes) return false;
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
	FText Error;
	if (!URailwayEditorSubsystem::Get()->OpenRoute(Cast<URailwayRouteDefinition>(Chosen[0].GetAsset()), Error))
		FMessageDialog::Open(EAppMsgType::Ok, Error);
}

void RailwayWorkspace::FocusPlace(const FVector& World)
{
	constexpr double HalfSizeCm = 5000;
	GEditor->MoveViewportCamerasToBox(FBox::BuildAABB(World, FVector(HalfSizeCm)), true);
}

#undef LOCTEXT_NAMESPACE

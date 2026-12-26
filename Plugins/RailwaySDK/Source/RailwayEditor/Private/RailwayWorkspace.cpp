#include "RailwayWorkspace.h"
#include "ContentBrowserModule.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Framework/Docking/LayoutExtender.h"
#include "Framework/Docking/TabManager.h"
#include "IContentBrowserSingleton.h"
#include "LevelEditor.h"
#include "Misc/MessageDialog.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorSubsystem.h"
#include "SRailwayGeodataPanel.h"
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

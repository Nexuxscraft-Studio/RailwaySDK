#include "Framework/Docking/LayoutExtender.h"
#include "IRailwayEditorExtensions.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayDraftBar.h"
#include "RailwayProfileTerrain.h"
#include "Misc/CoreDelegates.h"
#include "PropertyEditorModule.h"
#include "RailwayDefinitions.h"
#include "RailwayRouteDetails.h"
#include "RailwayTrackDetails.h"
#include "RailwayRouteOutline.h"
#include "RailwayTrackTools.h"
#include "RailwayWorkspace.h"
#include "SRailwayGeodataPanel.h"
#include "SRailwayLandscapeWindow.h"
#include "SRailwayRouteWizard.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
const FName BuiltInOwner = TEXT("RailwayEditor");
const FName TrackClass = TEXT("RailwayTrackProperties"), RouteClass = TEXT("RailwayRouteDefinition"); // a name, because classes may be gone at shutdown

FSlateIcon Icon(FName Name) { return FSlateIcon(FAppStyle::GetAppStyleSetName(), Name); }

/** The workspace uses its own extension points for everything it offers itself. */
void RegisterBuiltIn()
{
	auto& Extensions = IRailwayEditorExtensions::Get();
	Extensions.RegisterArea(BuiltInOwner, TEXT("Route"), LOCTEXT("RouteArea", "Route"), 0);
	Extensions.RegisterArea(BuiltInOwner, TEXT("Validation"), LOCTEXT("ValidationArea", "Validation"), 1000);

	const auto Always = [](const FRailwayRouteContext*, FText&) { return true; };
	const auto WithRoute = [](const FRailwayRouteContext* Context, FText& WhyNot)
	{
		if (!Context) WhyNot = LOCTEXT("NeedsRoute", "Open a route first.");
		return Context != nullptr;
	};
	FRailwayToolDescriptor Tool;
	Tool.Area = TEXT("Route");
	Tool.Id = TEXT("Railway.NewRoute");
	Tool.Name = LOCTEXT("New", "New Route");
	Tool.Tooltip = LOCTEXT("NewTip", "Create a route with its assets and level, step by step.");
	Tool.Icon = Icon("Icons.Plus");
	Tool.bInMenu = true;
	Tool.CanRun = Always;
	Tool.Execute = [] { RailwayWorkspace::NewRoute(); };
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Tool.Id = TEXT("Railway.OpenRoute");
	Tool.Order = 1;
	Tool.Name = LOCTEXT("Open", "Open Route");
	Tool.Tooltip = LOCTEXT("OpenTip", "Choose the route to work on. Its level is opened as well.");
	Tool.Icon = Icon("Icons.FolderOpen");
	Tool.CanRun = Always;
	Tool.Execute = [] { RailwayWorkspace::ChooseRoute(); };
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Tool.Id = TEXT("Railway.ImportGeodata");
	Tool.Name = LOCTEXT("Geodata", "Import Geodata");
	Tool.Tooltip = LOCTEXT("GeodataTip", "Add a reference line and elevation data to the open route. The files are checked first.");
	Tool.Icon = Icon("Icons.Import");
	Tool.CanRun = WithRoute;
	Tool.Execute = [] { RailwayWorkspace::ImportGeodata(); };
	Tool.Order = 2;
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Tool.Id = TEXT("Railway.GenerateLandscape");
	Tool.Name = LOCTEXT("Landscape", "Generate Landscape");
	Tool.Tooltip = LOCTEXT("LandscapeTip", "Generate or update the terrain of the open route from its elevation data. You see the extent first.");
	Tool.Icon = Icon("LevelEditor.LandscapeMode");
	Tool.CanRun = WithRoute;
	Tool.Execute = [] { RailwayWorkspace::GenerateLandscape(); };
	Tool.Order = 3;
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Tool.Id = TEXT("Railway.AddEnvironment");
	Tool.Name = LOCTEXT("Environment", "Add Light and Sky");
	Tool.Tooltip = LOCTEXT("EnvironmentTip", "Add the parts of a simple light and sky that the open level does not have. Existing actors are not changed.");
	Tool.Icon = Icon("ClassIcon.DirectionalLight");
	Tool.CanRun = Always;
	Tool.Execute = [] { RailwayWorkspace::AddEnvironment(); };
	Tool.Order = 4;
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Tool.Id = TEXT("Railway.CloseRoute");
	Tool.Name = LOCTEXT("Close", "Close Route");
	Tool.Tooltip = LOCTEXT("CloseTip", "Close the route. Assets and level stay as they are.");
	Tool.Icon = Icon("Icons.X");
	Tool.CanRun = WithRoute;
	Tool.Execute = [] { URailwayEditorSubsystem::Get()->CloseRoute(); };
	Tool.Order = 6; // 5 is Show Missing Tracks
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Tool.bInMenu = false;
	Tool.Area = TEXT("Validation");
	Tool.Id = TEXT("Railway.Check");
	Tool.Name = LOCTEXT("Check", "Check Route");
	Tool.Tooltip = LOCTEXT("CheckTip2", "Check the route and show the results in Route Validation.");
	Tool.Icon = Icon("Icons.Validate");
	Tool.CanRun = WithRoute;
	Tool.Execute = []
	{
		URailwayEditorSubsystem::Get()->Refresh();
		RailwayWorkspace::ShowPanel(RailwayWorkspace::ValidationTab);
	};
	Tool.Order = 0;
	Extensions.RegisterTool(BuiltInOwner, Tool);

	Extensions.RegisterValidator(BuiltInOwner, TEXT("Railway.Route"), &RailwayRouteOutline::Validate);
	RailwayTools::Register(BuiltInOwner);
}
}

class FRailwayEditorModule final : public IModuleInterface
{
	virtual void StartupModule() override
	{
		RegisterBuiltIn();
		if (IsRunningCommandlet()) return;
		RailwayWorkspace::RegisterTabs();
		RailwayDraftBar::Start();
		BeforeExit = FCoreDelegates::OnEnginePreExit.AddStatic(&FRailwayProfileTerrain::WaitForAll);
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").RegisterCustomClassLayout(RouteClass, FOnGetDetailCustomizationInstance::CreateLambda([] { return MakeShared<FRailwayRouteDetails>(); }));
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").RegisterCustomClassLayout(TrackClass, FOnGetDetailCustomizationInstance::CreateLambda([] { return MakeShared<FRailwayTrackDetails>(); }));
		LayoutHandle = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").OnRegisterLayoutExtensions().AddStatic(&RailwayWorkspace::ExtendLayout);
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([this]
		{
			FToolMenuOwnerScoped MenuOwner(this);
			FToolMenuSection& Section = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools")->FindOrAddSection("Railway", LOCTEXT("MenuSection", "Railway"));
			Section.AddMenuEntry("RailwayWorkspace", LOCTEXT("OpenWorkspace", "Open Railway Workspace"),
				LOCTEXT("OpenWorkspaceTip", "Activate Railway Mode. Panels stay as you left them; if none is open, the usual ones are shown."), Icon("Icons.Layout"),
				FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::Open))).InsertPosition = FToolMenuInsert(NAME_None, EToolMenuInsertType::First);
			Section.AddMenuEntry("RailwayNewRoute", LOCTEXT("NewRouteMenu", "New Route..."),
				LOCTEXT("NewRouteMenuTip", "Create a route with its assets and level, step by step."), Icon("Icons.Plus"),
				FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::NewRoute))).InsertPosition = FToolMenuInsert("RailwayWorkspace", EToolMenuInsertType::After);
			Section.AddMenuEntry("RailwayImportGeodata", LOCTEXT("GeodataMenu", "Import Geodata..."),
				LOCTEXT("GeodataMenuTip", "Add a reference line and elevation data to the open route."), Icon("Icons.Import"),
				FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::ImportGeodata))).InsertPosition = FToolMenuInsert("RailwayNewRoute", EToolMenuInsertType::After);
			Section.AddMenuEntry("RailwayGenerateLandscape", LOCTEXT("LandscapeMenu", "Generate Landscape..."),
				LOCTEXT("LandscapeMenuTip", "Generate or update the terrain of the open route from its elevation data."), Icon("LevelEditor.LandscapeMode"),
				FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::GenerateLandscape))).InsertPosition = FToolMenuInsert("RailwayImportGeodata", EToolMenuInsertType::After);
			Section.AddMenuEntry("RailwayAddEnvironment", LOCTEXT("EnvironmentMenu", "Add Light and Sky..."),
				LOCTEXT("EnvironmentMenuTip", "Add the parts of a simple light and sky that the open level does not have."), Icon("ClassIcon.DirectionalLight"),
				FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::AddEnvironment))).InsertPosition = FToolMenuInsert("RailwayGenerateLandscape", EToolMenuInsertType::After);
		}));
	}

	virtual void ShutdownModule() override
	{
		IRailwayEditorExtensions::Get().UnregisterOwner(BuiltInOwner);
		if (!LayoutHandle.IsValid()) return;
		if (auto* Properties = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
			for (const FName Class : {RouteClass, TrackClass}) Properties->UnregisterCustomClassLayout(Class);
		if (auto* LevelEditor = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor")) LevelEditor->OnRegisterLayoutExtensions().Remove(LayoutHandle);
		FCoreDelegates::OnEnginePreExit.Remove(BeforeExit);
		FRailwayProfileTerrain::WaitForAll();
		RailwayDraftBar::Stop();
		SRailwayRouteWizard::CloseNow();
		SRailwayGeodataWindow::CloseNow();
		SRailwayLandscapeWindow::CloseNow();
		if (FSlateApplication::IsInitialized()) RailwayWorkspace::UnregisterTabs();
		if (UObjectInitialized() && UToolMenus::TryGet())
		{
			UToolMenus::UnRegisterStartupCallback(this);
			UToolMenus::UnregisterOwner(this);
		}
	}

	FDelegateHandle LayoutHandle, BeforeExit;
};

IMPLEMENT_MODULE(FRailwayEditorModule, RailwayEditor)

#undef LOCTEXT_NAMESPACE

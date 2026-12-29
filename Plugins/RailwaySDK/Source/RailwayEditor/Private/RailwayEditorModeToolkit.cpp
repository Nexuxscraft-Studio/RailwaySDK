#include "RailwayEditorModeToolkit.h"
#include "EditorViewportClient.h"
#include "LevelEditorViewport.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorSettings.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteOutline.h"
#include "RailwayWorkspace.h"
#include "Styling/AppStyle.h"
#include "Toolkits/IToolkitHost.h"
#include "ToolMenus.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

void FRailwayEditorModeToolkit::Init(const TSharedPtr<IToolkitHost>& Host, TWeakObjectPtr<UEdMode> Mode)
{
	FModeToolkit::Init(Host, Mode);
	Status = SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("FloatingBorder")).Padding(FMargin(8, 4))
		.HAlign(HAlign_Left)
		.Visibility_Lambda([] { return GetDefault<URailwayEditorSettings>()->bShowStatusInViewport ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		[SNew(STextBlock).Text_Static(&FRailwayEditorModeToolkit::StatusText)];
	Status = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(80, 0, 0, 12).Visibility(EVisibility::SelfHitTestInvisible)[Status.ToSharedRef()];
	Host->AddViewportOverlayWidget(Status.ToSharedRef());
	Host->OnActiveViewportChanged().AddSP(this, &FRailwayEditorModeToolkit::OnActiveViewport);
	IRailwayEditorExtensions::Get().OnChanged.AddSP(this, &FRailwayEditorModeToolkit::RefreshToolbar);
}

FRailwayEditorModeToolkit::~FRailwayEditorModeToolkit()
{
	IRailwayEditorExtensions::Get().OnChanged.RemoveAll(this);
	if (!IsHosted()) return;
	GetToolkitHost()->OnActiveViewportChanged().RemoveAll(this);
	if (Status) GetToolkitHost()->RemoveViewportOverlayWidget(Status.ToSharedRef());
}

void FRailwayEditorModeToolkit::OnActiveViewport(TSharedPtr<IAssetViewport> Old, TSharedPtr<IAssetViewport> New)
{
	if (!Status || !IsHosted()) return;
	if (Old) GetToolkitHost()->RemoveViewportOverlayWidget(Status.ToSharedRef(), Old);
	if (New) GetToolkitHost()->AddViewportOverlayWidget(Status.ToSharedRef(), INDEX_NONE, New);
}

FText FRailwayEditorModeToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "Railway");
}

void FRailwayEditorModeToolkit::RefreshToolbar()
{
	if (!ToolbarName.IsNone()) UToolMenus::Get()->RefreshMenuWidget(ToolbarName);
}

namespace
{
FUIAction ActionOf(const FRailwayToolDescriptor& Tool, const TWeakObjectPtr<URailwayEditorMode>& Mode)
{
	const auto CanRun = [Tool] { FText WhyNot; return URailwayEditorMode::CanRun(Tool, WhyNot); };
	return FUIAction(
		FExecuteAction::CreateWeakLambda(Mode.Get(), [Mode, Id = Tool.Id] { Mode->Run(Id); }),
		FCanExecuteAction::CreateLambda(CanRun),
		FIsActionChecked::CreateLambda([Mode, Id = Tool.Id] { return Mode.IsValid() && Mode->IsRunning(Id); }),
		FIsActionButtonVisible::CreateLambda([CanRun, bHide = Tool.bHideWhenOff] { return !bHide || CanRun(); }));
}

TAttribute<FText> TipOf(const FRailwayToolDescriptor& Tool)
{
	return TAttribute<FText>::CreateLambda([Tool]
	{
		FText WhyNot;
		return URailwayEditorMode::CanRun(Tool, WhyNot) ? Tool.Tooltip : FText::Format(LOCTEXT("ToolOff", "{0}\n\nNot available: {1}"), Tool.Tooltip, WhyNot);
	});
}
}

FUIAction FRailwayEditorModeToolkit::PanelAction(FName Id)
{
	return FUIAction(FExecuteAction::CreateLambda([Id]
		{
			// Behind another tab nobody sees it, so the first click shows it.
			const auto Tab = RailwayWorkspace::FindPanel(Id);
			if (Tab && Tab->IsForeground()) RailwayWorkspace::ClosePanel(Id);
			else RailwayWorkspace::ShowPanel(Id);
		}),
		FCanExecuteAction(), FIsActionChecked::CreateLambda([Id] { return RailwayWorkspace::FindPanel(Id).IsValid(); }));
}

void FRailwayEditorModeToolkit::FillPanelMenu(UToolMenu* Menu)
{
	FToolMenuSection& Each = Menu->AddSection("RailwayPanels", LOCTEXT("PanelsEach", "Show or Hide"));
	for (const auto& Panel : RailwayWorkspace::AllPanels())
	{
		FToolMenuEntry Entry = FToolMenuEntry::InitMenuEntry(Panel.Id, Panel.Name, FText::Format(LOCTEXT("PanelEntryTip", "{0}\nA click opens the window or closes it. If it is behind another tab, it comes to the front."), Panel.Tooltip), FSlateIcon(FAppStyle::GetAppStyleSetName(), Panel.Icon),
			PanelAction(Panel.Id),
			EUserInterfaceActionType::ToggleButton);
		Entry.bShouldCloseWindowAfterMenuSelection = false; // several of them are often changed together
		Each.AddEntry(Entry);
	}
	FToolMenuSection& All = Menu->AddSection("RailwayAllPanels", LOCTEXT("PanelsAll", "All Panels"));
	All.AddMenuEntry("ShowAll", LOCTEXT("ShowAll", "Show All"), LOCTEXT("ShowAllTip", "Open every panel of the RailwayEditor. Open ones stay where they are."), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Visible"),
		FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::ShowPanels)));
	All.AddMenuEntry("ResetLayout", LOCTEXT("ResetLayout", "Reset Railway Layout..."), LOCTEXT("ResetLayoutTip", "Arrange the windows of the level editor for work on routes. You are asked first."), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Layout"),
		FUIAction(FExecuteAction::CreateStatic(&RailwayWorkspace::AskToResetLayout)));
}

void FRailwayEditorModeToolkit::ExtendSecondaryModeToolbar(UToolMenu* Menu)
{
	ToolbarName = Menu->GetMenuName();
	const TWeakObjectPtr<URailwayEditorMode> Mode = Cast<URailwayEditorMode>(OwningEditorMode.Get());
	Menu->AddDynamicSection("RailwayTools", FNewToolMenuDelegate::CreateLambda([Mode](UToolMenu* InMenu)
	{
		if (!Mode.IsValid()) return;
		const auto& Extensions = static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get());
		for (const auto& Area : Extensions.VisibleAreas())
		{
			FToolMenuSection& Section = InMenu->AddSection(FName(TEXT("Railway.") + Area.Id.ToString()), Area.Name);
			const auto Tools = Extensions.ToolsIn(Area.Id);
			if (const auto Listed = Tools.FilterByPredicate([](const auto& Tool) { return Tool.bInMenu; }); !Listed.IsEmpty())
			{
				FToolMenuEntry Entry = FToolMenuEntry::InitComboButton(FName(TEXT("Railway.Menu.") + Area.Id.ToString()), FUIAction(), FNewToolMenuDelegate::CreateLambda([Listed, Mode](UToolMenu* Sub)
				{
					FToolMenuSection& Rows = Sub->AddSection("Tools");
					if (Mode.IsValid())
						for (const auto& Tool : Listed) Rows.AddMenuEntry(Tool.Id, Tool.Name, TipOf(Tool), Tool.Icon, ActionOf(Tool, Mode));
				}), Area.Name, FText::Format(LOCTEXT("AreaMenuTip", "{0}: {1}"), Area.Name, FText::Join(INVTEXT(", "), [&Listed] { TArray<FText> Names; for (const auto& Tool : Listed) Names.Add(Tool.Name); return Names; }())),
					Listed[0].Icon);
				Entry.StyleNameOverride = "CalloutToolbar";
				Section.AddEntry(Entry);
			}
			for (const auto& Tool : Tools)
			{
				if (Tool.bInMenu) continue;
				FToolMenuEntry Entry = FToolMenuEntry::InitToolBarButton(Tool.Id, ActionOf(Tool, Mode), Tool.Name, TipOf(Tool), Tool.Icon,
					Tool.Builder ? EUserInterfaceActionType::ToggleButton : EUserInterfaceActionType::Button);
				Entry.StyleNameOverride = "CalloutToolbar"; // icon with text
				Section.AddEntry(Entry);
			}
		}
		FToolMenuEntry Panels = FToolMenuEntry::InitComboButton("Railway.Menu.Panels", FUIAction(), FNewToolMenuDelegate::CreateStatic(&FRailwayEditorModeToolkit::FillPanelMenu),
			LOCTEXT("Panels", "Panels"), LOCTEXT("PanelsTip2", "Show or hide each panel, also Track Placement and Track Snapping with their settings, or reset the layout."), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Layout"));
		Panels.StyleNameOverride = "CalloutToolbar";
		InMenu->AddSection("Railway.Panels", LOCTEXT("Panels", "Panels")).AddEntry(Panels);
	}));
}

FText FRailwayEditorModeToolkit::StatusText()
{
	const auto* Editor = URailwayEditorSubsystem::Get();
	const auto* Context = Editor ? Editor->Context() : nullptr;
	if (!Context || !Context->Route.IsValid()) return LOCTEXT("StatusNoRoute", "Railway: no route is open");
	FText Text = FText::Format(LOCTEXT("StatusRoute", "Route: {0}"), Context->Route->DisplayName);
	if (GCurrentLevelEditingViewportClient)
	{
		const FText Place = RailwayRouteOutline::DescribePosition(*Context, GCurrentLevelEditingViewportClient->GetViewLocation());
		if (!Place.IsEmpty()) Text = FText::Format(LOCTEXT("StatusPlace", "{0}   |   Camera: {1}"), Text, Place);
	}
	FText WhyNot;
	return Editor->CanEdit(WhyNot) ? Text : FText::Format(LOCTEXT("StatusOff", "{0}\n{1}"), Text, WhyNot);
}

#undef LOCTEXT_NAMESPACE

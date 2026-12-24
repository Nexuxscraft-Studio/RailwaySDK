#include "RailwayEditorModeToolkit.h"
#include "EditorViewportClient.h"
#include "LevelEditorViewport.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorSettings.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteOutline.h"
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
			for (const auto& Tool : Extensions.ToolsIn(Area.Id))
			{
				const FUIAction Action(
					FExecuteAction::CreateWeakLambda(Mode.Get(), [Mode, Id = Tool.Id] { Mode->Run(Id); }),
					FCanExecuteAction::CreateLambda([Tool] { FText WhyNot; return URailwayEditorMode::CanRun(Tool, WhyNot); }),
					FIsActionChecked::CreateLambda([Mode, Id = Tool.Id] { return Mode.IsValid() && Mode->IsRunning(Id); }));
				const TAttribute<FText> Tip = TAttribute<FText>::CreateLambda([Tool]
				{
					FText WhyNot;
					return URailwayEditorMode::CanRun(Tool, WhyNot) ? Tool.Tooltip : FText::Format(LOCTEXT("ToolOff", "{0}\n\nNot available: {1}"), Tool.Tooltip, WhyNot);
				});
				FToolMenuEntry Entry = FToolMenuEntry::InitToolBarButton(Tool.Id, Action, Tool.Name, Tip, Tool.Icon,
					Tool.Builder ? EUserInterfaceActionType::ToggleButton : EUserInterfaceActionType::Button);
				Entry.StyleNameOverride = "CalloutToolbar"; // icon with text
				Section.AddEntry(Entry);
			}
		}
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

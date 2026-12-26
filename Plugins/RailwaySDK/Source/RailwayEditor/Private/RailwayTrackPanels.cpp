#include "RailwayTrackPanels.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"
#include "RailwayTrackTools.h"
#include "RailwayWidgets.h"
#include "RailwayWorkspace.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
/** Settings of Lay Track, limited to some categories. A change applies at once to the preview. */
TSharedRef<SWidget> SettingsView(const TArray<FName>& Categories)
{
	FDetailsViewArgs Args;
	Args.bHideSelectionTip = true;
	Args.bAllowSearch = false;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	const auto View = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
	View->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([Categories](const FPropertyAndParent& P)
	{
		const FProperty& Property = P.ParentProperties.IsEmpty() ? P.Property : *P.ParentProperties.Last();
		return Categories.Contains(FName(Property.GetMetaData(TEXT("Category"))));
	}));
	View->SetObject(&URailwayTrackSettings::Get());
	return View;
}

FRailwayTrackLaying* Laying()
{
	const auto* Tool = URailwayLayTrackTool::Active();
	return Tool ? Tool->Laying() : nullptr;
}

FText Messages(ERailwayIssueSeverity Severity, const FText& Word)
{
	TArray<FText> Lines;
	if (const auto* Now = Laying())
		for (const auto& M : Now->Preview().Messages)
			if (M.Severity == Severity) Lines.Add(FText::Format(LOCTEXT("PanelMessage", "{0}: {1}"), Word, M.Text));
	return FText::Join(INVTEXT("\n"), Lines);
}

TSharedRef<SWidget> MessageLine(ERailwayIssueSeverity Severity, const FText& Word)
{
	const auto Text = [Severity, Word] { return Messages(Severity, Word); };
	return SNew(SHorizontalBox)
		.Visibility_Lambda([Text] { return Text().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 6, 0)[SNew(SImage).Image(RailwayUi::SeverityIcon(Severity))]
		+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text_Lambda(Text).AutoWrapText(true)];
}

/** Values and messages of the preview, for reading while the mouse is in the viewport. */
TSharedRef<SWidget> Status()
{
	return SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(8)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Tag(TEXT("Lay.State")).AutoWrapText(true).Font(FAppStyle::GetFontStyle("BoldFont"))
			.Text_Lambda([] { const auto* Now = Laying(); return Now ? Now->Summary() : LOCTEXT("PanelOff", "Press Lay Track in the toolbar to begin."); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
		[
			SNew(SVerticalBox).Visibility(RailwayUi::When([] { return (!Laying() || !Laying()->IsActive()) && URailwayEditorSubsystem::Get()->Selection().ContainsByPredicate(&RailwayTrackSelection::IsTrackItem); }))
			+ SVerticalBox::Slot().AutoHeight()
			[SNew(STextBlock).Tag(TEXT("Lay.NotSelected")).AutoWrapText(true).Text(LOCTEXT("OnlyNew", "These settings are for new track. They do not change the selected track."))]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 4, 0, 0)
			[
				RailwayUi::Button(TEXT("Lay.ShowSelected"), LOCTEXT("ShowSelected", "Change Selected Track"), [] { RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab); }, false,
					LOCTEXT("ShowSelectedTip", "Show Route Properties, for example to change the construction of the selected track."))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[
			SNew(STextBlock).Tag(TEXT("Lay.Values")).AutoWrapText(true).Text_Lambda([]
			{
				TArray<FText> Lines;
				if (const auto* Now = Laying())
				{
					for (const auto& Row : Now->Values()) Lines.Add(FText::Format(LOCTEXT("PanelValue", "{0}: {1}"), Row.Key, Row.Value));
					if (!Now->Preview().Snaps.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("PanelSnaps", "Snaps: {0}"), FText::Join(INVTEXT(", "), Now->Preview().Snaps)));
				}
				return FText::Join(INVTEXT("\n"), Lines);
			})
		]
		+ SVerticalBox::Slot().AutoHeight()[MessageLine(ERailwayIssueSeverity::Error, LOCTEXT("ErrorWord", "Error"))]
		+ SVerticalBox::Slot().AutoHeight()[MessageLine(ERailwayIssueSeverity::Warning, LOCTEXT("WarningWord", "Warning"))]
		+ SVerticalBox::Slot().AutoHeight()[MessageLine(ERailwayIssueSeverity::Info, LOCTEXT("InfoWord", "Note"))]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 4, 0, 0)
		[
			SNew(SBox).Visibility_Lambda([] { const auto* Now = Laying(); return Now && !Now->Offered().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				RailwayUi::Button(TEXT("Lay.Connect"), LOCTEXT("ConnectOffered", "Connect Ends (C)"), []
				{
					FText Error;
					if (auto* Now = Laying(); Now && !Now->ConnectOffered(Error)) RailwayTrackSelection::Tell(Error);
				}, true, LOCTEXT("ConnectOfferedTip", "Track ends fit each other. Connect them now."))
			]
		]
	];
}

TSharedRef<SWidget> Panel(const TArray<FName>& Categories, bool bKeys)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Status()]
		+ SVerticalBox::Slot().FillHeight(1)[SettingsView(Categories)]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SExpandableArea).InitiallyCollapsed(true).Visibility(bKeys ? EVisibility::Visible : EVisibility::Collapsed)
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("KeysTitle", "Mouse and Keys"))]
			.BodyContent()[SNew(SBox).Padding(8, 4)[RailwayUi::Paragraph(LOCTEXT("KeysText",
				"Left click: set start, confirm segment\nCtrl + wheel: radius\nShift + wheel: gradient\nAlt + wheel: elevation, or offset above the terrain\nEnter: finish the track\nEsc: cancel the preview; again: leave the tool\nC: connect offered ends\nCtrl + Z / Ctrl + Y: undo / redo\nRight or middle button, plain wheel: camera"), true)]]
		];
}
}

TSharedRef<SWidget> RailwayWorkspace::MakePlacement()
{
	return Panel({TEXT("Geometry"), TEXT("Height"), TEXT("Construction"), TEXT("Parallel Tracks"), TEXT("Mouse Wheel")}, true);
}

TSharedRef<SWidget> RailwayWorkspace::MakeSnapping()
{
	return Panel({TEXT("Snapping"), TEXT("Connection"), TEXT("Selection")}, false);
}

TSharedRef<SWidget> RailwayTrackPanels::MakeCommands()
{
	const auto Items = [] { return URailwayEditorSubsystem::Get()->Selection().FilterByPredicate(&RailwayTrackSelection::IsTrackItem); };
	const auto Any = [](FName Kind) { return URailwayEditorSubsystem::Get()->Selection().ContainsByPredicate([Kind](const auto& Item) { return Item.Kind == Kind; }); };
	const auto Do = [](TFunction<bool(FText&)> Run)
	{
		return [Run]
		{
			FText Error;
			if (!Run(Error)) RailwayTrackSelection::Tell(Error);
		};
	};
	auto& Editing = *URailwayTrackEditing::Get();
	const TAttribute<bool> CanEdit = TAttribute<bool>::CreateLambda([&Editing] { FText Ignored; return Editing.CanEdit(Ignored); });
	const auto Button = [&](FName Id, const FText& Text, const FText& Tip, TFunction<bool(FText&)> Run, TFunction<bool()> Shown)
	{
		return SNew(SBox).Visibility(RailwayUi::When(MoveTemp(Shown)))[RailwayUi::Button(Id, Text, Do(MoveTemp(Run)), false, Tip, CanEdit)];
	};
	const auto Always = [] { return true; };
	return SNew(SBox).Visibility(RailwayUi::When([] { return URailwayEditorSubsystem::Get()->Selection().ContainsByPredicate(&RailwayTrackSelection::IsTrackItem); })).Padding(4)
	[
		SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4, 4))
		+ SWrapBox::Slot()[Button(TEXT("Track.CreateSection"), LOCTEXT("CreateSection", "Create Section"), LOCTEXT("CreateSectionTip", "Group the selected neighbouring segments of a track and give the group a name."),
			[&Editing, Items](FText& Error)
			{
				FGuid Id;
				if (!Editing.CreateSection(Items(), {}, Error, &Id)) return false;
				URailwayEditorSubsystem::Get()->Refresh();
				URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Section, Id.ToString()}});
				return true;
			}, [Any] { return Any(RailwaySelection::Segment); })]
		+ SWrapBox::Slot()[Button(TEXT("Track.RemoveSection"), LOCTEXT("RemoveSection", "Remove Section"), LOCTEXT("RemoveSectionTip", "Remove only the grouping. The track stays."),
			[&Editing, Items](FText& Error) { return Editing.RemoveSections(Items(), Error); }, [Any] { return Any(RailwaySelection::Section); })]
		+ SWrapBox::Slot()[Button(TEXT("Track.Connect"), LOCTEXT("ConnectSelected", "Connect Ends"), LOCTEXT("ConnectSelectedTip", "Connect the ends of the selected tracks with ends that lie in the same place and fit."),
			[&Editing, Items](FText& Error) { return Editing.Connect(Editing.OpenPairs(TSet<FName>(RailwayTrackSelection::Tracks(Items()))), Error); }, Always)]
		+ SWrapBox::Slot()[Button(TEXT("Track.Disconnect"), LOCTEXT("DisconnectSelected", "Disconnect"), LOCTEXT("DisconnectSelectedTip", "Remove the connections at both ends of the selected tracks. The geometry stays."),
			[&Editing, Items](FText& Error) { return Editing.Disconnect(RailwayTrackSelection::Tracks(Items()), Error); }, Always)]
		+ SWrapBox::Slot()[Button(TEXT("Track.Delete"), LOCTEXT("DeleteSelected", "Delete Track"), LOCTEXT("DeleteSelectedTip", "Delete the selected tracks and segments, and the segments of selected sections. Undo brings them back."),
			[&Editing, Items](FText& Error) { return Editing.Delete(Items(), Error); }, Always)]
	];
}

#undef LOCTEXT_NAMESPACE

#include "RailwayTrackPanels.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackRange.h"
#include "RailwayTrackSettings.h"
#include "RailwayTrackText.h"
#include "RailwayTrackTools.h"
#include "RailwayWidgets.h"
#include "RailwayWorkspace.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using Railway::Track::FTrackAlignment;
using Railway::Track::FTrackAlignmentDesc;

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
		if (Property.GetFName() == GET_MEMBER_NAME_CHECKED(URailwayTrackSettings, bSnapToTerrain)) return false; // has its own row above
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

/** Its own row, because it decides where every new point gets its height from. */
TSharedRef<SWidget> TerrainRow()
{
	return SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(8, 4)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SCheckBox).Tag(TEXT("Lay.SnapToTerrain")).ToolTipText(LOCTEXT("SnapTerrainTip", "On: the points that you place get the height of the terrain plus Elevation Offset. Between them the track keeps its own even geometry.\nOff: the height comes from Elevation or Gradient."))
			.IsChecked_Lambda([] { return URailwayTrackSettings::Get().bSnapToTerrain ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([](ECheckBoxState State)
			{
				auto& S = URailwayTrackSettings::Get();
				S.bSnapToTerrain = State == ECheckBoxState::Checked;
				S.SaveConfig();
				S.Changed();
			})
			[SNew(STextBlock).Text(LOCTEXT("SnapTerrain", "Snap to Terrain")).Font(FAppStyle::GetFontStyle("BoldFont"))]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text_Lambda([]
			{
				return URailwayTrackSettings::Get().bSnapToTerrain ? LOCTEXT("SnapTerrainOn", "New track follows the terrain. The Landscape is never changed.") : LOCTEXT("SnapTerrainOff", "New track uses the heights below. The Landscape is never changed.");
			})
		]
	];
}

TSharedRef<SWidget> Panel(const TArray<FName>& Categories, bool bPlacement)
{
	const TSharedRef<SWidget> Head = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[bPlacement ? Status() : SNullWidget::NullWidget]
		+ SVerticalBox::Slot().AutoHeight()[bPlacement ? TerrainRow() : SNullWidget::NullWidget];
	const TSharedRef<SWidget> Keys = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SExpandableArea).InitiallyCollapsed(true).Visibility(bPlacement ? EVisibility::Visible : EVisibility::Collapsed)
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("KeysTitle", "Mouse and Keys"))]
			.BodyContent()[SNew(SBox).Padding(8, 4)[RailwayUi::Paragraph(LOCTEXT("KeysText",
				"Left click: set start, confirm segment\nCtrl + wheel: radius\nShift + wheel: gradient\nAlt + wheel: elevation, or offset above the terrain\nEnter: finish the track\nEsc: cancel the preview; again: leave the tool\nC: connect offered ends\nCtrl + Z / Ctrl + Y: undo / redo\nRight or middle button, plain wheel: camera"), true)]]
		];
	return RailwayUi::KeepDelete(RailwayUi::AtLeast(bPlacement ? TEXT("Placement.Scroll") : TEXT("Snapping.Scroll"), SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Head]
		+ SVerticalBox::Slot().FillHeight(1)[SettingsView(Categories)]
		+ SVerticalBox::Slot().AutoHeight()[Keys],
		[Above = TWeakPtr<SWidget>(Head), Below = TWeakPtr<SWidget>(Keys)]
		{
			const auto A = Above.Pin(), B = Below.Pin();
			return 220.f + (A ? float(A->GetDesiredSize().Y) : 0.f) + (B ? float(B->GetDesiredSize().Y) : 0.f);
		}));
}
}

namespace
{
bool IsReady(FText& Error)
{
	if (!FRailwayTrackDraft::Get().IsActive()) return true;
	Error = LOCTEXT("DraftFirst", "Apply or cancel the preview first.");
	return false;
}
}

TSharedRef<SWidget> RailwayWorkspace::MakePlacement()
{
	return Panel({TEXT("Geometry"), TEXT("Height"), TEXT("Construction"), TEXT("Parallel Tracks"), TEXT("Mouse Wheel")}, true);
}

TSharedRef<SWidget> RailwayWorkspace::MakeSnapping()
{
	return Panel({TEXT("Snapping"), TEXT("Connection")}, false);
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
			+ SWrapBox::Slot()[Button(TEXT("Track.Reverse"), LOCTEXT("ReverseSelected", "Reverse Track"), LOCTEXT("ReverseSelectedTip", "Change the direction of travel of the selected tracks. The track stays in its place; stations count from the other end."),
				[](FText& Error) { return RailwayTrackCommands::Reverse(Error); }, Always)]
			+ SWrapBox::Slot()[Button(TEXT("Track.Join"), LOCTEXT("JoinSelected", "Join Tracks"), LOCTEXT("JoinSelectedTip", "Make one track of the two selected ones. The first selected track keeps its name and ID."),
				[](FText& Error) { return RailwayTrackCommands::Join(Error); }, [] { return RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection()).Num() == 2; })]
		];
}

TOptional<FRailwayTrackPlace> RailwayTrackCommands::MarkedPlace()
{
	// Reading the tracks after an undo drops the mark, so the selection comes first.
	const auto Selected = RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection());
	URailwayTrackEditing::Get()->Tracks();
	const TOptional<FRailwayTrackPlace> Mark = FRailwayTrackDraft::Get().Marked();
	return Mark && Selected.Contains(Mark->Track) ? Mark : TOptional<FRailwayTrackPlace>();
}

bool RailwayTrackCommands::Split(TOptional<FRailwayTrackPlace> Place, FText& Error)
{
	auto& Draft = FRailwayTrackDraft::Get();
	if (!IsReady(Error)) return false;
	if (!Place)
	{
		Error = LOCTEXT("SplitNoPlace", "Click on the track where it shall be split, or enter the station.");
		return false;
	}
	FName Second;
	if (!URailwayTrackEditing::Get()->Split(Place->Track, Place->Station, Error, &Second)) return false;
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Place->Track.ToString()}, {RailwaySelection::Track, Second.ToString()}});
	Draft.SetMarked({});
	return true;
}

bool RailwayTrackCommands::Join(FText& Error)
{
	const auto Ids = RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection());
	if (!IsReady(Error)) return false;
	if (Ids.Num() != 2)
	{
		Error = LOCTEXT("JoinSelect", "Select exactly two tracks.");
		return false;
	}
	if (!URailwayTrackEditing::Get()->Join(Ids[0], Ids[1], Error)) return false;
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Ids[0].ToString()}});
	return true;
}

bool RailwayTrackCommands::Reverse(FText& Error)
{
	return IsReady(Error) && URailwayTrackEditing::Get()->Reverse(RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection()), Error);
}

FText RailwayTrackCommands::DescribeJoin()
{
	// Asked in every frame, calculated after a change.
	static uint32 Version = 0;
	static FText Text;
	auto& Editing = *URailwayTrackEditing::Get();
	if (Editing.GetVersion() == Version) return Text;
	Version = Editing.GetVersion();
	Text = {};
	const auto Ids = RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection());
	if (Ids.Num() != 2) return Text;
	const auto Plan = Editing.PlanJoin(Ids[0], Ids[1]);
	if (!Plan.Problems.IsEmpty()) return Text = FText::Format(LOCTEXT("JoinNo", "Join is not possible: {0}"), FText::Join(INVTEXT(" "), Plan.Problems));
	TArray<FText> Lines{FText::Format(LOCTEXT("JoinYes", "The tracks can be joined. The second one moves by at most {0} mm."), RailwayTrackText::Number(Plan.Join.Shift * 1000, 6))};
	if (Plan.bReverse) Lines.Add(LOCTEXT("JoinTurns", "Its direction of travel is reversed."));
	Lines.Append(Plan.Notes);
	return Text = FText::Join(INVTEXT(" "), Lines);
}

FText RailwayTrackCommands::DescribeDraft()
{
	const auto& D = FRailwayTrackDraft::Get();
	FText Why;
	if (!D.IsActive()) return LOCTEXT("ChangeRefused", "Not changed");
	// The draft stays when something else is selected, so it always says which track it is about.
	const auto* View = URailwayTrackEditing::Get()->Find(D.Changed()[0].Id);
	const FText Of = D.Changed().Num() > 1 ? FText::Format(LOCTEXT("ChangeSeveral", "{0} tracks"), D.Changed().Num()) : View && View->Stored() ? View->Stored()->DisplayName : FText();
	return FText::Format(D.CanApply(Why) || D.IsDragging() ? LOCTEXT("ChangePending", "Preview of {0}, not applied yet") : LOCTEXT("ChangeImpossible", "Preview of {0} that cannot be applied"), Of);
}

FText RailwayTrackCommands::WhyNotApplied()
{
	const auto& D = FRailwayTrackDraft::Get();
	FText Why;
	if (!D.IsActive() || D.IsDragging() || D.CanApply(Why) || D.Messages().ContainsByPredicate([](const auto& M) { return M.Severity == ERailwayIssueSeverity::Error; })) return {};
	return Why;
}

FText RailwayTrackCommands::ApplyTip()
{
	FText Why;
	return FRailwayTrackDraft::Get().CanApply(Why) ? LOCTEXT("ChangeApplyTip2", "Write exactly the geometry that is shown, in one undo step. (Enter in Edit Track or in the height profile)") : FText::Format(LOCTEXT("ChangeApplyNot", "Not possible now: {0}"), Why);
}

TSharedRef<SWidget> RailwayTrackPanels::MakeDraft(bool bShort)
{
	const auto Lines = [](ERailwayIssueSeverity Severity)
	{
		TArray<FText> Text;
		if (const FText Why = RailwayTrackCommands::WhyNotApplied(); Severity == ERailwayIssueSeverity::Error && !Why.IsEmpty()) Text.Add(Why);
		for (const auto& M : FRailwayTrackDraft::Get().Messages())
			if (M.Severity == Severity) Text.Add(M.Text);
		return FText::Join(INVTEXT("\n"), Text);
	};
	const auto Row = [Lines](ERailwayIssueSeverity Severity, FName Tag)
	{
		return SNew(SHorizontalBox).Visibility_Lambda([=] { return Lines(Severity).IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 6, 0)[SNew(SImage).Image(RailwayUi::SeverityIcon(Severity))]
			+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Tag(Tag).Text_Lambda([=] { return Lines(Severity); }).AutoWrapText(true)];
	};
	return SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(8)
		.Visibility(RailwayUi::When([] { const auto& D = FRailwayTrackDraft::Get(); return D.IsActive() || !D.Messages().IsEmpty(); }))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Tag(TEXT("Change.State")).Font(FAppStyle::GetFontStyle("BoldFont")).AutoWrapText(true).Text_Lambda([bShort]
					{
						// In the height profile the room is needed for the selected point; the track is named above it.
						const auto& D = FRailwayTrackDraft::Get();
						FText Why;
						return !bShort || !D.IsActive() ? RailwayTrackCommands::DescribeDraft() : D.CanApply(Why) || D.IsDragging() ? LOCTEXT("ShortPending", "Not applied") : LOCTEXT("ShortImpossible", "Not possible");
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
				[
					RailwayUi::Button(TEXT("Change.Apply"), LOCTEXT("ChangeApply", "Apply"), []
					{
						FText Error;
						if (!FRailwayTrackDraft::Get().Apply(Error)) RailwayTrackSelection::Tell(Error);
					}, true, TAttribute<FText>::CreateStatic(&RailwayTrackCommands::ApplyTip),
						TAttribute<bool>::CreateLambda([] { FText Why; return FRailwayTrackDraft::Get().CanApply(Why); }))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[RailwayUi::Button(TEXT("Change.Cancel"), LOCTEXT("ChangeCancel", "Cancel"), [] { FRailwayTrackDraft::Get().Cancel(); }, false, LOCTEXT("ChangeCancelTip2", "Drop the preview. The track stays as it is saved. (Esc in Edit Track or in the height profile)"))]
			]
			// The reason why something is not possible stays in view; long lists scroll inside of their own place.
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).MaxDesiredHeight(bShort ? 48 : 110)[SNew(SScrollBox) + SScrollBox::Slot()[Row(ERailwayIssueSeverity::Error, TEXT("Change.Errors"))]]]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).MaxDesiredHeight(110).Visibility(bShort ? EVisibility::Collapsed : EVisibility::Visible) // warnings are in the viewport and in Route Properties
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()[Row(ERailwayIssueSeverity::Warning, TEXT("Change.Warnings"))]
					+ SScrollBox::Slot()
					[
						SNew(STextBlock).Tag(TEXT("Change.Effects")).AutoWrapText(true).Visibility(bShort ? EVisibility::Collapsed : EVisibility::Visible).Text_Lambda([]
						{
							TArray<FText> Text;
							for (const auto& Effect : FRailwayTrackDraft::Get().Effects()) Text.Add(FText::Format(LOCTEXT("ChangeEffect", "{0}: {1}"), Effect.Key, Effect.Value));
							return FText::Join(INVTEXT("\n"), Text);
						})
					]
					+ SScrollBox::Slot()[Row(ERailwayIssueSeverity::Info, TEXT("Change.Notes"))]
				]
			]
		];
}

FText RailwayTrackCommands::DescribeScope()
{
	const auto& Selection = URailwayEditorSubsystem::Get()->Selection();
	const auto Items = Selection.FilterByPredicate(&RailwayTrackSelection::IsTrackItem);
	if (Items.IsEmpty()) return {};
	const auto Tracks = RailwayTrackSelection::Tracks(Items);
	const auto Count = [&Items](FName Kind) { int32 N = 0; for (const auto& Item : Items) N += Item.Kind == Kind; return N; };
	const int32 Whole = Count(RailwaySelection::Track), Sections = Count(RailwaySelection::Section), Segments = Count(RailwaySelection::Segment);
	const auto* View = Tracks.Num() == 1 ? URailwayTrackEditing::Get()->Find(Tracks[0]) : nullptr;
	const FText Name = View && View->Stored() ? View->Stored()->DisplayName : FText();
	FText Text;
	if (Items.Num() == Whole) Text = Whole == 1 ? LOCTEXT("ScopeTrack", "Whole track") : FText::Format(LOCTEXT("ScopeTracks", "{0} whole tracks"), Whole);
	else
	{
		TArray<FText> Parts;
		if (Whole) Parts.Add(FText::Format(LOCTEXT("ScopeWhole", "{0} whole {0}|plural(one=track,other=tracks)"), Whole));
		if (Sections) Parts.Add(FText::Format(LOCTEXT("ScopeSections", "{0} {0}|plural(one=section,other=sections)"), Sections));
		if (Segments) Parts.Add(FText::Format(LOCTEXT("ScopeSegments", "{0} {0}|plural(one=segment,other=segments)"), Segments));
		Text = Tracks.Num() == 1 ? FText::Format(LOCTEXT("ScopeOf", "{0} of {1}"), FText::Join(INVTEXT(", "), Parts), Name) : FText::Format(LOCTEXT("ScopeOfSeveral", "{0} of {1} tracks"), FText::Join(INVTEXT(", "), Parts), Tracks.Num());
	}
	if (const auto Range = FRailwayTrackRange::Get().Now())
	{
		const auto& Draft = FRailwayTrackDraft::Get();
		Text = FText::Format(LOCTEXT("ScopeRange", "{0}. Range for Track Construction: {1} to {2} m"), Text, RailwayTrackText::Number(Draft.ToShown(Range->Track, Range->From), 2), RailwayTrackText::Number(Draft.ToShown(Range->Track, Range->To), 2));
	}
	return Text;
}

TSharedRef<SWidget> RailwayTrackPanels::MakeHeightsRule()
{
	return SNew(SSegmentedControl<ERailwayChangeHeights>).Tag(TEXT("Change.Heights")).ToolTipText(LOCTEXT("HeightsTip", "Keep Heights: heights stay and gradients are calculated again.\nKeep Gradients: gradients stay and all later heights change."))
		.Value_Lambda([] { return URailwayTrackSettings::Get().ChangeHeights; }).OnValueChanged_Lambda([](ERailwayChangeHeights Value)
		{
			auto& S = URailwayTrackSettings::Get();
			S.ChangeHeights = Value;
			S.SaveConfig();
			S.Changed();
		})
		+ SSegmentedControl<ERailwayChangeHeights>::Slot(ERailwayChangeHeights::KeepHeights).Text(LOCTEXT("KeepHeights", "Keep Heights"))
		+ SSegmentedControl<ERailwayChangeHeights>::Slot(ERailwayChangeHeights::KeepGradients).Text(LOCTEXT("KeepGradients", "Keep Gradients"));
}

TSharedRef<SWidget> RailwayTrackPanels::MakeRange()
{
	// Stations as in Marked Place and in the height profile: of the track that is shown. The range itself keeps saved stations.
	const auto Shown = [](bool bFrom) -> TOptional<double>
	{
		const auto Range = FRailwayTrackRange::Get().Now();
		if (!Range) return {};
		return FMath::GridSnap(FRailwayTrackDraft::Get().ToShown(Range->Track, bFrom ? Range->From : Range->To), 1e-4);
	};
	const auto OneTrack = [] { return !FRailwayTrackRange::Get().SelectedTrack().IsNone(); };
	const auto Field = [Shown](bool bFrom, FName Tag, const FText& Empty, const FText& Tip)
	{
		return SNew(SNumericEntryBox<double>).Tag(Tag).MinDesiredValueWidth(70).UndeterminedString(Empty).ToolTipText(Tip)
			.Value_Lambda([=] { return Shown(bFrom); })
			.OnValueCommitted_Lambda([=](double Value, ETextCommit::Type How)
			{
				if (How == ETextCommit::OnCleared) return;
				if (const auto Old = Shown(bFrom); Old && FMath::Abs(Value - *Old) < 1e-6) return; // only left the field
				auto& Range = FRailwayTrackRange::Get();
				FText Error;
				if (!Range.Type(bFrom, FRailwayTrackDraft::Get().ToSaved(Range.SelectedTrack(), Value), Error)) RailwayTrackSelection::Tell(Error);
			});
	};
	const auto Slot = []
	{
		auto New = SWrapBox::Slot();
		New.VAlign(VAlign_Center);
		return New;
	};
	const TSharedRef<SWrapBox> Row = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 4))
		.ToolTipText_Lambda([OneTrack] { return OneTrack() ? FText() : LOCTEXT("RangeOneTrack", "A range belongs to one track. Select only one track to use it."); })
		+ Slot()[SNew(STextBlock).Text(LOCTEXT("RangeLabel", "Range (m)")).ToolTipText(LOCTEXT("RangeTip", "Part of the selected track that Track Construction applies to. Empty: the whole track. Select neighbouring segments, enter stations, or drag in the row of stations of the Height Profile."))]
		+ Slot()[Field(true, TEXT("Range.From"), LOCTEXT("RangeFromEmpty", "start"), LOCTEXT("RangeFromTip", "From: station in metres from the start of the track. Behind the end of the range, the range goes on to the end of the track."))]
		+ Slot()[SNew(STextBlock).Text(LOCTEXT("RangeTo", "to"))]
		+ Slot()[Field(false, TEXT("Range.To"), LOCTEXT("RangeToEmpty", "end"), LOCTEXT("RangeToTip", "To: station in metres from the start of the track. Before the start of the range, the range begins at the start of the track."))]
		+ Slot()[RailwayUi::Button(TEXT("Range.Whole"), LOCTEXT("RangeWhole2", "Remove Range"), [] { FRailwayTrackRange::Get().Clear(); }, false, LOCTEXT("RangeWholeTip", "Remove the range. Track Construction applies to the whole track again. The track does not change."),
			TAttribute<bool>::CreateLambda([] { return FRailwayTrackRange::Get().Now().IsSet(); }))]
		+ Slot()[RailwayUi::Button(TEXT("Range.Selected"), LOCTEXT("RangeSelected", "Selected Segments"), []
		{
			FText Error;
			if (!FRailwayTrackRange::Get().SetFromSelection(Error)) RailwayTrackSelection::Tell(Error);
		}, false, LOCTEXT("RangeSelectedTip", "Take the selected segments or sections as range. Several neighbouring ones are taken without this button; one alone stands for its whole track."), TAttribute<bool>::CreateLambda(OneTrack))];
	Row->SetEnabled(TAttribute<bool>::CreateLambda(OneTrack));
	return Row;
}

TSharedRef<SWidget> RailwayTrackPanels::MakeRules()
{
	const auto Save = [] { URailwayTrackSettings::Get().SaveConfig(); URailwayTrackSettings::Get().Changed(); };
	return SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8, 4))
	+ SWrapBox::Slot().VAlign(VAlign_Center)
	[
		SNew(SSegmentedControl<ERailwayHold>).Tag(TEXT("Change.Hold")).ToolTipText(LOCTEXT("HoldTip", "What stays in its place when the length or radius of a segment changes. With both ends fixed, the straights beside the curve take up the change, and height and gradient at the ends stay as well."))
		.Value_Lambda([] { return URailwayTrackSettings::Get().Hold; }).OnValueChanged_Lambda([Save](ERailwayHold Value) { URailwayTrackSettings::Get().Hold = Value; Save(); })
		+ SSegmentedControl<ERailwayHold>::Slot(ERailwayHold::Start).Text(LOCTEXT("HoldStart", "Start Stays"))
		+ SSegmentedControl<ERailwayHold>::Slot(ERailwayHold::End).Text(LOCTEXT("HoldEnd", "End Stays"))
		+ SSegmentedControl<ERailwayHold>::Slot(ERailwayHold::Both).Text(LOCTEXT("HoldBoth", "Both Ends Stay"))
	]
	+ SWrapBox::Slot().VAlign(VAlign_Center)
	[
		MakeHeightsRule()
	]
	+ SWrapBox::Slot().VAlign(VAlign_Center)
	[
		SNew(SCheckBox).Tag(TEXT("Change.Transitions")).ToolTipText(LOCTEXT("FollowTip", "Transitions beside a curve take over its new curvature. Otherwise the curvature gets a step."))
		.IsChecked_Lambda([] { return URailwayTrackSettings::Get().bTransitionsFollow ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([Save](ECheckBoxState State) { URailwayTrackSettings::Get().bTransitionsFollow = State == ECheckBoxState::Checked; Save(); })
		[SNew(STextBlock).Text(LOCTEXT("Follow", "Transitions follow"))]
	];
}

TSharedRef<SWidget> RailwayTrackPanels::MakePlace()
{
	const auto Place = [] { return RailwayTrackCommands::MarkedPlace(); };
	const auto IsTrack = [] { return URailwayEditorSubsystem::Get()->Selection().ContainsByPredicate(&RailwayTrackSelection::IsTrackItem); };
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(4, 2)
		[
			SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 4)).Visibility(RailwayUi::When([IsTrack] { return IsTrack() || !URailwayTrackEditing::Get()->Tracks().IsEmpty(); }))
			+ SWrapBox::Slot().VAlign(VAlign_Center)[SNew(STextBlock).Text(LOCTEXT("UnitLabel", "A Click Selects"))]
			+ SWrapBox::Slot()
			[
				SNew(SSegmentedControl<ERailwaySelectUnit>).Tag(TEXT("Select.Unit")).ToolTipText(LOCTEXT("UnitTip", "What a click in the viewport selects with the tools Select Track and Edit Track.\nCtrl + click: add or remove   Shift + click: everything up to here"))
				.Value_Lambda([] { return URailwayTrackSettings::Get().SelectUnit; }).OnValueChanged_Lambda([](ERailwaySelectUnit Value)
				{
					URailwayTrackSettings::Get().SelectUnit = Value;
					URailwayTrackSettings::Get().SaveConfig();
					URailwayTrackSettings::Get().Changed();
				})
				+ SSegmentedControl<ERailwaySelectUnit>::Slot(ERailwaySelectUnit::Segment).Text(LOCTEXT("UnitSegment", "Segment"))
				+ SSegmentedControl<ERailwaySelectUnit>::Slot(ERailwaySelectUnit::Section).Text(LOCTEXT("UnitSection", "Section"))
				+ SSegmentedControl<ERailwaySelectUnit>::Slot(ERailwaySelectUnit::Track).Text(LOCTEXT("UnitTrack", "Track"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4, 2)
		[
			SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 4)).Visibility(RailwayUi::When(IsTrack))
			+ SWrapBox::Slot().VAlign(VAlign_Center)[SNew(STextBlock).Text(LOCTEXT("PlaceLabel", "Marked Place (m)"))]
			+ SWrapBox::Slot()
			[
				SNew(SNumericEntryBox<double>).Tag(TEXT("Change.Place")).MinDesiredValueWidth(90).UndeterminedString(LOCTEXT("NoPlace", "click on the track"))
				.ToolTipText(LOCTEXT("PlaceTip", "Station from the start of the track. A click on the track sets it, too."))
				.Value_Lambda([Place] { const auto P = Place(); return P ? TOptional<double>(FMath::GridSnap(P->Station, 1e-4)) : TOptional<double>(); })
				.OnValueCommitted_Lambda([Place](double Value, ETextCommit::Type How)
				{
					if (How == ETextCommit::OnCleared) return;
					const auto P = Place();
					const auto Tracks = RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection());
					const FName Track = P ? P->Track : Tracks.IsEmpty() ? NAME_None : Tracks[0];
					if (Track.IsNone() || (P && FMath::Abs(Value - FMath::GridSnap(P->Station, 1e-4)) < 1e-6)) return; // only left the field
					FTrackAlignmentDesc Desc;
					std::shared_ptr<const FTrackAlignment> Geometry;
					if (!FRailwayTrackDraft::Get().Read(Track, Desc, Geometry)) return;
					if (Value >= 0 && Value <= Geometry->GetHorizontalLength()) FRailwayTrackDraft::Get().SetMarked(FRailwayTrackPlace{Track, Value});
					else RailwayTrackSelection::Tell(FText::Format(LOCTEXT("PlaceOutside", "The track goes from 0 to {0} m. Enter a station between them."), RailwayTrackText::Number(Geometry->GetHorizontalLength(), 2)));
				})
			]
			+ SWrapBox::Slot()
			[
				RailwayUi::Button(TEXT("Track.Split"), LOCTEXT("SplitButton", "Split Track Here"), [Place]
				{
					FText Error;
					if (!RailwayTrackCommands::Split(Place(), Error)) RailwayTrackSelection::Tell(Error);
				}, false, LOCTEXT("SplitTip", "Make two connected tracks at the marked place. The geometry stays. (S in the tool Edit Track)"), TAttribute<bool>::CreateLambda([Place] { FText Why; return Place().IsSet() && URailwayTrackEditing::Get()->CanEdit(Why); }))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4, 2)
		[
			SNew(STextBlock).Tag(TEXT("Track.JoinState")).AutoWrapText(true).Text_Static(&RailwayTrackCommands::DescribeJoin)
			.Visibility_Lambda([] { return RailwayTrackCommands::DescribeJoin().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		];
}

#undef LOCTEXT_NAMESPACE

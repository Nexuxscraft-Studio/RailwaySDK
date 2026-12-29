#include "Editor.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteOutline.h"
#include "RailwayTrackPanels.h"
#include "RailwayWidgets.h"
#include "RailwayTrackProperties.h"
#include "RailwayWorkspace.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STreeView.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
URailwayEditorSubsystem& Editor() { return *URailwayEditorSubsystem::Get(); }
bool HasRoute() { const auto* Subsystem = URailwayEditorSubsystem::Get(); return Subsystem && Subsystem->Context(); }

TSharedRef<SWidget> Hint(const TAttribute<FText>& Text)
{
	return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(12)
		[SNew(STextBlock).Text(Text).AutoWrapText(true).Justification(ETextJustify::Center).ColorAndOpacity(FSlateColor::UseSubduedForeground())];
}

/** Shown instead of a panel's content while no route is open. */
TSharedRef<SWidget> WithRoute(const TSharedRef<SWidget>& Content)
{
	return SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(4)
	[
		SNew(SWidgetSwitcher).WidgetIndex_Lambda([] { return HasRoute() ? 1 : 0; })
		+ SWidgetSwitcher::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Hint(LOCTEXT("OpenRouteHint", "No route is open."))]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)
				[SNew(SButton).Text(LOCTEXT("NewRouteButton", "New Route...")).OnClicked_Lambda([] { RailwayWorkspace::NewRoute(); return FReply::Handled(); })]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)
				[SNew(SButton).Text(LOCTEXT("OpenRouteButton", "Open Route...")).OnClicked_Lambda([] { RailwayWorkspace::ChooseRoute(); return FReply::Handled(); })]
			]
		]
		+ SWidgetSwitcher::Slot()[Content]
	];
}

class SRouteOutliner final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRouteOutliner) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		ChildSlot
		[
			WithRoute(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2)
			[
				SAssignNew(SearchBox, SSearchBox).HintText(LOCTEXT("SearchHint", "Search route...")).OnTextChanged_Lambda([this](const FText& Text) { Search = Text.ToString(); Rebuild(); })
			]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SAssignNew(Tree, STreeView<FRailwayOutlineNodePtr>)
				.TreeItemsSource(&Roots)
				.SelectionMode(ESelectionMode::Multi)
				.OnGetChildren_Lambda([](FRailwayOutlineNodePtr Node, TArray<FRailwayOutlineNodePtr>& Out) { Out = Node->Children; })
				.OnGenerateRow(this, &SRouteOutliner::MakeRow)
				.OnSelectionChanged(this, &SRouteOutliner::OnTreeSelection)
				// Track is selected after laying it. A click on its row does not change the selection, but the user wants to see its values.
				.OnMouseButtonClick_Lambda([](FRailwayOutlineNodePtr) { RailwayWorkspace::ShowSelected(); })
				.OnExpansionChanged_Lambda([this](FRailwayOutlineNodePtr Node, bool bExpanded)
				{
					if (bUpdating) return;
					if (bExpanded != Node->bStartCollapsed) Changed.Remove(Node->Item);
					else Changed.Add(Node->Item);
				})
				.OnKeyDownHandler_Lambda([](const FGeometry&, const FKeyEvent& Key)
				{
					const auto Items = Editor().Selection().FilterByPredicate(&RailwayTrackSelection::IsTrackItem);
					if (Key.GetKey() != EKeys::Delete || Items.IsEmpty()) return FReply::Unhandled();
					FText Error;
					if (!URailwayTrackEditing::Get()->Delete(Items, Error)) RailwayTrackSelection::Tell(Error);
					return FReply::Handled();
				})
				.OnMouseButtonDoubleClick_Lambda([](FRailwayOutlineNodePtr Node)
				{
					if (const FBox Box = RailwayTrackSelection::Bounds({Node->Item}); Box.IsValid)
					{
						GEditor->MoveViewportCamerasToBox(Box.ExpandBy(500), true);
						return;
					}
					const auto* Context = Editor().Context();
					if (Context && Context->Anchor()) RailwayWorkspace::FocusPlace(Context->Anchor()->GetActorLocation());
				})
			])
		];
		Editor().OnChanged.AddSP(this, &SRouteOutliner::Rebuild);
		Editor().OnSelectionChanged.AddSP(this, &SRouteOutliner::Reveal);
		Rebuild();
	}

private:
	TSharedRef<ITableRow> MakeRow(FRailwayOutlineNodePtr Node, const TSharedRef<STableViewBase>& Owner)
	{
		return SNew(STableRow<FRailwayOutlineNodePtr>, Owner).Padding(FMargin(0, 2))
		// The default reports a selection when the button is released. If the mouse is lost before, the row looks selected but
		// nobody knows, and further clicks on it report nothing because it already is selected.
		.SignalSelectionMode(ETableRowSignalSelectionMode::Instantaneous)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
			[SNew(SBox).WidthOverride(16).HeightOverride(16)[SNew(SImage).Image(FAppStyle::GetBrush(Node->Icon)).ColorAndOpacity(FSlateColor::UseForeground())]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Tag(Node->Item.Kind).Text(Node->Label)]
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(8, 0)
			[SNew(STextBlock).Text(Node->Status).ToolTipText(Node->Status).ColorAndOpacity(FSlateColor::UseSubduedForeground()).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
		];
	}

	void Expand(const FRailwayOutlineNodePtr& Node)
	{
		if (Node->Children.IsEmpty()) return;
		Tree->SetItemExpansion(Node, !Search.IsEmpty() || Node->bStartCollapsed == Changed.Contains(Node->Item));
		for (const auto& Child : Node->Children) Expand(Child);
	}

	void Rebuild()
	{
		Roots.Reset();
		if (const auto Root = RailwayRouteOutline::Filter(Editor().Outline(), Search)) Roots.Add(Root);
		TGuardValue Guard(bUpdating, true);
		for (const auto& Root : Roots) Expand(Root);
		Tree->RequestTreeRefresh();
		ShowSelection();
	}

	/** Selection made elsewhere, for example by "Go to": a search must not hide it. */
	void Reveal()
	{
		if (!Search.IsEmpty() && Wanted().Num() < Editor().Selection().Num()) SearchBox->SetText(FText::GetEmpty()); // rebuilds
		ShowSelection();
		// Something selected in the viewport: open its track and bring the row into view.
		if (const auto Rows = Wanted(); !Rows.IsEmpty() && RailwayTrackSelection::IsTrackItem(Rows[0]->Item) && !bFromTree)
		{
			TGuardValue Guard(bUpdating, true);
			OpenTo(Roots[0], Rows[0]);
			Tree->RequestScrollIntoView(Rows[0]);
		}
	}

	TArray<FRailwayOutlineNodePtr> Wanted() const { return RailwayRouteOutline::FindAll(Roots.IsEmpty() ? nullptr : Roots[0], Editor().Selection()); }

	bool OpenTo(const FRailwayOutlineNodePtr& From, const FRailwayOutlineNodePtr& Row)
	{
		if (From == Row) return true;
		for (const auto& Child : From->Children)
			if (OpenTo(Child, Row))
			{
				Tree->SetItemExpansion(From, true);
				if (From->bStartCollapsed) Changed.Add(From->Item);
				else Changed.Remove(From->Item);
				return true;
			}
		return false;
	}

	void ShowSelection()
	{
		const auto Rows = Wanted();
		const TSet<FRailwayOutlineNodePtr> Now(Tree->GetSelectedItems());
		if (Now.Num() == Rows.Num() && !Rows.ContainsByPredicate([&Now](const auto& Node) { return !Now.Contains(Node); })) return;
		TGuardValue Guard(bUpdating, true);
		Tree->ClearSelection();
		Tree->SetItemSelection(Rows, true);
	}

	void OnTreeSelection(FRailwayOutlineNodePtr, ESelectInfo::Type)
	{
		if (bUpdating) return;
		TArray<FRailwaySelectionItem> Items;
		for (const auto& Node : Tree->GetSelectedItems()) Items.Add(Node->Item);
		TGuardValue Guard(bFromTree, true);
		Editor().Select(Items);
		RailwayWorkspace::ShowSelected();
		// The anchor is an actor: select it in the level as well, so that the normal gizmo works.
		const auto* Context = Editor().Context();
		if (Context && Context->Anchor() && Items.Num() == 1 && Items[0].Kind == RailwaySelection::Anchor && !GEditor->PlayWorld)
		{
			GEditor->SelectNone(false, true);
			GEditor->SelectActor(Context->Anchor(), true, true);
		}
	}

	TSharedPtr<STreeView<FRailwayOutlineNodePtr>> Tree;
	TArray<FRailwayOutlineNodePtr> Roots;
	TSet<FRailwaySelectionItem> Changed; // rows that the user opened or closed
	TSharedPtr<SSearchBox> SearchBox;
	FString Search;
	bool bUpdating = false, bFromTree = false;
};

class SRouteProperties final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRouteProperties) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		FDetailsViewArgs Args;
		Args.bHideSelectionTip = true;
		Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		Args.bAllowMultipleTopLevelObjects = false;
		Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
		Details->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateLambda([] { return !GEditor->PlayWorld; }));
		const TSharedRef<SWidget> Head = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[RailwayTrackPanels::MakeCommands()]
			+ SVerticalBox::Slot().AutoHeight()[RailwayTrackPanels::MakePlace()];
		// What is selected and the preview with Apply and Cancel never scroll away. The buttons need several rows in a narrow
		// panel: the values below them keep a usable height.
		ChildSlot
		[
			RailwayUi::KeepDelete(WithRoute(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 4, 4, 0)[SNew(STextBlock).Tag(TEXT("Properties.Title")).Font(FAppStyle::GetFontStyle("BoldFont")).Text(this, &SRouteProperties::Title).AutoWrapText(true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 0, 4, 2)
			[
				SNew(STextBlock).Tag(TEXT("Properties.Scope")).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text_Static(&RailwayTrackCommands::DescribeScope)
				.Visibility_Lambda([] { return RailwayTrackCommands::DescribeScope().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 2)[RailwayTrackPanels::MakeDraft(false)]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				RailwayUi::AtLeast(TEXT("Properties.Scroll"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Head]
				+ SVerticalBox::Slot().FillHeight(1)[SNew(SBox).Tag(TEXT("Properties.Values"))[Details.ToSharedRef()]],
				[Weak = TWeakPtr<SWidget>(Head)] { const auto Above = Weak.Pin(); return 300.f + (Above ? float(Above->GetDesiredSize().Y) : 0.f); })
			]))
		];
		Editor().OnChanged.AddSP(this, &SRouteProperties::Update);
		Editor().OnSelectionChanged.AddSP(this, &SRouteProperties::Update);
		FRailwayTrackDraft::Get().OnChanged.AddSP(this, &SRouteProperties::ReadAgain);
		Update();
	}

private:
	FText Title() const { return Heading; }

	/** The same items with the values of the preview. Also called in every step of a drag. */
	void ReadAgain()
	{
		if (URailwayTrackProperties::IsInUse()) return;
		for (const auto& One : Items) One->Read(FRailwaySelectionItem(One->Item));
	}

	void Update()
	{
		TArray<UObject*> Objects;
		const auto& Selection = Editor().Selection();
		const auto Rows = RailwayRouteOutline::FindAll(Editor().Outline(), Selection);
		int32 Used = 0;
		for (const auto& Node : Rows)
		{
			Heading = Node->Label;
			if (!RailwayTrackSelection::IsTrackItem(Node->Item))
			{
				if (UObject* Object = Node->Object.Get()) Objects.Add(Object);
				continue;
			}
			// Track, section and segment show their values together, and different ones as Multiple Values.
			if (Used == MaxItems) continue;
			// Never the object of another item: text that is still being typed belongs to the item it was typed for.
			if (Items.Num() == Used) Items.Emplace(NewObject<URailwayTrackProperties>());
			else if (Items[Used]->Item != Node->Item) Items[Used].Reset(NewObject<URailwayTrackProperties>());
			if (Items[Used]->Read(Node->Item)) Objects.Add(Items[Used++].Get());
		}
		Items.SetNum(Used);
		if (Selection.IsEmpty()) Heading = LOCTEXT("NothingSelected", "Select a part of the route in the Route Outliner.");
		else if (Selection.Num() > MaxItems) Heading = FText::Format(LOCTEXT("TooManySelected", "{0} parts selected. The values of the first {1} are shown and changed. Select whole tracks to change more."), Selection.Num(), MaxItems);
		else if (Selection.Num() > 1) Heading = FText::Format(LOCTEXT("ManySelected", "{0} parts selected"), Selection.Num());
		else if (Objects.IsEmpty()) Heading = FText::Format(LOCTEXT("NoValues", "{0}: nothing to edit yet."), Heading);

		TArray<TWeakObjectPtr<UObject>> Shown = Details->GetSelectedObjects();
		const bool bSame = Shown.Num() == Objects.Num() && !Shown.ContainsByPredicate([&Objects](const auto& O) { return !Objects.Contains(O.Get()); });
		if (!bSame) Details->SetObjects(Objects);
	}

	static constexpr int32 MaxItems = 500;
	TArray<TStrongObjectPtr<URailwayTrackProperties>> Items;
	TSharedPtr<IDetailsView> Details;
	FText Heading;
};

using FIssuePtr = TSharedPtr<FRailwayEditorIssue>;

class SRouteValidation final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRouteValidation) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		ChildSlot
		[
			WithRoute(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(this, &SRouteValidation::Summary)]
				+ SHorizontalBox::Slot().AutoWidth()
				[SNew(SButton).Text(LOCTEXT("CheckAgain", "Check again")).OnClicked_Lambda([] { Editor().Refresh(); return FReply::Handled(); })]
			]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SAssignNew(List, SListView<FIssuePtr>).ListItemsSource(&Items).SelectionMode(ESelectionMode::Single).OnGenerateRow(this, &SRouteValidation::MakeRow)
			])
		];
		Editor().OnChanged.AddSP(this, &SRouteValidation::Update);
		Update();
	}

private:
	FText Summary() const
	{
		int32 Count[3] = {};
		for (const auto& Issue : Items) ++Count[int32(Issue->Severity)];
		return Items.IsEmpty() ? LOCTEXT("NoIssues", "No problems found.")
			: FText::Format(LOCTEXT("IssueCount", "{0} {0}|plural(one=error,other=errors), {1} {1}|plural(one=warning,other=warnings), {2} {2}|plural(one=note,other=notes)"), Count[2], Count[1], Count[0]);
	}

	TSharedRef<ITableRow> MakeRow(FIssuePtr Issue, const TSharedRef<STableViewBase>& Owner)
	{
		const bool bError = Issue->Severity == ERailwayIssueSeverity::Error, bInfo = Issue->Severity == ERailwayIssueSeverity::Info;
		const FText Word = bError ? LOCTEXT("ErrorWord", "Error") : bInfo ? LOCTEXT("InfoWord", "Note") : LOCTEXT("WarningWord", "Warning");
		return SNew(STableRow<FIssuePtr>, Owner).Padding(FMargin(4, 3))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 6, 0)
			[SNew(SImage).Image(FAppStyle::GetBrush(bError ? "Icons.ErrorWithColor" : bInfo ? "Icons.InfoWithColor" : "Icons.WarningWithColor"))]
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::Format(LOCTEXT("IssueText", "{0}: {1}"), Word, Issue->What)).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(Issue->Fix).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0, 0, 0)
			[
				SNew(SButton).Text(LOCTEXT("GoTo", "Go to")).ToolTipText(LOCTEXT("GoToTip", "Shows the place in the level or the asset."))
				.Visibility(Issue->World || !Issue->Asset.IsNull() ? EVisibility::Visible : EVisibility::Collapsed)
				.OnClicked_Lambda([Issue] { GoTo(*Issue); return FReply::Handled(); })
			]
		];
	}

	static void GoTo(const FRailwayEditorIssue& Issue)
	{
		if (Issue.World) RailwayWorkspace::FocusPlace(*Issue.World);
		if (Issue.Asset.IsNull()) return;
		const FString Path = Issue.Track.IsNone() ? Issue.Asset.ToString() : Issue.Track.ToString();
		for (const auto& Item : RailwayRouteOutline::Items(Editor().Outline()))
			if (Item.Id == Path)
			{
				Editor().Select({Item});
				// The user asked for the place, not for panels: closed ones stay closed.
				RailwayWorkspace::BringForward(RailwayWorkspace::OutlinerTab);
				RailwayWorkspace::BringForward(RailwayWorkspace::PropertiesTab);
				return;
			}
		if (Issue.World) return; // the place is shown already
		if (UObject* Asset = Issue.Asset.TryLoad())
		{
			TArray<UObject*> Assets{Asset};
			GEditor->SyncBrowserToObjects(Assets);
		}
	}

	void Update()
	{
		Items.Reset();
		for (const auto& Issue : Editor().Issues()) Items.Add(MakeShared<FRailwayEditorIssue>(Issue));
		List->RequestListRefresh();
	}

	TSharedPtr<SListView<FIssuePtr>> List;
	TArray<FIssuePtr> Items;
};
}

TSharedRef<SWidget> RailwayWorkspace::MakeOutliner() { return SNew(SRouteOutliner); }
TSharedRef<SWidget> RailwayWorkspace::MakeProperties() { return SNew(SRouteProperties); }
TSharedRef<SWidget> RailwayWorkspace::MakeValidation() { return SNew(SRouteValidation); }

TSharedRef<SWidget> RailwayWorkspace::MakeHeightProfile()
{
	return WithRoute(SNew(SWidgetSwitcher).WidgetIndex_Lambda([]
		{
			auto* Editing = URailwayTrackEditing::Get();
			return HasRoute() && Editing && !Editing->Tracks().IsEmpty() ? 1 : 0;
		})
		+ SWidgetSwitcher::Slot()[Hint(LOCTEXT("ProfileEmpty", "This route has no track yet. Use Lay Track in the toolbar."))]
		+ SWidgetSwitcher::Slot()[RailwayTrackPanels::MakeHeightProfile()]);
}

#undef LOCTEXT_NAMESPACE

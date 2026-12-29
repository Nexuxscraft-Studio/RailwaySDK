#include "RailwayWidgets.h"
#include "CrsCatalog.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "RailwayWidgets"

namespace RailwayUi
{
const FSlateBrush* SeverityIcon(ERailwayIssueSeverity Severity)
{
	return FAppStyle::GetBrush(Severity == ERailwayIssueSeverity::Error ? "Icons.ErrorWithColor" : Severity == ERailwayIssueSeverity::Warning ? "Icons.WarningWithColor" : "Icons.InfoWithColor");
}

FText SeverityWord(ERailwayIssueSeverity Severity)
{
	return Severity == ERailwayIssueSeverity::Error ? LOCTEXT("Error", "Error") : Severity == ERailwayIssueSeverity::Warning ? LOCTEXT("Warning", "Warning") : LOCTEXT("Note", "Note");
}

TSharedRef<STextBlock> Paragraph(const FText& Text, bool bSubdued)
{
	auto Block = SNew(STextBlock).Text(Text).AutoWrapText(true);
	if (bSubdued) Block->SetColorAndOpacity(FSlateColor::UseSubduedForeground());
	return Block;
}

TSharedRef<STextBlock> Title(const FText& Text)
{
	return SNew(STextBlock).Text(Text).Font(FAppStyle::GetFontStyle("HeadingSmall")).AutoWrapText(true);
}

TSharedRef<SButton> Button(FName Id, const FText& Text, TFunction<void()> Run, bool bPrimary, const TAttribute<FText>& Tip, TAttribute<bool> Enabled)
{
	return SNew(SButton).Tag(Id).ButtonStyle(FAppStyle::Get(), bPrimary ? "PrimaryButton" : "Button").HAlign(HAlign_Center).VAlign(VAlign_Center).ToolTipText(Tip).IsEnabled(Enabled)
		.OnClicked_Lambda([Run = MoveTemp(Run)] { Run(); return FReply::Handled(); })
		[SNew(STextBlock).Text(Text).TextStyle(FAppStyle::Get(), bPrimary ? "PrimaryButtonText" : "ButtonText")];
}

TAttribute<EVisibility> When(TFunction<bool()> Condition)
{
	return TAttribute<EVisibility>::CreateLambda([Condition = MoveTemp(Condition)] { return Condition() ? EVisibility::Visible : EVisibility::Collapsed; });
}

namespace
{
class SKeepDelete final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKeepDelete) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args) { ChildSlot[Args._Content.Widget]; }
	// A click beside the controls gives the focus to the panel and not to the dock around it.
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse); }
	virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Event) override
	{
		if (Event.GetKey() != EKeys::Delete) return FReply::Unhandled();
		if (Run) Run();
		return FReply::Handled();
	}
	TFunction<void()> Run;
};
}

TSharedRef<SWidget> KeepDelete(const TSharedRef<SWidget>& Content, TFunction<void()> Run)
{
	const auto Panel = SNew(SKeepDelete)[Content];
	Panel->Run = MoveTemp(Run);
	return Panel;
}

TSharedRef<SWidget> AtLeast(FName Id, const TSharedRef<SWidget>& Content, TFunction<float()> Least)
{
	const auto& Style = FAppStyle::Get().GetWidgetStyle<FScrollBoxStyle>("ScrollBox");
	const float Edge = Style.VerticalScrolledContentPadding.GetTotalSpaceAlong<Orient_Vertical>(); // else one pixel would be left to scroll
	const auto Scroll = SNew(SScrollBox).Tag(Id).Style(&Style);
	Scroll->AddSlot()
	[
		SNew(SBox).HeightOverride_Lambda([Weak = TWeakPtr<SScrollBox>(Scroll), Least = MoveTemp(Least), Edge]
		{
			const auto Around = Weak.Pin();
			return FOptionalSize(FMath::Max(Least(), Around ? float(FMath::FloorToDouble(Around->GetTickSpaceGeometry().GetLocalSize().Y)) - Edge : 0.f));
		})
		[Content]
	];
	return Scroll;
}

namespace
{
/** Search in the coordinate system registry. */
class SCrsPicker final : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnPicked, const FString&);
	SLATE_BEGIN_ARGS(SCrsPicker) {}
		SLATE_ARGUMENT(ERailwayCrsKind, Kind)
		SLATE_EVENT(FOnPicked, OnPicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Kind = Args._Kind;
		OnPicked = Args._OnPicked;
		ChildSlot
		[
			SNew(SBox).WidthOverride(520).HeightOverride(320).Padding(6)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(SSearchBox).HintText(LOCTEXT("CrsSearch", "Search by country, name or EPSG code")).OnTextChanged(this, &SCrsPicker::Find)]
				+ SVerticalBox::Slot().FillHeight(1).Padding(0, 6)
				[
					SAssignNew(List, SListView<TSharedPtr<Railway::Geo::FCrsListEntry>>).ListItemsSource(&Items).SelectionMode(ESelectionMode::Single)
					.OnGenerateRow_Lambda([](TSharedPtr<Railway::Geo::FCrsListEntry> Entry, const TSharedRef<STableViewBase>& Owner)
					{
						return SNew(STableRow<TSharedPtr<Railway::Geo::FCrsListEntry>>, Owner).Padding(3).ToolTipText(FText::FromString(Entry->Area))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::Format(Entry->bSupported ? INVTEXT("{0}  {1}") : LOCTEXT("CrsNotYet", "{0}  {1}  (not supported yet)"), FText::FromString(Entry->Code), FText::FromString(Entry->Name)))]
							+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Entry->Area)).ColorAndOpacity(FSlateColor::UseSubduedForeground()).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
						];
					})
					.OnSelectionChanged_Lambda([this](TSharedPtr<Railway::Geo::FCrsListEntry> Entry, ESelectInfo::Type How)
					{
						if (!Entry || How == ESelectInfo::OnNavigation || How == ESelectInfo::Direct) return;
						OnPicked.ExecuteIfBound(Entry->Code);
						FSlateApplication::Get().DismissAllMenus();
					})
				]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text_Lambda([this] { return Status; }).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
			]
		];
		Find({});
	}

private:
	void Find(const FText& Text)
	{
		constexpr int32 Limit = 100;
		const auto Result = Railway::Geo::ListCrs(Kind, Text.ToString(), Limit);
		Items.Reset();
		for (const auto& Entry : Result.Value) Items.Add(MakeShared<Railway::Geo::FCrsListEntry>(Entry));
		Status = Result.Status != Railway::Geo::EGeoImportStatus::Ok ? LOCTEXT("CrsUnavailable", "The database of coordinate systems could not be opened.")
			: Items.Num() == Limit ? FText::Format(LOCTEXT("CrsMany", "Only the first {0} are shown. Enter more to narrow the search."), Limit)
			: FText::Format(LOCTEXT("CrsCount", "{0} found"), Items.Num());
		List->RequestListRefresh();
	}

	ERailwayCrsKind Kind = ERailwayCrsKind::None;
	FOnPicked OnPicked;
	FText Status;
	TArray<TSharedPtr<Railway::Geo::FCrsListEntry>> Items;
	TSharedPtr<SListView<TSharedPtr<Railway::Geo::FCrsListEntry>>> List;
};
}

TSharedRef<SWidget> CrsPicker(ERailwayCrsKind Kind, TFunction<void(const FString&)> Picked)
{
	return SNew(SCrsPicker).Kind(Kind).OnPicked_Lambda([Picked = MoveTemp(Picked)](const FString& Code) { Picked(Code); });
}

TSharedRef<SWidget> IssueLine(const FRailwayEditorIssue& Issue)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 1, 6, 0)[SNew(SBox).WidthOverride(16).HeightOverride(16)[SNew(SImage).Image(SeverityIcon(Issue.Severity))]]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Paragraph(FText::Format(LOCTEXT("IssueText", "{0}: {1}"), SeverityWord(Issue.Severity), Issue.What))]
			+ SVerticalBox::Slot().AutoHeight()[Paragraph(Issue.Fix, true)]
		];
}
}

#undef LOCTEXT_NAMESPACE

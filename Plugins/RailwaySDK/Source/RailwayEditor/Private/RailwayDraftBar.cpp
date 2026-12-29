#include "RailwayDraftBar.h"
#include "Editor.h"
#include "IAssetViewport.h"
#include "ILevelEditor.h"
#include "LevelEditor.h"
#include "Misc/CoreDelegates.h"
#include "SLevelViewport.h"
#include "RailwayTrackDraft.h"
#include "RailwayTrackPanels.h"
#include "RailwayTrackProperties.h"
#include "RailwayWidgets.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
/** One bar for the whole editor. In a struct, because modules are compiled as unity builds. */
struct FDraftBarState
{
	TSharedPtr<SWidget> Bar;
	TWeakPtr<IAssetViewport> Viewport;
	TWeakPtr<ILevelEditor> LevelEditor;
	FDelegateHandle ReadyHandle, DraftHandle, HostHandle;
};
FDraftBarState DraftBarState;

void FollowDraft()
{
	auto* Module = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	const auto Editor = Module ? Module->GetFirstLevelEditor() : nullptr;
	if (Editor != DraftBarState.LevelEditor.Pin())
	{
		if (const auto Old = DraftBarState.LevelEditor.Pin()) Old->OnActiveViewportChanged().Remove(DraftBarState.HostHandle);
		DraftBarState.LevelEditor = Editor;
		if (Editor) DraftBarState.HostHandle = Editor->OnActiveViewportChanged().AddLambda([](TSharedPtr<IAssetViewport>, TSharedPtr<IAssetViewport>) { FollowDraft(); });
	}
	const TSharedPtr<IAssetViewport> Now = Editor && FRailwayTrackDraft::Get().IsActive() ? TSharedPtr<IAssetViewport>(Editor->GetActiveViewportInterface()) : nullptr;
	const auto Before = DraftBarState.Viewport.Pin();
	if (Now == Before) return;
	if (Before && DraftBarState.Bar) Before->RemoveOverlayWidget(DraftBarState.Bar.ToSharedRef());
	DraftBarState.Viewport = Now;
	if (!Now) return;
	if (!DraftBarState.Bar) DraftBarState.Bar = RailwayDraftBar::Make();
	Now->AddOverlayWidget(DraftBarState.Bar.ToSharedRef());
}

/** First reason why the preview cannot be applied, otherwise the first warning. */
const FRailwayTrackDraft::FMessage* MainMessage()
{
	const auto& All = FRailwayTrackDraft::Get().Messages();
	for (const auto Severity : {ERailwayIssueSeverity::Error, ERailwayIssueSeverity::Warning})
		if (const auto* One = All.FindByPredicate([Severity](const auto& M) { return M.Severity == Severity; })) return One;
	return nullptr;
}

/** Without the keyboard focus, so that Enter, Esc and the camera keys go on in the viewport. */
TSharedRef<SWidget> BarButton(FName Tag, const FText& Text, const FText& Tip, bool bPrimary, TAttribute<bool> Enabled, void (*Run)())
{
	return SNew(SButton).Tag(Tag).ButtonStyle(FAppStyle::Get(), bPrimary ? "PrimaryButton" : "Button").HAlign(HAlign_Center).VAlign(VAlign_Center).ToolTipText(Tip).IsEnabled(Enabled).IsFocusable(false)
		.OnClicked_Lambda([Run] { Run(); return FReply::Handled(); })
		[SNew(STextBlock).Text(Text).TextStyle(FAppStyle::Get(), bPrimary ? "PrimaryButtonText" : "ButtonText")];
}
}

TSharedRef<SWidget> RailwayDraftBar::Make()
{
	return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(12, 0, 12, 56).Visibility(EVisibility::SelfHitTestInvisible)
	[
		SNew(SBorder).Tag(TEXT("DraftBar")).BorderImage(FAppStyle::GetBrush("FloatingBorder")).Padding(FMargin(10, 6))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[
				SNew(SBox).MaxDesiredWidth(520)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Tag(TEXT("DraftBar.State")).AutoWrapText(true).Font(FAppStyle::GetFontStyle("BoldFont")).Text_Static(&RailwayTrackCommands::DescribeDraft)]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox).Visibility(RailwayUi::When([] { return MainMessage() != nullptr; }))
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 6, 0)[SNew(SImage).Image_Lambda([] { const auto* M = MainMessage(); return RailwayUi::SeverityIcon(M ? M->Severity : ERailwayIssueSeverity::Info); })]
						+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Tag(TEXT("DraftBar.Reason")).AutoWrapText(true).Text_Lambda([] { const auto* M = MainMessage(); return M ? M->Text : FText(); })]
					]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 4, 0)
			[
				BarButton(TEXT("DraftBar.Apply"), LOCTEXT("ChangeApply", "Apply"), LOCTEXT("BarApplyTip", "Write exactly the geometry that is shown, in one undo step. (Enter)"), true,
					TAttribute<bool>::CreateLambda([] { FText Why; return FRailwayTrackDraft::Get().CanApply(Why); }),
					[] { FText Error; if (!FRailwayTrackDraft::Get().Apply(Error)) RailwayTrackSelection::Tell(Error); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				BarButton(TEXT("DraftBar.Cancel"), LOCTEXT("ChangeCancel", "Cancel"), LOCTEXT("BarCancelTip", "Drop the preview. The track stays as it is saved. (Esc)"), false, true, [] { FRailwayTrackDraft::Get().Cancel(); })
			]
		]
	];
}

bool RailwayDraftBar::IsShown() { return DraftBarState.Viewport.IsValid(); }

void RailwayDraftBar::Start()
{
	// The draft needs the subsystems of the editor, which do not exist while modules are loaded.
	DraftBarState.ReadyHandle = FCoreDelegates::GetOnPostEngineInit().AddLambda([] { if (GEditor) DraftBarState.DraftHandle = FRailwayTrackDraft::Get().OnChanged.AddStatic(&FollowDraft); });
}

void RailwayDraftBar::Stop()
{
	FCoreDelegates::GetOnPostEngineInit().Remove(DraftBarState.ReadyHandle);
	if (DraftBarState.DraftHandle.IsValid() && UObjectInitialized() && GEditor) FRailwayTrackDraft::Get().OnChanged.Remove(DraftBarState.DraftHandle);
	if (const auto Old = DraftBarState.LevelEditor.Pin()) Old->OnActiveViewportChanged().Remove(DraftBarState.HostHandle);
	if (const auto Shown = DraftBarState.Viewport.Pin(); Shown && DraftBarState.Bar) Shown->RemoveOverlayWidget(DraftBarState.Bar.ToSharedRef());
	DraftBarState.Viewport.Reset();
	DraftBarState.Bar.Reset();
}

#undef LOCTEXT_NAMESPACE

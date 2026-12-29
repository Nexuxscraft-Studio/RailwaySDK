#if WITH_DEV_AUTOMATION_TESTS
// Build 006.10: share of the viewport, reset of the layout, and the personal layout after a restart of the editor.
#include "Editor.h"
#include "EditorModeManager.h"
#include "Framework/Application/SlateApplication.h"
#include "IAssetViewport.h"
#include "ILevelEditor.h"
#include "ImageUtils.h"
#include "Interfaces/IMainFrameModule.h"
#include "LevelEditor.h"
#include "Misc/FileHelper.h"
#include "RailwayEditorMode.h"
#include "RailwayTrackTestTools.h"
#include "RailwayWizardTestTools.h"
#include "RailwayWorkspace.h"
#include "SRailwayRouteWizard.h"
#include "SLevelViewport.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"

namespace RailwayUsabilityTest
{
using namespace RailwayWorkspace;
constexpr auto Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

TSharedPtr<SWindow> Main() { return FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").GetParentWindow(); }
TSharedPtr<SWidget> Viewport()
{
	const auto Editor = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").GetFirstLevelEditor();
	return Editor ? TSharedPtr<SWidget>(Editor->GetActiveViewportInterface()) : nullptr;
}
void Shot(FAutomationTestBase& Test, const FString& Name)
{
	FString Folder;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RailwayTrackShots="), Folder)) return;
	TArray<FColor> Pixels;
	FIntVector Size(0);
	if (!Test.TestTrue(TEXT("Picture ") + Name, FSlateApplication::Get().TakeScreenshot(Main().ToSharedRef(), Pixels, Size))) return;
	for (FColor& Pixel : Pixels) Pixel.A = 255;
	FImageUtils::SaveImageByExtension(*(Folder / Name + TEXT(".png")), FImageView(Pixels.GetData(), Size.X, Size.Y));
}
/** Which panels are open, which are in front, and where they are. Rounded, because windows have whole pixels. */
FString Describe()
{
	FString Text;
	for (const auto& Panel : AllPanels())
	{
		const auto Tab = FindPanel(Panel.Id);
		Text += Panel.Id.ToString() + (Tab ? TEXT(" open") : TEXT(" closed"));
		if (Tab)
		{
			const auto Window = Tab->GetParentWindow();
			Text += Tab->IsForeground() ? TEXT(", in front") : TEXT(", behind");
			Text += Window && Window != Main() ? FString::Printf(TEXT(", own window %.0f x %.0f"), Window->GetClientSizeInScreen().X, Window->GetClientSizeInScreen().Y) : FString(TEXT(", docked"));
			if (Tab->IsForeground())
			{
				const FGeometry& Place = Tab->GetContent()->GetTickSpaceGeometry();
				const FVector2D From = Window && Window != Main() ? FVector2D(Window->GetPositionInScreen()) : FVector2D(Main()->GetPositionInScreen());
				const FVector2D At = FVector2D(Place.GetAbsolutePosition()) - From;
				Text += FString::Printf(TEXT(", at %.0f %.0f, %.0f x %.0f"), At.X / 4, At.Y / 4, Place.GetAbsoluteSize().X / 4, Place.GetAbsoluteSize().Y / 4);
			}
		}
		Text += TEXT("\n");
	}
	return Text + FString::Printf(TEXT("Exaggeration %g, groups %d %d"), URailwayTrackSettings::Get().VerticalExaggeration, URailwayTrackSettings::Get().bProfileShowSuggest, URailwayTrackSettings::Get().bProfileShowView);
}
FString NoteFile() { return FPaths::ProjectSavedDir() / TEXT("RailwayLayoutTest.txt"); }
bool CanRun(FAutomationTestBase& Test)
{
	if (!FApp::CanEverRender()) { Test.AddInfo(TEXT("NOT RUN: needs a renderer")); return false; }
	// These tests replace the arrangement of the windows. They never do that with the file of a person.
	if (!FPaths::GetCleanFilename(GEditorLayoutIni).StartsWith(TEXT("RwTest"))) { Test.AddInfo(TEXT("NOT RUN: needs a layout file of its own, -EditorLayoutINI=.../RwTest*.ini")); return false; }
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLayoutMeasureTest, "Railway.Editor.Layout.Measure", RailwayUsabilityTest::Flags)
bool FRailwayLayoutMeasureTest::RunTest(const FString&)
{
	using namespace RailwayUsabilityTest;
	if (!CanRun(*this)) return true;
	const auto Step = [this](TFunction<void()> Do, float Pause)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Do] { if (!HasAnyErrors()) Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause));
	};
	const auto Route = MakeShared<RailwayEditorTest::FTestRoute>();
	Route->Place();
	FText Error;
	URailwayEditorSubsystem::Get()->OpenRoute(Route->Route.Get(), Error);
	RailwayWorkspace::Open();
	Step([this]
	{
		FText Why;
		SRailwayRouteWizard::Open();
		TestTrue(TEXT("Not while a window with work of its own is open"), !ResetLayout(Why) && Why.ToString().Contains(TEXT("New Route")));
		SRailwayRouteWizard::CloseNow();
	}, .5f);
	Step([this] { FText Why; TestTrue(TEXT("Reset: ") + Why.ToString(), ResetLayout(Why)); }, 4);
	Step([this]
	{
		TestTrue(TEXT("Railway Mode is on again"), GLevelEditorModeTools().IsModeActive(URailwayEditorMode::ModeId));
		TestTrue(TEXT("Height Profile and Route Validation are closed"), !FindPanel(HeightProfileTab) && !FindPanel(ValidationTab));
		for (const FName Id : {OutlinerTab, PropertiesTab, PlacementTab, SnappingTab}) TestTrue(TEXT("Open: ") + Id.ToString(), FindPanel(Id).IsValid());
		TestTrue(TEXT("The route stays open"), URailwayEditorSubsystem::Get()->Context() != nullptr);
	}, .1f);
	for (const FIntPoint Size : {FIntPoint(1920, 1080), FIntPoint(1280, 720)})
	{
		Step([Size] { Main()->Restore(); Main()->Resize(FVector2D(Size)); }, 1.5f);
		for (const bool bProfile : {false, true})
		{
			Step([bProfile] { if (bProfile) ShowPanel(HeightProfileTab); else ClosePanel(HeightProfileTab); }, 1.5f);
			Step([this, Size, bProfile]
			{
				const FVector2D Seen(Viewport()->GetTickSpaceGeometry().GetAbsoluteSize()), Whole(Main()->GetSizeInScreen());
				const double Share = Seen.X * Seen.Y / (Whole.X * Whole.Y) * 100;
				const FString Text = FString::Printf(TEXT("Viewport %.0f x %.0f of %.0f x %.0f: %.1f %%%s"), Seen.X, Seen.Y, Whole.X, Whole.Y, Share, bProfile ? TEXT(" with Height Profile") : TEXT(""));
				AddInfo(Text);
				TestTrue(TEXT("Size of the window: ") + Text, FMath::Abs(Whole.X - Size.X) < 40 && FMath::Abs(Whole.Y - Size.Y) < 40);
				TestTrue(Text, Share > (bProfile ? 21 : 35));
				Shot(*this, FString::Printf(TEXT("40_Layout_%d%s"), Size.X, bProfile ? TEXT("_Profile") : TEXT("")));
			}, .2f);
		}
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Route] { ClosePanel(HeightProfileTab); URailwayEditorSubsystem::Get()->CloseRoute(); return true; }));
	return true;
}

/** First of two starts of the editor: an arrangement that is not the default, then the editor is closed like by its user. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLayoutArrangeTest, "Railway.Editor.Layout.PersonalFirst", RailwayUsabilityTest::Flags)
bool FRailwayLayoutArrangeTest::RunTest(const FString&)
{
	using namespace RailwayUsabilityTest;
	if (!CanRun(*this)) return true;
	RailwayWorkspace::Open();
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]
	{
		// Route Properties on the left, Height Profile in a window of its own, Track Snapping and Route Outliner closed.
		ApplyLayout([](FName Name)
		{
			const auto Open = ETabState::OpenedTab, Closed = ETabState::ClosedTab;
			return FTabManager::NewLayout(Name)
				->AddArea(FTabManager::NewPrimaryArea()->SetOrientation(Orient_Horizontal)->SetExtensionId("TopLevelArea")
					->Split(FTabManager::NewStack()->SetSizeCoefficient(.3f)->AddTab(PropertiesTab, Open)->AddTab(ValidationTab, Open)->SetForegroundTab(ValidationTab))
					->Split(FTabManager::NewStack()->SetSizeCoefficient(.55f)->SetHideTabWell(true)->AddTab("LevelEditorViewport", Open))
					->Split(FTabManager::NewStack()->SetSizeCoefficient(.15f)->AddTab(PlacementTab, Open)->AddTab(SnappingTab, Closed)->AddTab(OutlinerTab, Closed)))
				->AddArea(FTabManager::NewArea(820, 340)->SetWindow(FVector2D(300, 260), false)->Split(FTabManager::NewStack()->AddTab(HeightProfileTab, Open)));
		});
		auto& S = URailwayTrackSettings::Get();
		S.VerticalExaggeration = 23;
		S.bProfileShowView = true;
		S.bProfileShowSuggest = false;
		S.SaveConfig();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(6));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]
	{
		TestTrue(TEXT("Arranged"), FindPanel(HeightProfileTab) && FindPanel(PropertiesTab) && !FindPanel(SnappingTab) && !FindPanel(OutlinerTab));
		if (const auto Profile = FindPanel(HeightProfileTab)) TestTrue(TEXT("Height Profile has its own window"), Profile->GetParentWindow() != Main());
		const FString Text = Describe();
		AddInfo(Text);
		TestTrue(TEXT("Note for the second start"), FFileHelper::SaveStringToFile(Text, *NoteFile()));
		return true;
	}));
	return true;
}

/** Second start. Without the first one there is nothing to compare. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLayoutRestoredTest, "Railway.Editor.Layout.PersonalSecond", RailwayUsabilityTest::Flags)
bool FRailwayLayoutRestoredTest::RunTest(const FString&)
{
	using namespace RailwayUsabilityTest;
	if (!CanRun(*this)) return true;
	const auto Before = MakeShared<FString>();
	if (!FFileHelper::LoadFileToString(*Before, *NoteFile())) { AddInfo(TEXT("NOT RUN: run PersonalFirst in another start of the editor before")); return true; }
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([] { RailwayWorkspace::Open(); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Before]
	{
		// The editor does not remember the mode. Its toolbar takes a row, so both starts are compared with Railway Mode on.
		TestEqual(TEXT("Same arrangement after the restart"), Describe(), *Before);
		TestTrue(TEXT("Railway Mode opens nothing that was closed"), !FindPanel(SnappingTab) && !FindPanel(OutlinerTab));
		Shot(*this, TEXT("41_PersonalLayout"));
		IFileManager::Get().Delete(*NoteFile());
		auto& S = URailwayTrackSettings::Get();
		S.VerticalExaggeration = 10;
		S.bProfileShowView = false;
		S.bProfileShowSuggest = true;
		S.SaveConfig();
		return true;
	}));
	return true;
}
#endif

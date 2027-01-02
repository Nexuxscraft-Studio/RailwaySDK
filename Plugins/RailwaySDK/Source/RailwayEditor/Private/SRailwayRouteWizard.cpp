#include "SRailwayRouteWizard.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "ContentBrowserModule.h"
#include "CrsCatalog.h"
#include "Editor.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "Interfaces/IMainFrameModule.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayEnvironment.h"
#include "RailwayRouteOutline.h"
#include "RailwayWorkspace.h"
#include "RailwayWidgets.h"
#include "Algo/Count.h"
#include "SRailwayGeodataPanel.h"
#include "SRailwayLandscapeWindow.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "SRailwayRouteWizard"

using namespace RailwayUi;

namespace
{
TWeakPtr<SWindow> OpenWindow;
TWeakPtr<SRailwayRouteWizard> OpenWizard;

FText When(int64 Milliseconds)
{
	return FText::AsDateTime(FDateTime(1970, 1, 1) + FTimespan::FromMilliseconds(double(Milliseconds)), EDateTimeStyle::Short, EDateTimeStyle::Short);
}

FText NameOf(const FRailwayRouteDraft& Draft)
{
	return Draft.Name.TrimStartAndEnd().IsEmpty() ? LOCTEXT("Unnamed", "(no name yet)") : FText::FromString(Draft.Name);
}
}

TSharedPtr<SRailwayRouteWizard> SRailwayRouteWizard::Current() { return OpenWizard.Pin(); }

TSharedRef<SRailwayRouteWizard> SRailwayRouteWizard::Open()
{
	if (const auto Window = OpenWindow.Pin())
		if (const auto Wizard = OpenWizard.Pin())
		{
			Window->BringToFront(true);
			return Wizard.ToSharedRef();
		}
	const auto Wizard = SNew(SRailwayRouteWizard);
	const auto Window = SNew(SWindow).Title(LOCTEXT("Window", "New Route")).ClientSize(FVector2D(1000, 740)).MinWidth(820).MinHeight(560).SupportsMinimize(false)[Wizard];
	Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([](const TSharedRef<SWindow>&) { if (const auto Wizard = Current()) Wizard->RequestClose(); }));
	OpenWindow = Window;
	OpenWizard = Wizard;
	const auto Parent = FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").GetParentWindow();
	if (Parent) FSlateApplication::Get().AddWindowAsNativeChild(Window, Parent.ToSharedRef());
	else FSlateApplication::Get().AddWindow(Window);
	return Wizard;
}

void SRailwayRouteWizard::CloseNow()
{
	if (const auto Window = OpenWindow.Pin())
	{
		Window->SetRequestDestroyWindowOverride({});
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().RequestDestroyWindow(Window.ToSharedRef());
	}
	OpenWindow.Reset();
	OpenWizard.Reset();
}

void SRailwayRouteWizard::Construct(const FArguments&)
{
	Inputs = RailwayWizard::MakeDraft();
	Geodata = MakeShared<FRailwayGeodataSession>(Inputs.Geodata);
	Geodata->OnDone.AddSP(this, &SRailwayRouteWizard::OnGeodata);
	Geodata->OnInputs.AddSP(this, &SRailwayRouteWizard::OnGeodata);
	Geodata->OnField.AddSPLambda(this, [this] { if (State == EPhase::Edit) bUnsaved = true; });
	ChildSlot
	[
		SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1)[SAssignNew(Body, SBox)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSeparator).Thickness(1)]
			+ SVerticalBox::Slot().AutoHeight().Padding(12, 10)[SAssignNew(FooterBox, SBox)]
		]
	];
	int32 Unreadable = 0;
	const bool bSomething = !RailwayDrafts::List(&Unreadable).IsEmpty() || Unreadable > 0 || !FRailwayRouteCreation::Interrupted(&Unreadable).IsEmpty() || Unreadable > 0;
	Check();
	Show(bSomething ? EPhase::Start : EPhase::Edit);
	RegisterActiveTimer(1.f, FWidgetActiveTimerDelegate::CreateSP(this, &SRailwayRouteWizard::Watch));
	EditorClose = FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").RegisterCanCloseEditor(IMainFrameModule::FMainFrameCanCloseEditor::CreateSPLambda(this, [this]
	{
		if (State == EPhase::Edit && bUnsaved) SaveDraft(false); // the page that was not left yet
		return true;
	}));
}

SRailwayRouteWizard::~SRailwayRouteWizard()
{
	if (auto* MainFrame = FModuleManager::GetModulePtr<IMainFrameModule>("MainFrame")) MainFrame->UnregisterCanCloseEditor(EditorClose);
}

EActiveTimerReturnType SRailwayRouteWizard::Watch(double, float)
{
	const bool bLoading = IAssetRegistry::GetChecked().IsLoadingAssets();
	if (bWasLoading && !bLoading && State == EPhase::Edit)
	{
		Check();
		if (Inputs.Page == int32(ERailwayWizardPage::Summary)) Show(EPhase::Edit); // its texts depend on the result
	}
	bWasLoading = bLoading;
	return EActiveTimerReturnType::Continue;
}

// ---------------------------------------------------------------- phases

void SRailwayRouteWizard::Show(EPhase Phase)
{
	State = Phase;
	IssueBoxes.Reset();
	PageIssues.Reset();
	GeodataPanel.Reset();
	TerrainPanel.Reset();
	TSharedRef<SWidget> Content = Phase == EPhase::Start ? StartView() : Phase == EPhase::Edit ? PageView() : Phase == EPhase::Stopped ? StoppedView()
		: Phase == EPhase::Undo ? UndoView() : Phase == EPhase::Done ? DoneView() : ProgressView();
	Body->SetContent(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(190).Padding(8, 12).Visibility(Phase == EPhase::Start ? EVisibility::Collapsed : EVisibility::Visible)[PageList()]]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SSeparator).Orientation(Orient_Vertical).Thickness(1)]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SScrollBox) + SScrollBox::Slot().Padding(20, 16)[Content]
		]);
	FooterBox->SetContent(Footer());
	ShowIssues();
}

TSharedRef<SWidget> SRailwayRouteWizard::StartView()
{
	auto Box = SNew(SVerticalBox);
	const auto Row = [&Box](const FText& Name, const FText& Detail, const TSharedRef<SWidget>& Buttons)
	{
		Box->AddSlot().AutoHeight().Padding(0, 4)
		[
			SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Header")).Padding(10, 8)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(Name)] + SVerticalBox::Slot().AutoHeight()[Paragraph(Detail, true)]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Buttons]
			]
		];
	};
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 12)[Title(LOCTEXT("StartTitle", "Create a route"))];
	Box->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 20)
	[Button(TEXT("Wizard.New"), LOCTEXT("StartNew", "Start a new route"), [this] { Inputs = RailwayWizard::MakeDraft(); bUnsaved = false; Check(); Show(EPhase::Edit); }, true)];

	int32 DamagedJournals = 0, DamagedDrafts = 0;
	const auto Journals = FRailwayRouteCreation::Interrupted(&DamagedJournals);
	if (!Journals.IsEmpty()) Box->AddSlot().AutoHeight().Padding(0, 8, 0, 4)[SNew(STextBlock).Text(LOCTEXT("StartInterrupted", "Creation was not finished"))];
	for (const auto& Journal : Journals)
		Row(NameOf(Journal.Draft), FText::Format(LOCTEXT("StartInterruptedDetail", "{0} of {1} steps are done"), Journal.Finished, int32(ERailwayCreationStep::Count)),
			Button(TEXT("Wizard.Resume"), LOCTEXT("StartResume", "Show options..."), [this, Id = Journal.Draft.Id]
			{
				Creation = FRailwayRouteCreation::Resume(Id, Failure);
				if (!Creation) { FMessageDialog::Open(EAppMsgType::Ok, Failure); return; }
				Inputs = Creation->State().Draft;
				Failure = LOCTEXT("WasInterrupted", "The creation was interrupted, for example because the editor was closed.");
				Show(EPhase::Stopped);
			}));

	auto Drafts = RailwayDrafts::List(&DamagedDrafts);
	Drafts.RemoveAll([&Journals](const auto& Draft) { return Journals.ContainsByPredicate([&Draft](const auto& Journal) { return Journal.Draft.Id == Draft.Id; }); });
	if (!Drafts.IsEmpty()) Box->AddSlot().AutoHeight().Padding(0, 8, 0, 4)[SNew(STextBlock).Text(LOCTEXT("StartDrafts", "Saved drafts"))];
	for (const auto& Draft : Drafts)
		Row(NameOf(Draft), FText::Format(LOCTEXT("StartDraftDetail", "Saved {0}"), When(Draft.Saved)),
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Button(TEXT("Wizard.OpenDraft"), LOCTEXT("StartOpen", "Continue"), [this, Draft]
			{
				Inputs = Draft;
				Inputs.Page = FMath::Clamp(Inputs.Page, 0, int32(ERailwayWizardPage::Summary));
				bUnsaved = false;
				Check();
				Show(EPhase::Edit);
			})]
			+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Wizard.DeleteDraft"), LOCTEXT("StartDelete", "Delete"), [this, Draft]
			{
				if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, FText::Format(LOCTEXT("DeleteDraft", "Delete the draft '{0}'? This cannot be undone."), NameOf(Draft))) != EAppReturnType::Yes) return;
				RailwayDrafts::Delete(Draft.Id);
				Show(EPhase::Start);
			})]);
	if (DamagedDrafts + DamagedJournals > 0)
		Box->AddSlot().AutoHeight().Padding(0, 12)[Paragraph(FText::Format(LOCTEXT("StartDamaged", "{0} {0}|plural(one=file,other=files) in Saved/RailwayEditor/Drafts could not be read. They are left as they are."), DamagedDrafts + DamagedJournals), true)];
	return Box;
}

TSharedRef<SWidget> SRailwayRouteWizard::ProgressView() const
{
	auto Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 12)[Title(State == EPhase::Done ? LOCTEXT("ProgressDone", "The route was created") : State == EPhase::Running ? LOCTEXT("ProgressRunning", "Creating the route...") : LOCTEXT("ProgressStopped", "The creation has stopped"))];
	for (int32 I = 0; I < int32(ERailwayCreationStep::Count); ++I)
	{
		const int32 Finished = Creation ? Creation->State().Finished : 0;
		const bool bDone = I < Finished, bNow = I == Finished && State == EPhase::Running, bFailed = I == Finished && (State == EPhase::Stopped || State == EPhase::Undo);
		const FText Word = bDone ? LOCTEXT("StepDone", "done") : bNow ? LOCTEXT("StepNow", "running") : bFailed ? LOCTEXT("StepFailed", "not finished") : LOCTEXT("StepOpen", "waiting");
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
			[SNew(SBox).WidthOverride(16).HeightOverride(16)[SNew(SImage).Image(FAppStyle::GetBrush(bDone ? "Icons.SuccessWithColor" : bFailed ? "Icons.ErrorWithColor" : bNow ? "Icons.ArrowRight" : "Icons.Minus"))]]
			+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(FText::Format(LOCTEXT("StepLine", "{0}: {1}"), FRailwayRouteCreation::StepName(ERailwayCreationStep(I)), Word))]
		];
		if (bNow && (I == int32(ERailwayCreationStep::Geodata) || I == int32(ERailwayCreationStep::Terrain))) // bound, because a rebuild in every frame would swallow clicks
			Box->AddSlot().AutoHeight().Padding(24, 2)
			[
				SNew(SVerticalBox).Visibility(RailwayUi::When([this] { return Creation && !Creation->Detail().IsEmpty(); }))
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Tag(TEXT("Wizard.Detail")).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text_Lambda([this]
				{
					return Creation ? FText::Format(LOCTEXT("StepTime", "{0}\nTime so far: {1}"), Creation->Detail(), FText::AsTimespan(FTimespan::FromSeconds(FMath::FloorToDouble(FPlatformTime::Seconds() - StepStarted)))) : FText();
				})]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)[SNew(SProgressBar).Percent_Lambda([this] { return TOptional<float>(Creation ? float(Creation->Fraction()) : 0.f); })]
			];
	}
	return Box;
}

TSharedRef<SWidget> SRailwayRouteWizard::StoppedView()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ProgressView()]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 14)[IssueLine({ERailwayIssueSeverity::Error, NAME_None, Failure, LOCTEXT("StoppedFix", "Choose how to go on. You can also close the window and decide later.")})]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[Paragraph(LOCTEXT("ContinueHelp", "Continue: goes on with the first step that is not finished."), true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[Paragraph(LOCTEXT("UndoHelp", "Undo creation: shows a list of the files that the wizard made, and removes them after your confirmation."), true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[Paragraph(LOCTEXT("KeepHelp", "Keep files: leaves everything as it is. The wizard then no longer offers to continue or undo."), true)];
}

TSharedRef<SWidget> SRailwayRouteWizard::UndoView()
{
	auto Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 12)[Title(LOCTEXT("UndoTitle", "Undo creation"))];
	const auto List = [&](bool bRemove, const FText& Text)
	{
		if (!Plan.ContainsByPredicate([bRemove](const auto& Item) { return Item.bRemove == bRemove; })) return;
		Box->AddSlot().AutoHeight().Padding(0, 8, 0, 4)[SNew(STextBlock).Text(Text).AutoWrapText(true)];
		const auto IsTerrain = [bRemove](const auto& Item) { return Item.bRemove == bRemove && Item.bTerrain; };
		if (const auto* First = Plan.FindByPredicate(IsTerrain))
			Box->AddSlot().AutoHeight().Padding(12, 2)[Paragraph(FText::Format(bRemove ? LOCTEXT("UndoTerrain", "The generated terrain of the level: {0} files{1}") : LOCTEXT("UndoTerrainStays", "The generated terrain of the level: {0} files  ({2})"), static_cast<int64>(Algo::CountIf(Plan, IsTerrain)),
				Plan.ContainsByPredicate([&](const auto& Item) { return IsTerrain(Item) && Item.bUnverified; }) ? LOCTEXT("UndoTerrainUnverified", ", some made by the interrupted step, please check") : FText(), First->Reason), true)];
		for (const auto& Item : Plan)
			if (Item.bRemove == bRemove && (!Item.bTerrain || (bRemove && Item.bUnverified)))
				Box->AddSlot().AutoHeight().Padding(12, 2)[Paragraph(bRemove && !Item.bUnverified ? FText::FromString(TEXT("/Game/") + Item.File)
					: FText::Format(LOCTEXT("UndoLine", "/Game/{0}  ({1})"), FText::FromString(Item.Label.IsEmpty() ? Item.File : Item.File + TEXT("  ") + Item.Label), bRemove ? LOCTEXT("Unverified", "made by the interrupted step, please check") : Item.Reason), true)];
	};
	List(true, LOCTEXT("UndoRemove", "These files are deleted. This cannot be undone:"));
	List(false, LOCTEXT("UndoKeep", "These files stay:"));
	if (Plan.IsEmpty()) Box->AddSlot().AutoHeight()[Paragraph(LOCTEXT("UndoNothing", "No file was created. Only the note about this creation is removed."))];
	if (!Inputs.bNewLevel) Box->AddSlot().AutoHeight().Padding(0, 12)[Paragraph(LOCTEXT("UndoExisting", "The existing level only loses the actors that the wizard added."))];
	if (Plan.ContainsByPredicate([](const auto& Item) { return Item.bRemove && Item.bTerrain; }))
		Box->AddSlot().AutoHeight().Padding(0, 8)
		[
			SNew(SCheckBox).Tag(TEXT("Wizard.RemoveTerrain")).IsChecked_Lambda([this] { return bRemoveTerrain ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState Checked) { bRemoveTerrain = Checked == ECheckBoxState::Checked; })
			[Paragraph(LOCTEXT("UndoTerrainConfirm", "Delete the generated terrain as well. To keep it, go back and choose Keep Files."))]
		];
	Box->AddSlot().AutoHeight().Padding(0, 12)[Paragraph(LOCTEXT("UndoDraft", "Your inputs stay as a draft."))];
	if (!Failure.IsEmpty()) Box->AddSlot().AutoHeight()[IssueLine({ERailwayIssueSeverity::Error, NAME_None, Failure, {}})];
	return Box;
}

TSharedRef<SWidget> SRailwayRouteWizard::DoneView()
{
	auto Box = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[ProgressView()];
	const auto Section = [&Box](const FText& Heading, const TArray<FText>& Lines)
	{
		Box->AddSlot().AutoHeight().Padding(0, 14, 0, 4)[SNew(STextBlock).Text(Heading).Font(FAppStyle::GetFontStyle("NormalFontBold"))];
		for (const FText& Line : Lines) Box->AddSlot().AutoHeight().Padding(12, 2)[Paragraph(Line)];
	};
	TArray<FText> Made;
	for (const FString& Package : RailwayWizard::AssetPackages(Inputs)) Made.Add(FText::FromString(Package));
	for (const FString& Package : RailwayWizard::GeodataPackages(Inputs)) Made.Add(FText::FromString(Package));
	Made.Add(FText::Format(Inputs.bNewLevel ? LOCTEXT("MadeLevel", "{0} (new World Partition level)") : LOCTEXT("MadeAnchor", "{0} (existing level, actors added)"), FText::FromString(RailwayWizard::LevelPackage(Inputs))));
	Section(LOCTEXT("DoneMade", "Created and saved"), Made);

	const auto* Workspace = URailwayEditorSubsystem::Get();
	if (const auto* Context = Workspace->Context(); Context && Context->Anchor())
	{
		const FText Place = RailwayRouteOutline::DescribePosition(*Context, Context->Anchor()->GetActorLocation());
		Section(LOCTEXT("DonePlace", "Origin, read back from the saved level"), {Place.IsEmpty() ? LOCTEXT("DoneLocal", "Local route without a place on Earth") : Place});
		int32 Count[3] = {};
		for (const auto& Issue : Workspace->Issues()) ++Count[int32(Issue.Severity)];
		Section(LOCTEXT("DoneCheck", "Route check"), {FText::Format(LOCTEXT("DoneCounts", "{0} {0}|plural(one=error,other=errors), {1} {1}|plural(one=warning,other=warnings), {2} {2}|plural(one=note,other=notes)"), Count[2], Count[1], Count[0])});
	}
	if (!Inputs.Geodata.IsEmpty())
	{
		TArray<FText> Lines;
		if (Geodata->IsCurrent()) Lines = RailwayGeodataUi::DescribeCoverage(*Geodata->Check);
		else // continued after an interruption: this window has not checked the files itself
			for (const auto* Manifest : FRailwayGeodataImport::FindManifests(FName(Inputs.RouteId)))
				Lines.Add(FText::Format(LOCTEXT("DoneTiles", "{0} of {1} tiles are complete. Details: Tools > Railway > Import Geodata."), static_cast<int64>(Algo::CountIf(Manifest->Tiles, [](const auto& Tile) { return Tile.Coverage == ERailwayTileCoverage::Full; })), Manifest->Tiles.Num()));
		Section(LOCTEXT("DoneGeodata", "Geodata, checked and assigned"), Lines);
	}
	const bool bTerrain = RailwayWizard::WantsTerrain(Inputs);
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (bTerrain)
	{
		TArray<FText> Lines = Creation ? Creation->TerrainReport() : TArray<FText>();
		if (const auto* Context = Workspace->Context(); Lines.IsEmpty() && Context && Context->Route.IsValid()) Lines.Add(FRailwayTerrainStatus::Of(*Context->Route, World).Text);
		Lines.Add(LOCTEXT("DoneLoaded", "The level loads terrain in parts. Around the origin it is loaded now; load other parts in Window > World Partition."));
		Section(LOCTEXT("DoneTerrain", "Terrain"), Lines);
	}
	if (Inputs.bEnvironment) Section(LOCTEXT("DoneEnvironment", "Light and sky"), Creation && !Creation->EnvironmentReport().IsEmpty() ? Creation->EnvironmentReport() : RailwayEnvironment::Inspect(World).DescribePresent());
	TArray<FText> Missing;
	if (!bTerrain) Missing.Add(Inputs.Geodata.Elevation.IsEmpty() || !Inputs.Geodata.Reference.IsSet() ? LOCTEXT("MissingHeights", "Terrain: it needs a reference line and elevation data. Add them with Tools > Railway > Import Geodata.")
		: LOCTEXT("MissingTerrain", "Terrain: generate it with Tools > Railway > Generate Landscape. Line, width and files are already set there."));
	Missing.Add(LOCTEXT("MissingTrack", "Tracks and imagery come with later versions."));
	if (!Inputs.bEnvironment && Inputs.bNewLevel) Missing.Add(LOCTEXT("MissingLight", "The new level has no light. Add it with Tools > Railway > Add Light and Sky."));
	if (!Inputs.bNewLevel) Missing.Add(LOCTEXT("ExistingSame", "Other content of the existing level was not changed."));
	Section(LOCTEXT("DoneMissing", "Not there yet"), Missing);
	if (!Failure.IsEmpty()) Box->AddSlot().AutoHeight().Padding(0, 14)[IssueLine({ERailwayIssueSeverity::Warning, NAME_None, Failure, LOCTEXT("OpenByHand", "The route itself is saved. Open it with Open Route.")})];
	return Box;
}

TSharedRef<SWidget> SRailwayRouteWizard::Footer()
{
	auto Row = SNew(SHorizontalBox);
	const auto Put = [&Row](const TSharedRef<SWidget>& Widget) { Row->AddSlot().AutoWidth().Padding(3, 0)[Widget]; };
	const auto Fill = [&] { Row->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(12, 0)[SNew(STextBlock).Text_Lambda([this] { return Message; }).ColorAndOpacity(FSlateColor::UseSubduedForeground()).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]; };
	const auto Page = ERailwayWizardPage(Inputs.Page);
	switch (State)
	{
	case EPhase::Start:
		Fill();
		Put(Button(TEXT("Wizard.Cancel"), LOCTEXT("Close", "Close"), [this] { RequestClose(); }));
		break;
	case EPhase::Edit:
		Put(Button(TEXT("Wizard.Cancel"), LOCTEXT("Cancel", "Cancel"), [this] { RequestClose(); }, false, LOCTEXT("CancelTip", "Close the wizard. Nothing is created.")));
		Put(Button(TEXT("Wizard.Save"), LOCTEXT("SaveDraft", "Save Draft"), [this] { SaveDraft(true); }, false, LOCTEXT("SaveDraftTip", "Keep the inputs on this computer and continue later. The draft contains no passwords, tokens or folder paths.")));
		Fill();
		Put(Button(TEXT("Wizard.Back"), LOCTEXT("Back", "Back"), [this, Page] { GoTo(ERailwayWizardPage(int32(Page) - 1)); }, false, {}, Page != ERailwayWizardPage::General));
		if (Page == ERailwayWizardPage::Summary)
			Put(Button(TEXT("Wizard.Create"), LOCTEXT("Create", "Create Route"), [this] { Create(); }, true, LOCTEXT("CreateTip", "Creates the files listed above. Not possible while there are errors."),
				TAttribute<bool>::CreateLambda([this] { return !RailwayWizard::HasErrors(Found); })));
		else Put(Button(TEXT("Wizard.Next"), LOCTEXT("Next", "Next"), [this, Page] { GoTo(ERailwayWizardPage(int32(Page) + 1)); }, true));
		break;
	case EPhase::Running:
		Fill();
		Put(Button(TEXT("Wizard.Stop"), LOCTEXT("Stop", "Stop"), [this] { bStop = true; Message = LOCTEXT("Stopping", "Stopping at the next safe point..."); }, false, LOCTEXT("StopTip", "Stops after the step or the tile that is running. Finished tiles are saved.")));
		break;
	case EPhase::Stopped:
		Put(Button(TEXT("Wizard.Cancel"), LOCTEXT("Later", "Decide Later"), [this] { RequestClose(); }));
		Fill();
		Put(Button(TEXT("Wizard.Keep"), LOCTEXT("Keep", "Keep Files"), [this] { Creation->Keep(); Creation.Reset(); bKeptFiles = true; Message = LOCTEXT("Kept", "All files stay as they are."); Check(); Show(EPhase::Edit); }));
		Put(Button(TEXT("Wizard.Undo"), LOCTEXT("Undo", "Undo Creation..."), [this]
		{
			if (!FRailwayRouteCreation::CanPlanUndo(Message)) return;
			Failure = Message = {};
			Plan = Creation->PlanUndo();
			bRemoveTerrain = false;
			Show(EPhase::Undo);
		}));
		Put(Button(TEXT("Wizard.Continue"), LOCTEXT("Continue", "Continue"), [this] { Create(); }, true));
		break;
	case EPhase::Undo:
		Fill();
		Put(Button(TEXT("Wizard.UndoBack"), LOCTEXT("Back", "Back"), [this] { Failure = LOCTEXT("NothingRemoved", "The creation is not finished."); Show(EPhase::Stopped); }));
		Put(Button(TEXT("Wizard.UndoNow"), Plan.ContainsByPredicate([](const auto& Item) { return Item.bRemove; }) ? LOCTEXT("UndoNow", "Delete These Files") : LOCTEXT("UndoClose", "Finish"), [this]
		{
			if (!RailwayWorkspace::AskAboutLevelChanges()) return;
			if (Creation->Undo(Plan, Failure))
			{
				Creation.Reset();
				RailwayDrafts::Save(Inputs, Failure);
				Message = LOCTEXT("Undone", "The creation was undone. Your inputs are still here.");
				Check();
				Show(EPhase::Edit);
				return;
			}
			Plan = Creation->PlanUndo();
			bRemoveTerrain = false;
			Show(EPhase::Undo);
		}, true, {}, TAttribute<bool>::CreateLambda([this] { return bRemoveTerrain || !Plan.ContainsByPredicate([](const auto& Item) { return Item.bRemove && Item.bTerrain; }); })));
		break;
	case EPhase::Done:
		Fill();
		Put(Button(TEXT("Wizard.Finish"), LOCTEXT("Finish", "Close"), [this] { RequestClose(); }, true));
		break;
	}
	return Row;
}

// ---------------------------------------------------------------- pages

TSharedRef<SWidget> SRailwayRouteWizard::PageList()
{
	auto List = SNew(SVerticalBox);
	for (int32 I = 0; I < RailwayWizard::PageCount; ++I)
	{
		const auto Page = ERailwayWizardPage(I);
		const bool bCreate = Page == ERailwayWizardPage::Create, bEdit = State == EPhase::Edit;
		const bool bCurrent = bEdit ? I == Inputs.Page : bCreate;
		List->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SButton).Tag(FName(TEXT("Wizard.Page"), I + 1)).ButtonStyle(FAppStyle::Get(), "SimpleButton").IsEnabled(bEdit && !bCreate)
			.OnClicked_Lambda([this, Page] { GoTo(Page); return FReply::Handled(); })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
				[
					SNew(SBox).WidthOverride(16).HeightOverride(16)
					[
						SNew(SImage).Image_Lambda([this, Page, I, bCreate]
						{
							if (bCreate) return FAppStyle::GetBrush(State == EPhase::Done ? "Icons.SuccessWithColor" : "NoBrush");
							const bool bVisited = State != EPhase::Edit || (Inputs.VisitedPages & (1 << I)) != 0;
							if (!bVisited) return FAppStyle::GetBrush("NoBrush");
							if (Page == ERailwayWizardPage::Summary) return FAppStyle::GetBrush(RailwayWizard::HasErrors(Found) ? "Icons.ErrorWithColor" : "Icons.SuccessWithColor");
							return FAppStyle::GetBrush(HasPageErrors(Page) ? "Icons.ErrorWithColor" : "Icons.SuccessWithColor");
						})
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(FText::Format(LOCTEXT("PageEntry", "{0}  {1}"), I + 1, RailwayWizard::PageName(Page)))
					.Font(FAppStyle::GetFontStyle(bCurrent ? "NormalFontBold" : "NormalFont")).ColorAndOpacity(bCurrent ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground())
				]
			]
		];
	}
	return List;
}

TSharedRef<SWidget> SRailwayRouteWizard::PageView()
{
	auto Page = SNew(SVerticalBox);
	switch (ERailwayWizardPage(Inputs.Page))
	{
	case ERailwayWizardPage::General: General(*Page); break;
	case ERailwayWizardPage::Origin: Origin(*Page); break;
	case ERailwayWizardPage::Reference: Reference(*Page); break;
	case ERailwayWizardPage::Elevation: Elevation(*Page); break;
	case ERailwayWizardPage::Level: Level(*Page); break;
	case ERailwayWizardPage::Imagery: Imagery(*Page); break;
	default: Summary(*Page); break;
	}
	Page->AddSlot().AutoHeight().Padding(0, 10, 0, 0)[SAssignNew(PageIssues, SVerticalBox)];
	return Page;
}

void SRailwayRouteWizard::Add(FRow& Page, const TSharedRef<SWidget>& Widget, const TAttribute<EVisibility>& Visibility)
{
	Page.AddSlot().AutoHeight()[SNew(SBox).Visibility(Visibility)[Widget]];
}

void SRailwayRouteWizard::Heading(FRow& Page, const FText& Text) { Page.AddSlot().AutoHeight().Padding(0, 0, 0, 6)[Title(Text)]; }

void SRailwayRouteWizard::Help(FRow& Page, const FText& Text, const TAttribute<EVisibility>& Visibility) { Add(Page, SNew(SBox).Padding(0, 2, 0, 10)[Paragraph(Text, true)], Visibility); }

void SRailwayRouteWizard::Field(FRow& Page, FName Id, const FText& Label, const FText& Tip, const TSharedRef<SWidget>& Input, const FText& Unit, const TAttribute<EVisibility>& Visibility)
{
	TSharedPtr<SVerticalBox> Box;
	Add(Page,
		SNew(SBox).Padding(0, 4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 4, 12, 0)[SNew(SBox).WidthOverride(170)[SNew(STextBlock).Text(Label).ToolTipText(Tip).AutoWrapText(true)]]
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)[SNew(SBox).ToolTipText(Tip)[Input]]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[SNew(STextBlock).Text(Unit).Visibility(Unit.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)]
				]
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Box, SVerticalBox)]
			]
		], Visibility);
	IssueBoxes.Add(Id, Box);
}

void SRailwayRouteWizard::TextField(FRow& Page, FName Id, FString FRailwayRouteDraft::*Member, const FText& Label, const FText& Tip, const FText& Hint, const FText& Unit, const TAttribute<EVisibility>& Visibility, TFunction<void(const FString&)> Set)
{
	Field(Page, Id, Label, Tip,
		SNew(SEditableTextBox).Tag(Id).HintText(Hint).Text_Lambda([this, Member] { return FText::FromString(Inputs.*Member); })
		.OnTextChanged_Lambda([this, Id, Member, Set](const FText& Text)
		{
			const FString Value = Text.ToString();
			if (Value == Inputs.*Member) return;
			if (Set) Set(Value);
			else Inputs.*Member = Value;
			Changed(Id);
		}), Unit, Visibility);
}

template <class T> TSharedRef<SWidget> SRailwayRouteWizard::Choice(FName Id, T FRailwayRouteDraft::*Member, const TArray<TOption<T>>& Options)
{
	auto Box = SNew(SVerticalBox);
	for (int32 I = 0; I < Options.Num(); ++I)
	{
		const auto& Option = Options[I];
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SCheckBox).Tag(FName(Id, I + 1)).Style(FAppStyle::Get(), "RadioButton").ToolTipText(Option.Tip)
			.IsChecked_Lambda([this, Member, Value = Option.Value] { return Inputs.*Member == Value ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Id, Member, Value = Option.Value](ECheckBoxState)
			{
				if (Inputs.*Member == Value) return;
				Inputs.*Member = Value;
				Changed(Id);
			})
			[SNew(STextBlock).Text(Option.Label).AutoWrapText(true)]
		];
	}
	return Box;
}

void SRailwayRouteWizard::CrsField(FRow& Page, FName Id, FString FRailwayRouteDraft::*Member, uint8 Kind, const FText& Label, const FText& Tip)
{
	Field(Page, Id, Label, Tip,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)[SNew(STextBlock).Text(INVTEXT("EPSG:"))]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(90)[SNew(SEditableTextBox).Tag(Id).Text_Lambda([this, Member] { return FText::FromString(Inputs.*Member); })
			.OnTextChanged_Lambda([this, Id, Member](const FText& Text) { if (Text.ToString() == Inputs.*Member) return; Inputs.*Member = Text.ToString(); Changed(Id); })]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
		[
			SNew(SComboButton).ButtonContent()[SNew(STextBlock).Text(LOCTEXT("Search", "Search..."))]
			.OnGetMenuContent_Lambda([this, Id, Member, Kind]
			{
				return CrsPicker(ERailwayCrsKind(Kind), [this, Id, Member](const FString& Code) { Inputs.*Member = Code; Changed(Id); });
			})
		]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(6, 0)
		[
			SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground()).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text_Lambda([this, Member]
			{
				FRailwayCrsReference Reference;
				const FString Code = (Inputs.*Member).TrimStartAndEnd();
				return !Code.IsEmpty() && Railway::Geo::MakeCrsReference(Code, Reference) == Railway::Geo::EGeoImportStatus::Ok ? FText::FromString(Reference.CachedName) : FText();
			})
		], {}, When([this] { return !Inputs.bUsePreset; }));
}

void SRailwayRouteWizard::General(FRow& Page)
{
	Heading(Page, LOCTEXT("GeneralTitle", "What is the route called?"));
	Help(Page, LOCTEXT("GeneralHelp", "Only the name and the default gauge are needed here. ID and folder are filled from the name and can be changed."));
	TextField(Page, TEXT("Name"), &FRailwayRouteDraft::Name, LOCTEXT("Name", "Name"), LOCTEXT("NameTip", "The name that users see. It can be changed later."), LOCTEXT("NameHint", "for example Selketalbahn"), {}, EVisibility::Visible,
		[this](const FString& Value) { RailwayWizard::SetName(Inputs, Value); });
	Field(Page, TEXT("bGeographic"), LOCTEXT("Kind", "Kind of route"), LOCTEXT("KindTip", "Decides whether the route can use geodata. Fixed after creation."),
		Choice<bool>(TEXT("bGeographic"), &FRailwayRouteDraft::bGeographic, {{true, LOCTEXT("Real", "Real place: with coordinates, for terrain and maps"), {}}, {false, LOCTEXT("Synthetic", "Synthetic: test track without a place on Earth"), {}}}));
	Field(Page, TEXT("Gauge"), LOCTEXT("Gauge", "Default gauge"), LOCTEXT("GaugeTip", "Preset for new tracks. It does not limit the route: every track can have another gauge, and the preset can be changed later in the route asset."),
		Choice<ERailwayDraftGauge>(TEXT("Gauge"), &FRailwayRouteDraft::Gauge, {
			{ERailwayDraftGauge::Mm750, LOCTEXT("Gauge750", "750 mm"), {}}, {ERailwayDraftGauge::Mm900, LOCTEXT("Gauge900", "900 mm"), {}},
			{ERailwayDraftGauge::Mm1000, LOCTEXT("Gauge1000", "1000 mm (metre gauge)"), {}}, {ERailwayDraftGauge::Mm1435, LOCTEXT("Gauge1435", "1435 mm (standard gauge)"), {}},
			{ERailwayDraftGauge::Custom, LOCTEXT("GaugeCustom", "Other gauge"), {}}}));
	TextField(Page, TEXT("CustomGauge"), &FRailwayRouteDraft::CustomGauge, LOCTEXT("OwnGauge", "Gauge"), LOCTEXT("OwnGaugeTip", "Distance between the inner sides of the rail heads, in millimetres."), LOCTEXT("OwnGaugeHint", "for example 760"), LOCTEXT("Millimetres", "mm"),
		When([this] { return Inputs.Gauge == ERailwayDraftGauge::Custom; }));
	TextField(Page, TEXT("Place"), &FRailwayRouteDraft::Place, LOCTEXT("Place", "Place / region"), LOCTEXT("PlaceTip", "Optional. Shown to users; it does not set the position."), LOCTEXT("Optional", "optional"));
	TextField(Page, TEXT("Author"), &FRailwayRouteDraft::Author, LOCTEXT("Author", "Author / route developer"), LOCTEXT("AuthorTip", "Optional. Person or team. It is saved in the route asset, so everybody who gets the route can read it."), LOCTEXT("Optional", "optional"));
	Field(Page, TEXT("Description"), LOCTEXT("Description", "Description"), LOCTEXT("DescriptionTip", "Optional."),
		SNew(SBox).HeightOverride(64)[SNew(SMultiLineEditableTextBox).Tag(TEXT("Description")).AutoWrapText(true).HintText(LOCTEXT("Optional", "optional")).Text_Lambda([this] { return FText::FromString(Inputs.Description); })
			.OnTextChanged_Lambda([this](const FText& Text) { if (Text.ToString() == Inputs.Description) return; Inputs.Description = Text.ToString(); Changed(TEXT("Description")); })]);
	TextField(Page, TEXT("RouteId"), &FRailwayRouteDraft::RouteId, LOCTEXT("Id", "Route ID"), LOCTEXT("IdTip", "Unique name for programs. Other assets refer to it, so do not change it later."), {}, {}, EVisibility::Visible,
		[this](const FString& Value) { RailwayWizard::SetId(Inputs, Value); });
	TextField(Page, TEXT("Folder"), &FRailwayRouteDraft::Folder, LOCTEXT("Folder", "Target folder"), LOCTEXT("FolderTip", "Content folder for the route. It is created if it does not exist. Existing files are never overwritten."), {}, {}, EVisibility::Visible,
		[this](const FString& Value) { Inputs.Folder = Value; Inputs.bFolderEdited = true; });
}

void SRailwayRouteWizard::Origin(FRow& Page)
{
	const auto Real = When([this] { return Inputs.bGeographic; });
	Heading(Page, LOCTEXT("OriginTitle", "Where is the origin?"));
	Help(Page, LOCTEXT("OriginHelp", "The origin is the zero point of the route, for example the first station. All positions are measured from it, and it is locked after creation. Choose a point near the middle or the start of the line."), Real);
	Help(Page, LOCTEXT("OriginLocal", "A synthetic route has no coordinates. Only its direction is needed, and 0 is fine."), When([this] { return !Inputs.bGeographic; }));
	TextField(Page, TEXT("Latitude"), &FRailwayRouteDraft::Latitude, LOCTEXT("Latitude", "Latitude"), LOCTEXT("LatitudeTip", "Decimal degrees with a point, north is positive. Take it from an official map."), LOCTEXT("LatitudeHint", "for example 51.730031"), LOCTEXT("DegreesN", "degrees north"), Real);
	TextField(Page, TEXT("Longitude"), &FRailwayRouteDraft::Longitude, LOCTEXT("Longitude", "Longitude"), LOCTEXT("LongitudeTip", "Decimal degrees with a point, east is positive."), LOCTEXT("LongitudeHint", "for example 11.149353"), LOCTEXT("DegreesE", "degrees east"), Real);
	TextField(Page, TEXT("Height"), &FRailwayRouteDraft::Height, LOCTEXT("Height", "Height above sea level"), LOCTEXT("HeightTip", "In the official height system, in Germany DHHN2016 (NHN). GPS devices often show the height above the ellipsoid, which is about 35 to 50 m larger in Germany."), LOCTEXT("HeightHint", "for example 204.5"), LOCTEXT("Metres", "m"), Real);
	Field(Page, TEXT("HeightSource"), LOCTEXT("HeightSource", "Where is the height from?"), LOCTEXT("HeightSourceTip", "Saved with the route, so that others know how reliable the height is."),
		Choice<ERailwayDraftHeightSource>(TEXT("HeightSource"), &FRailwayRouteDraft::HeightSource, {
			{ERailwayDraftHeightSource::OfficialSurvey, LOCTEXT("Survey", "Official survey or official elevation model, in the height system shown below"), {}},
			{ERailwayDraftHeightSource::Map, LOCTEXT("Map", "Read from a map in this height system"), {}},
			{ERailwayDraftHeightSource::Estimate, LOCTEXT("Estimate", "Estimated or height system unknown"), {}}}), {}, Real);
	TextField(Page, TEXT("HeightNote"), &FRailwayRouteDraft::HeightNote, LOCTEXT("HeightNote", "Note about the source"), LOCTEXT("HeightNoteTip", "Optional, for example the name of the map and the date."), LOCTEXT("Optional", "optional"), {}, Real);
	TextField(Page, TEXT("Heading"), &FRailwayRouteDraft::Heading, LOCTEXT("Heading", "Direction of the X axis"), LOCTEXT("HeadingTip", "Clockwise from true north: 0 is north, 90 is east. It turns the level, not the coordinates. Keep 0 if you are not sure."), {}, LOCTEXT("Degrees", "degrees"));
	Field(Page, TEXT("Systems"), LOCTEXT("Systems", "Coordinate systems"), LOCTEXT("SystemsTip", "They state what the numbers above mean."),
		SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]
		{
			const auto Systems = RailwayWizard::Systems(Inputs);
			if (Systems.Geographic.IsEmpty() && Systems.Vertical.IsEmpty()) return Inputs.bUsePreset ? LOCTEXT("SystemsOpen", "chosen from the position") : LOCTEXT("SystemsManualOpen", "not set yet");
			const auto Code = [](const FString& Value) { return Value.IsEmpty() ? INVTEXT("-") : FText::FromString(Value); };
			return FText::Format(LOCTEXT("SystemsValue", "{0}\nposition EPSG:{1}, height EPSG:{2}, map EPSG:{3}"), Systems.Name.IsEmpty() ? LOCTEXT("OwnSystems", "Set by you") : FText::FromString(Systems.Name), Code(Systems.Geographic), Code(Systems.Vertical), Code(Systems.Projected));
		}), {}, Real);

	auto More = SNew(SVerticalBox);
	Field(*More, TEXT("bUsePreset"), LOCTEXT("Preset", "Choice of systems"), {}, Choice<bool>(TEXT("bUsePreset"), &FRailwayRouteDraft::bUsePreset, {
		{true, LOCTEXT("PresetAuto", "Reviewed preset for the position (Germany)"), {}}, {false, LOCTEXT("PresetManual", "Set coordinate systems myself"), {}}}));
	CrsField(*More, TEXT("GeographicCode"), &FRailwayRouteDraft::GeographicCode, uint8(ERailwayCrsKind::Geographic2D), LOCTEXT("GeographicCode", "Latitude, longitude"), LOCTEXT("GeographicCodeTip", "4258 is ETRS89 (Europe), 4326 is WGS 84 (GPS)."));
	CrsField(*More, TEXT("VerticalCode"), &FRailwayRouteDraft::VerticalCode, uint8(ERailwayCrsKind::Vertical), LOCTEXT("VerticalCode", "Height"), LOCTEXT("VerticalCodeTip", "Official height system of the country. Heights are not converted."));
	CrsField(*More, TEXT("ProjectedCode"), &FRailwayRouteDraft::ProjectedCode, uint8(ERailwayCrsKind::Projected), LOCTEXT("ProjectedCode", "Map projection"), LOCTEXT("ProjectedCodeTip", "Optional. The system of your map data, for example 25832."));
	Field(*More, TEXT("bGroundScale"), LOCTEXT("Scale", "Scale"), LOCTEXT("ScaleTip", "The standard measures lengths on the ellipsoid. At 200 m height this is about 3 cm per km shorter than on the ground."), Choice<bool>(TEXT("bGroundScale"), &FRailwayRouteDraft::bGroundScale, {
		{false, LOCTEXT("ScaleEllipsoid", "Ellipsoid (standard)"), {}}, {true, LOCTEXT("ScaleGround", "True lengths at ground level. Needs the ellipsoidal height of the origin"), {}}}));
	const auto Ground = When([this] { return Inputs.bGroundScale; });
	TextField(*More, TEXT("EllipsoidalHeight"), &FRailwayRouteDraft::EllipsoidalHeight, LOCTEXT("Ellipsoidal", "Ellipsoidal height"), LOCTEXT("EllipsoidalTip", "Height of the origin above the ellipsoid. The wizard does not calculate it, because this needs an official geoid model."), {}, LOCTEXT("Metres", "m"), Ground);
	TextField(*More, TEXT("EllipsoidalHeightSource"), &FRailwayRouteDraft::EllipsoidalHeightSource, LOCTEXT("EllipsoidalSource", "Source of this height"), LOCTEXT("EllipsoidalSourceTip", "For example the official online service that converted it."), {}, {}, Ground);
	const bool bOpen = !Inputs.bUsePreset || Inputs.bGroundScale;
	Add(Page, SNew(SBox).Padding(0, 10)[SNew(SExpandableArea).Tag(TEXT("Wizard.Advanced")).InitiallyCollapsed(!bOpen).AreaTitle(LOCTEXT("Advanced", "Advanced: coordinate systems and scale")).Padding(FMargin(10, 6)).BodyContent()[More]], Real);
}

void SRailwayRouteWizard::Reference(FRow& Page)
{
	Heading(Page, LOCTEXT("ReferenceTitle", "Do you have a line of the route?"));
	Help(Page, LOCTEXT("ReferenceHelp", "A line from a map (KML, KMZ, GeoJSON, GPX or CSV) shows where the route runs. Terrain is prepared along it; it never becomes a track. You can skip this page and add the line later with Tools > Railway > Import Geodata."), When([this] { return Inputs.bGeographic; }));
	Help(Page, LOCTEXT("ReferenceLocal", "A synthetic route has no place on Earth and uses no geodata."), When([this] { return !Inputs.bGeographic; }));
	if (Inputs.bGeographic || !Inputs.Geodata.IsEmpty()) Add(Page, SAssignNew(GeodataPanel, SRailwayGeodataPanel).Session(Geodata).Reference(true));
}

void SRailwayRouteWizard::Elevation(FRow& Page)
{
	Heading(Page, LOCTEXT("ElevationTitle", "How should the terrain be?"));
	Help(Page, LOCTEXT("ElevationHelp", "Choose the folder with your elevation data. The wizard finds the files that the route needs, checks them and shows which part of the corridor they cover. They are assigned to the route when it is created. If you want, the terrain is generated at the same time. The standard values fit most routes."));
	TextField(Page, TEXT("CorridorMeters"), &FRailwayRouteDraft::CorridorMeters, LOCTEXT("Corridor", "Width on each side"), LOCTEXT("CorridorTip", "Distance from the line to the edge of the terrain. 3000 m shows hills in the distance."), {}, LOCTEXT("Metres", "m"));
	Field(Page, TEXT("TerrainLevel"), LOCTEXT("Resolution", "Distance of heights"), LOCTEXT("ResolutionTip", "A smaller distance shows more detail and needs more memory."), Choice<int32>(TEXT("TerrainLevel"), &FRailwayRouteDraft::TerrainLevel, {
		{0, LOCTEXT("Fine", "1 m (standard, for DGM1 data)"), {}}, {1, LOCTEXT("Medium", "4 m (for later versions)"), {}}, {2, LOCTEXT("Coarse", "16 m (for later versions)"), {}}}));
	if (Inputs.bGeographic || !Inputs.Geodata.IsEmpty()) Add(Page, SAssignNew(GeodataPanel, SRailwayGeodataPanel).Session(Geodata).Reference(false));
	if (!Inputs.bGeographic) return;
	Add(Page, SNew(SBox).Padding(0, 18, 0, 6)[Title(LOCTEXT("TerrainTitle", "Terrain"))]);
	Field(Page, TEXT("bTerrain"), LOCTEXT("TerrainWhen", "Generate Landscape"), LOCTEXT("TerrainWhenTip", "A native Unreal Landscape with streaming and collision. It needs a reference line and elevation data."),
		Choice<bool>(TEXT("bTerrain"), &FRailwayRouteDraft::bTerrain, {{true, LOCTEXT("TerrainNow", "Together with the route"), {}}, {false, LOCTEXT("TerrainLater", "Later, with Tools > Railway > Generate Landscape"), {}}}));
	Help(Page, LOCTEXT("TerrainNeeds", "As soon as a reference line and elevation data are chosen and checked, this page shows what will be generated."), When([this] { return Inputs.bTerrain && (!RailwayWizard::WantsTerrain(Inputs) || !Geodata->IsCurrent()); }));
	Add(Page, SAssignNew(TerrainPanel, SRailwayTerrainPanel).Settings(&Inputs.Terrain).OnChanged(FSimpleDelegate::CreateSPLambda(this, [this] { Changed(TEXT("Terrain")); })), When([this] { return RailwayWizard::WantsTerrain(Inputs) && Geodata->IsCurrent(); }));
	TerrainPanel->SetPlan(Terrain);
}

void SRailwayRouteWizard::Level(FRow& Page)
{
	Heading(Page, LOCTEXT("LevelTitle", "In which level?"));
	Help(Page, LOCTEXT("LevelHelp", "The route needs a level with World Partition, which loads large terrain in parts. A new level is the safe choice."));
	Field(Page, TEXT("bNewLevel"), LOCTEXT("LevelKind", "Level"), {}, Choice<bool>(TEXT("bNewLevel"), &FRailwayRouteDraft::bNewLevel, {{true, LOCTEXT("NewLevel", "Create a new level"), {}}, {false, LOCTEXT("OldLevel", "Use an existing level"), {}}}));
	TextField(Page, TEXT("LevelName"), &FRailwayRouteDraft::LevelName, LOCTEXT("LevelName", "Name of the level"), LOCTEXT("LevelNameTip", "The level is saved in the target folder of the route."), {}, {}, When([this] { return Inputs.bNewLevel; }),
		[this](const FString& Value) { Inputs.LevelName = Value; Inputs.bLevelEdited = true; });
	const auto Existing = When([this] { return !Inputs.bNewLevel; });
	Field(Page, TEXT("ExistingLevel"), LOCTEXT("ExistingLevel", "Existing level"), LOCTEXT("ExistingLevelTip", "Only saved World Partition levels of this project."),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text_Lambda([this] { return Inputs.ExistingLevel.IsEmpty() ? LOCTEXT("NoLevel", "not chosen") : FText::FromString(Inputs.ExistingLevel); }).AutoWrapText(true)]
		+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Wizard.ChooseLevel"), LOCTEXT("ChooseLevel", "Choose..."), [this] { ChooseLevel(); })], {}, Existing);
	Field(Page, TEXT("bExistingConfirmed"), LOCTEXT("Confirm", "Confirmation"), {},
		SNew(SCheckBox).Tag(TEXT("bExistingConfirmed")).IsChecked_Lambda([this] { return Inputs.bExistingConfirmed ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this](ECheckBoxState Checked) { Inputs.bExistingConfirmed = Checked == ECheckBoxState::Checked; Changed(TEXT("bExistingConfirmed")); })
		[SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("ConfirmText", "Add the route to this level. Only new actors are added and saved: the route anchor, and terrain, light and sky if chosen. Everything that is there stays as it is."))], {}, Existing);

	Field(Page, TEXT("bEnvironment"), LOCTEXT("Environment", "Light and sky"), LOCTEXT("EnvironmentTip", "Normal Unreal actors that you can change or delete afterwards. There is no weather or time-of-day system."),
		SNew(SCheckBox).Tag(TEXT("bEnvironment")).IsChecked_Lambda([this] { return Inputs.bEnvironment ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this](ECheckBoxState Checked) { Inputs.bEnvironment = Checked == ECheckBoxState::Checked; Changed(TEXT("bEnvironment")); })
		[SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("EnvironmentText", "Create default environment"))]);
	const auto Sky = Inputs.bNewLevel ? FRailwayEnvironmentState() : RailwayEnvironment::InspectLevel(Inputs.ExistingLevel);
	if (Inputs.bNewLevel || !Inputs.ExistingLevel.IsEmpty())
		for (const FText& Line : Sky.Describe()) Help(Page, Line, When([this] { return Inputs.bEnvironment; }));

	auto More = SNew(SVerticalBox);
	Help(*More, LOCTEXT("PlaceHelp", "Place of the origin in the level. Keep 0 unless another route in the same level needs its own place. This is not the geographic position."));
	TextField(*More, TEXT("WorldX"), &FRailwayRouteDraft::WorldX, INVTEXT("X"), {}, {}, LOCTEXT("Metres", "m"));
	TextField(*More, TEXT("WorldY"), &FRailwayRouteDraft::WorldY, INVTEXT("Y"), {}, {}, LOCTEXT("Metres", "m"));
	TextField(*More, TEXT("WorldZ"), &FRailwayRouteDraft::WorldZ, INVTEXT("Z"), {}, {}, LOCTEXT("Metres", "m"));
	const bool bMoved = !RailwayWizard::AnchorLocation(Inputs).IsZero();
	Add(Page, SNew(SBox).Padding(0, 10)[SNew(SExpandableArea).InitiallyCollapsed(!bMoved).AreaTitle(LOCTEXT("AdvancedPlace", "Advanced: place in the level")).Padding(FMargin(10, 6)).BodyContent()[More]]);
}

void SRailwayRouteWizard::Imagery(FRow& Page)
{
	Heading(Page, LOCTEXT("ImageryTitle", "Aerial images"));
	Help(Page, LOCTEXT("ImageryHelp", "Images are not part of this version. You can note what you want to use; it changes nothing in the route. Later they will be projected onto the terrain, whatever material it has. The route works without them."));
	Field(Page, TEXT("Imagery"), LOCTEXT("Imagery", "Planned source"), {}, Choice<ERailwayDraftImagery>(TEXT("Imagery"), &FRailwayRouteDraft::Imagery, {
		{ERailwayDraftImagery::None, LOCTEXT("ImgNone", "None (standard)"), {}},
		{ERailwayDraftImagery::OwnOrthophotos, LOCTEXT("ImgOwn", "Own orthophotos with a licence (not available yet)"), {}},
		{ERailwayDraftImagery::CesiumIon, LOCTEXT("ImgCesium", "Cesium ion (not available yet)"), {}},
		{ERailwayDraftImagery::OtherProvider, LOCTEXT("ImgOther", "Another provider (not available yet)"), {}}}));
	Help(Page, LOCTEXT("ImageryToken", "Access tokens are not asked for and never saved. Do not enter one in any field."));
}

void SRailwayRouteWizard::Summary(FRow& Page)
{
	Heading(Page, LOCTEXT("SummaryTitle", "Check and create"));
	Help(Page, RailwayWizard::HasErrors(Found) ? LOCTEXT("SummaryErrors", "The route cannot be created yet. Correct the errors below.") : LOCTEXT("SummaryOk", "Nothing has been created so far. The files below are created when you press Create Route. The origin is locked then."));
	for (const auto& Issue : Found)
	{
		Page.AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)[IssueLine(Issue)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)
			[Button(NAME_None, FText::Format(LOCTEXT("GoToPage", "Go to {0}"), RailwayWizard::PageName(Issue.Page)), [this, Target = Issue.Page] { GoTo(Target); })]
		];
	}
	auto Lines = RailwayWizard::Summary(Inputs);
	if (Geodata->IsCurrent() && Geodata->Check->Manifest() && !Inputs.Geodata.IsEmpty())
	{
		const int32 At = Lines.IndexOfByPredicate([](const auto& Line) { return Line.bLater; });
		Lines.Insert({{}, LOCTEXT("SumCoverage", "Coverage"), FText::Join(INVTEXT("\n"), RailwayGeodataUi::DescribeCoverage(*Geodata->Check))}, At == INDEX_NONE ? Lines.Num() : At);
	}
	if (RailwayWizard::WantsTerrain(Inputs) && Geodata->IsCurrent())
		if (const int32 At = Lines.IndexOfByPredicate([](const auto& Line) { return Line.bLater; }); At != INDEX_NONE)
			Lines.Insert({{}, LOCTEXT("SumPlan", "Extent"), FText::Join(INVTEXT("\n"), Terrain.Describe(Inputs.Terrain))}, At);
	for (const auto& Line : Lines)
	{
		if (!Line.Topic.IsEmpty()) Page.AddSlot().AutoHeight().Padding(0, 14, 0, 4)[SNew(STextBlock).Text(Line.Topic).Font(FAppStyle::GetFontStyle("NormalFontBold"))];
		Page.AddSlot().AutoHeight().Padding(12, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(170)[Paragraph(Line.Label, true)]]
			+ SHorizontalBox::Slot().FillWidth(1)[Paragraph(Line.Value)]
		];
	}
}

// ---------------------------------------------------------------- actions

void SRailwayRouteWizard::Changed(FName Id)
{
	bUnsaved = true;
	Message = {};
	Edited.Add(Id);
	const bool bLevel = Id == TEXT("bNewLevel") || Id == TEXT("ExistingLevel");
	if (Id == TEXT("bNewLevel")) Inputs.bEnvironment = Inputs.bNewLevel; // an existing level usually has its own light
	Check();
	if (bLevel && State == EPhase::Edit && Inputs.Page == int32(ERailwayWizardPage::Level)) Show(EPhase::Edit); // lists the light of the level
}

void SRailwayRouteWizard::Check()
{
	RailwayWizard::SyncGeodata(Inputs);
	Geodata->SetTarget(RailwayWizard::GeodataTarget(Inputs));
	Found = RailwayWizard::CheckAll(Inputs);
	for (const auto& Problem : Geodata->Problems()) // results of the file check
		if (!Found.ContainsByPredicate([&Problem](const auto& Issue) { return Issue.Code == Problem.Code; })) Found.Add(RailwayWizard::ToIssue(Problem));
	Terrain = {};
	if (RailwayWizard::WantsTerrain(Inputs) && Geodata->IsCurrent() && Geodata->Check->Manifest())
	{
		Terrain = FRailwayTerrainBuild::CheckCorridor(*Geodata->Check->Manifest(), Inputs.Terrain);
		for (const auto& Problem : Terrain.Issues)
			if (!Found.ContainsByPredicate([&Problem](const auto& Issue) { return Issue.Code == Problem.Code; })) Found.Add_GetRef(RailwayWizard::ToIssue(Problem)).bGeodata = false;
	}
	if (TerrainPanel) TerrainPanel->SetPlan(Terrain);
	Found.StableSort([](const auto& A, const auto& B) { return A.Severity > B.Severity; });
	ShowIssues();
}

bool SRailwayRouteWizard::HasPageErrors(ERailwayWizardPage Page) const
{
	return Found.ContainsByPredicate([Page](const auto& Issue) { return Issue.Page == Page && Issue.Severity == ERailwayIssueSeverity::Error; });
}

void SRailwayRouteWizard::ShowIssues()
{
	if (State != EPhase::Edit || !PageIssues || Inputs.Page == int32(ERailwayWizardPage::Summary)) return;
	for (const auto& Box : IssueBoxes) Box.Value->ClearChildren();
	PageIssues->ClearChildren();
	const bool bLeftOnce = (Inputs.VisitedPages & (1 << Inputs.Page)) != 0;
	Geodata->bShowAll = bLeftOnce;
	if (GeodataPanel) GeodataPanel->ShowProblems();
	for (const auto& Issue : Found)
	{
		if (int32(Issue.Page) != Inputs.Page || (Issue.bGeodata && GeodataPanel)) continue; // the panel shows its own
		// An empty field on a new page is not a mistake yet.
		if (!bLeftOnce && Issue.Severity == ERailwayIssueSeverity::Error && !Issue.Field.IsNone() && !Edited.Contains(Issue.Field)) continue;
		const auto* Box = IssueBoxes.Find(Issue.Field);
		(Box ? **Box : *PageIssues).AddSlot().AutoHeight().Padding(0, 4, 0, 2)[IssueLine(Issue)];
	}
}

void SRailwayRouteWizard::GoTo(ERailwayWizardPage Page)
{
	if (State != EPhase::Edit || Page < ERailwayWizardPage::General || Page > ERailwayWizardPage::Summary) return;
	Inputs.VisitedPages |= 1 << Inputs.Page;
	Inputs.Page = int32(Page);
	if (Page == ERailwayWizardPage::Summary) Inputs.VisitedPages |= (1 << int32(ERailwayWizardPage::Create)) - 1; // the summary shows all errors
	Edited.Reset();
	Check();
	if (bUnsaved) SaveDraft(false);
	Show(EPhase::Edit);
}

bool SRailwayRouteWizard::SaveDraft(bool bTell)
{
	FText Error;
	const bool bSaved = RailwayDrafts::Save(Inputs, Error);
	if (bSaved) bUnsaved = false;
	Message = !bSaved ? Error : bTell ? LOCTEXT("Saved", "Draft saved.") : LOCTEXT("AutoSaved", "Draft saved automatically.");
	return bSaved;
}

void SRailwayRouteWizard::RequestClose()
{
	if (State == EPhase::Running)
	{
		bStop = true;
		Message = LOCTEXT("StopFirst", "Stopping after this step. Then you can close the window.");
		return;
	}
	const bool bDraftExists = IFileManager::Get().FileExists(*RailwayDrafts::DraftFile(Inputs.Id));
	if (State == EPhase::Edit && (bUnsaved || bDraftExists))
	{
		const auto Answer = FMessageDialog::Open(EAppMsgType::YesNoCancel, EAppReturnType::Cancel, FText::Format(LOCTEXT("KeepDraft", "Keep the inputs as a draft for later?\n\nYes: the draft is listed when you press New Route again.\nNo: the inputs are deleted.\n\n{0}"),
			bKeptFiles ? LOCTEXT("FilesStay", "The files that were already created stay in the project.") : LOCTEXT("NothingMade", "Nothing was created in the project.")));
		if (Answer == EAppReturnType::Cancel || (Answer == EAppReturnType::Yes && !SaveDraft(true))) return;
		if (Answer == EAppReturnType::No) RailwayDrafts::Delete(Inputs.Id);
	}
	CloseNow();
}

void SRailwayRouteWizard::Create()
{
	if (State != EPhase::Edit && State != EPhase::Stopped) return;
	if (!RailwayWorkspace::AskAboutLevelChanges()) return;
	Failure = {};
	if (!Creation)
	{
		Check();
		FText Error = LOCTEXT("StillErrors", "The route cannot be created yet. The list shows what is missing.");
		if (RailwayWizard::HasErrors(Found) || !RailwayDrafts::Save(Inputs, Error) || !(Creation = FRailwayRouteCreation::Start(Inputs, Error, &*Geodata->Check)))
		{
			Message = Error;
			Show(EPhase::Edit);
			return;
		}
	}
	bStop = false;
	Message = {};
	StepStarted = FPlatformTime::Seconds();
	Show(EPhase::Running);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SRailwayRouteWizard::Step));
}

bool SRailwayRouteWizard::Step(float)
{
	if (State != EPhase::Running) return false;
	if (bStop)
	{
		Failure = LOCTEXT("StoppedByUser", "You stopped the creation.");
		Creation->Pause();
	}
	const int32 Before = Creation->State().Finished;
	if (bStop || !Creation->Run(Failure))
	{
		Message = {};
		Show(EPhase::Stopped);
		return false;
	}
	if (Creation->IsFinished())
	{
		Finish();
		return false;
	}
	if (Creation->State().Finished != Before)
	{
		StepStarted = FPlatformTime::Seconds();
		Show(EPhase::Running);
	}
	return true;
}

void SRailwayRouteWizard::Finish()
{
	// A failure from here on is only a message: the route is complete and saved.
	auto* Workspace = URailwayEditorSubsystem::Get();
	auto* Route = Creation->LoadRoute();
	if (Workspace->OpenRoute(Route, Failure))
	{
		RailwayWorkspace::Open();
		Workspace->Refresh();
		Workspace->Select({{RailwaySelection::Route, Route->GetPathName()}});
		if (const auto* Context = Workspace->Context(); Context && Context->Anchor() && !RailwayWorkspace::ShowTerrain(Route->DefinitionId, Context->Anchor()->GetActorLocation()))
			RailwayWorkspace::FocusPlace(Context->Anchor()->GetActorLocation());
	}
	Creation->Complete();
	bUnsaved = false;
	Show(EPhase::Done);
	if (const auto Window = OpenWindow.Pin()) Window->BringToFront();
}

void SRailwayRouteWizard::ChooseLevel()
{
	FOpenAssetDialogConfig Config;
	Config.DialogTitleOverride = LOCTEXT("ChooseLevelTitle", "Choose a World Partition level");
	Config.DefaultPath = TEXT("/Game");
	Config.AssetClassNames.Add(UWorld::StaticClass()->GetClassPathName());
	const TArray<FAssetData> Chosen = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().CreateModalOpenAssetDialog(Config);
	if (Chosen.IsEmpty()) return;
	Inputs.ExistingLevel = Chosen[0].PackageName.ToString();
	Inputs.bExistingConfirmed = false; // the confirmation belongs to one level
	Changed(TEXT("ExistingLevel"));
}

void SRailwayRouteWizard::OnGeodata()
{
	if (State != EPhase::Edit) return;
	bUnsaved = true; // the only line of a file is chosen by itself
	Check();
	if (Inputs.Page == int32(ERailwayWizardPage::Summary)) Show(EPhase::Edit); // its texts depend on the result
}

#undef LOCTEXT_NAMESPACE

#include "SRailwayLandscapeWindow.h"
#include "ScopedTransaction.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "Interfaces/IMainFrameModule.h"
#include "Materials/MaterialInterface.h"
#include "Misc/MessageDialog.h"
#include "PropertyCustomizationHelpers.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteWizard.h"
#include "RailwayWidgets.h"
#include "RailwayWorkspace.h"
#include "SRailwayGeodataPanel.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SRailwayLandscapeWindow"

using namespace RailwayUi;

namespace
{
TWeakPtr<SWindow> LandscapeWindow;
TWeakPtr<SRailwayLandscapeWindow> LandscapeContent;

void Put(SVerticalBox& Box, const TSharedRef<SWidget>& Widget, float Top = 4, TAttribute<EVisibility> Visibility = EVisibility::Visible)
{
	Box.AddSlot().AutoHeight()[SNew(SBox).Padding(0, Top, 0, 4).Visibility(Visibility)[Widget]];
}
}

// ---------------------------------------------------------------- settings

void SRailwayTerrainPanel::Changed() { OnChanged.ExecuteIfBound(); }

TSharedRef<SWidget> SRailwayTerrainPanel::Row(const FText& Label, const FText& Tip, const TSharedRef<SWidget>& Input) const
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 4, 12, 0)[SNew(SBox).WidthOverride(170)[SNew(STextBlock).Text(Label).ToolTipText(Tip).AutoWrapText(true)]]
		+ SHorizontalBox::Slot().FillWidth(1)[SNew(SBox).ToolTipText(Tip)[Input]];
}

TSharedRef<SWidget> SRailwayTerrainPanel::Check(FName Id, const FText& Text, TFunction<bool()> Get, TFunction<void(bool)> Set)
{
	return SNew(SCheckBox).Tag(Id).IsChecked_Lambda([Get = MoveTemp(Get)] { return Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Set = MoveTemp(Set)](ECheckBoxState State) { Set(State == ECheckBoxState::Checked); Changed(); })[Paragraph(Text)];
}

template <class T> TSharedRef<SWidget> SRailwayTerrainPanel::Choice(FName Id, T FRailwayTerrainSettings::*Member, const TArray<TPair<T, FText>>& Options)
{
	auto Box = SNew(SVerticalBox);
	for (int32 I = 0; I < Options.Num(); ++I)
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SCheckBox).Tag(FName(Id, I + 1)).Style(FAppStyle::Get(), "RadioButton")
			.IsChecked_Lambda([this, Member, Value = Options[I].Key] { return Settings->*Member == Value ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Member, Value = Options[I].Key](ECheckBoxState)
			{
				if (Settings->*Member == Value) return;
				Settings->*Member = Value;
				Changed();
			})
			[Paragraph(Options[I].Value)]
		];
	return Box;
}

void SRailwayTerrainPanel::Construct(const FArguments& Args)
{
	Settings = Args._Settings;
	OnChanged = Args._OnChanged;
	Headroom = FString::SanitizeFloat(Settings->VerticalHeadroomMeters, 0);
	auto Box = SNew(SVerticalBox);
	Put(*Box, SAssignNew(Extent, SVerticalBox));
	Put(*Box, SAssignNew(Gaps, SVerticalBox));
	const auto WithGaps = When([this] { return Plan.HasGaps(); });
	Put(*Box, Row(LOCTEXT("Partial", "Partly covered tiles"), LOCTEXT("PartialTip", "Missing heights are never invented or filled."), Choice<ERailwayLandscapeNoData>(TEXT("Terrain.Gaps"), &FRailwayTerrainSettings::Gaps, {
		{ERailwayLandscapeNoData::SkipIncompleteBlocks, LOCTEXT("GapsSkip", "Leave them out (standard). They can be added when you have more files")},
		{ERailwayLandscapeNoData::ClipToValidData, LOCTEXT("GapsClip", "Use the part with complete heights. If more files come later, these Landscapes must be replaced")}})), 4, WithGaps);
	Put(*Box, Row(LOCTEXT("Accept", "Confirmation"), {}, Check(TEXT("Terrain.AcceptGaps"), LOCTEXT("AcceptText", "Generate the terrain with these gaps"),
		[this] { return !Plan.GapKey.IsEmpty() && Settings->AcceptedGaps == Plan.GapKey; }, [this](bool bOn) { Settings->AcceptedGaps = bOn ? Plan.GapKey : FString(); })), 4, WithGaps);
	Put(*Box, Row(LOCTEXT("Replace", "Replace terrain"), {}, Check(TEXT("Terrain.Replace"), LOCTEXT("ReplaceText", "Replace the existing Landscapes. Painted layers, splines and foliage on them are lost"),
		[this] { return Settings->bReplaceBlocks; }, [this](bool bOn) { Settings->bReplaceBlocks = bOn; })), 4, When([this] { return Settings->bReplaceBlocks || Plan.Has(TEXT("Terrain.Replace")); }));
	Put(*Box, Row(LOCTEXT("Orphans", "Left-over parts"), {}, Check(TEXT("Terrain.Orphans"), LOCTEXT("OrphansText", "Delete the streaming proxies without a Landscape"),
		[this] { return Settings->bRemoveOrphans; }, [this](bool bOn) { Settings->bRemoveOrphans = bOn; })), 4, When([this] { return Settings->bRemoveOrphans || Plan.Has(TEXT("Terrain.Orphans")); }));
	Put(*Box, Row(LOCTEXT("Material", "Material"), LOCTEXT("MaterialTip", "Material of new Landscapes. The SDK never changes it. You can choose another one later in the Details of the Landscape."),
		SNew(SObjectPropertyEntryBox).Tag(TEXT("Terrain.Material")).AllowedClass(UMaterialInterface::StaticClass()).AllowClear(true).DisplayThumbnail(false)
		.ObjectPath_Lambda([this] { return Settings->Material.ToString(); })
		.OnObjectChanged_Lambda([this](const FAssetData& Asset) { Settings->Material = TSoftObjectPtr<UMaterialInterface>(Asset.GetSoftObjectPath()); Changed(); })));
	Put(*Box, Paragraph(LOCTEXT("MaterialHelp", "Without a material the Landscape shows the default of the engine."), true), 0);

	auto More = SNew(SVerticalBox);
	Put(*More, Paragraph(LOCTEXT("AdvancedHelp", "Keep the standard values if you are not sure. After the first generation a change replaces the existing Landscapes."), true));
	Put(*More, Row(LOCTEXT("Block", "Size of a Landscape"), LOCTEXT("BlockTip", "Each tile of 1020 m consists of one or more Landscapes."), Choice<int32>(TEXT("Terrain.Block"), &FRailwayTerrainSettings::ComponentsPerBlock, {
		{4, LOCTEXT("Block4", "1020 m: 4 x 4 components (standard)")}, {2, LOCTEXT("Block2", "510 m: 2 x 2 components, four Landscapes per tile")}})));
	Put(*More, Row(LOCTEXT("Proxy", "Size of a streaming proxy"), LOCTEXT("ProxyTip", "World Partition loads and unloads the Landscape in these parts."), Choice<int32>(TEXT("Terrain.Proxy"), &FRailwayTerrainSettings::WorldPartitionGridSize, {
		{2, LOCTEXT("Proxy2", "510 m: 2 x 2 components (standard)")}, {1, LOCTEXT("Proxy1", "255 m: one component, more files")}})));
	Put(*More, Row(LOCTEXT("Headroom", "Height reserve"), LOCTEXT("HeadroomTip", "Space above and below the terrain for own changes. It is fixed with the first generation."), SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(90)[SNew(SEditableTextBox).Tag(TEXT("Terrain.Headroom")).Text_Lambda([this] { return FText::FromString(Headroom); }).OnTextChanged_Lambda([this](const FText& New)
		{
			if (New.ToString() == Headroom) return;
			Headroom = New.ToString();
			if (!RailwayWizard::ParseNumber(Headroom, Settings->VerticalHeadroomMeters)) Settings->VerticalHeadroomMeters = -1; // the check reports it
			Changed();
		})]]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)[SNew(STextBlock).Text(LOCTEXT("Metres", "m"))]));
	Put(*Box, SNew(SExpandableArea).Tag(TEXT("Terrain.Advanced")).InitiallyCollapsed(true).AreaTitle(LOCTEXT("Advanced", "Advanced: Landscape layout")).Padding(FMargin(10, 6)).BodyContent()[More], 8);
	ChildSlot[Box];
}

void SRailwayTerrainPanel::SetPlan(const FRailwayTerrainPlan& NewPlan)
{
	Plan = NewPlan;
	Extent->ClearChildren();
	Gaps->ClearChildren();
	if (Plan.Cost.TilesFull + Plan.Cost.TilesPartial + Plan.Cost.TilesMissing + Plan.Cost.TilesUnknown == 0) return;
	for (const FText& Line : Plan.Describe(*Settings)) Put(*Extent, Paragraph(Line), 0);
	if (!Plan.HasGaps()) return;
	const auto List = [this](const FText& Label, const TArray<FString>& Tiles)
	{
		constexpr int32 MaxNames = 40;
		if (Tiles.IsEmpty()) return;
		TArray<FString> Names = Tiles;
		const int32 More = FMath::Max(0, Names.Num() - MaxNames);
		Names.SetNum(Names.Num() - More);
		Put(*Gaps, Paragraph(FText::Format(LOCTEXT("GapList", "{0} ({1}): {2}{3}"), Label, Tiles.Num(), FText::FromString(FString::Join(Names, TEXT(", "))), More ? FText::Format(LOCTEXT("GapMore", " and {0} more"), More) : FText()), true), 0);
	};
	List(LOCTEXT("GapPartial", "Partly covered"), Plan.PartialTiles);
	List(LOCTEXT("GapMissing", "Without elevation data, no terrain there"), Plan.MissingTiles);
}

// ---------------------------------------------------------------- window

TSharedPtr<SRailwayLandscapeWindow> SRailwayLandscapeWindow::Current() { return LandscapeContent.Pin(); }

TSharedPtr<SRailwayLandscapeWindow> SRailwayLandscapeWindow::Open()
{
	if (const auto Window = LandscapeWindow.Pin())
	{
		Window->BringToFront(true);
		return LandscapeContent.Pin();
	}
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	FText Why;
	if (IAssetRegistry::GetChecked().IsLoadingAssets()) Why = LOCTEXT("StillLoading", "The editor is still reading the project. Try again in a moment.");
	else if (!Context || !Context->Route.IsValid()) Why = LOCTEXT("NoRoute", "Open the route first.");
	if (!Why.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, Why);
		return nullptr;
	}
	const auto Content = SNew(SRailwayLandscapeWindow, Context->Route.Get());
	const auto Window = SNew(SWindow).Title(FText::Format(LOCTEXT("Window", "Generate Landscape: {0}"), Context->Route->DisplayName)).ClientSize(FVector2D(860, 760)).MinWidth(700).MinHeight(480).SupportsMinimize(false)[Content];
	Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([](const TSharedRef<SWindow>&) { if (const auto Open = Current()) Open->RequestClose(); }));
	LandscapeWindow = Window;
	LandscapeContent = Content;
	const auto Parent = FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").GetParentWindow();
	if (Parent) FSlateApplication::Get().AddWindowAsNativeChild(Window, Parent.ToSharedRef());
	else FSlateApplication::Get().AddWindow(Window);
	return Content;
}

void SRailwayLandscapeWindow::CloseNow()
{
	if (const auto Window = LandscapeWindow.Pin())
	{
		Window->SetRequestDestroyWindowOverride({});
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().RequestDestroyWindow(Window.ToSharedRef());
	}
	LandscapeWindow.Reset();
	LandscapeContent.Reset();
}

void SRailwayLandscapeWindow::RequestClose()
{
	if (IsBusy())
	{
		if (Build->IsRollingBack()) return; // runs to its end
		if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("StopRun", "The terrain is still being generated. Stop it? Finished tiles are saved, and you can continue later.")) != EAppReturnType::Yes) return;
		if (IsBusy()) Build->Cancel();
	}
	CloseNow();
}

void SRailwayLandscapeWindow::Construct(const FArguments&, URailwayRouteDefinition* InRoute)
{
	Route.Reset(InRoute);
	Settings = FRailwayTerrainBuild::SettingsFor(*Route, GEditor->GetEditorWorldContext().World());
	ChildSlot
	[
		SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SNew(SScrollBox) + SScrollBox::Slot().Padding(20, 16)
				[
					SNew(SVerticalBox).IsEnabled_Lambda([this] { return !IsBusy(); })
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(ReportBox, SVerticalBox)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
					[
						SNew(SCheckBox).Tag(TEXT("Landscape.Terrain")).IsChecked_Lambda([this] { return bTerrain ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bTerrain = State == ECheckBoxState::Checked; })[Title(LOCTEXT("TerrainTitle", "Terrain"))]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SVerticalBox).Visibility(When([this] { return bTerrain; }))
						+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Panel, SRailwayTerrainPanel).Settings(&Settings).OnChanged(FSimpleDelegate::CreateSP(this, &SRailwayLandscapeWindow::Refresh))]
						+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Issues, SVerticalBox)]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 18, 0, 6)
					[
						SNew(SCheckBox).Tag(TEXT("Landscape.Environment")).IsChecked_Lambda([this] { return bEnvironment ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bEnvironment = State == ECheckBoxState::Checked; })[Title(LOCTEXT("SkyTitle", "Create default environment"))]
					]
					+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(When([this] { return bEnvironment; }))[SAssignNew(SkyBox, SVerticalBox)]]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSeparator).Thickness(1)]
			+ SVerticalBox::Slot().AutoHeight().Padding(12, 10)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Tag(TEXT("Landscape.Message")).AutoWrapText(true).Text_Lambda([this]
					{
						return IsBusy() ? FText::Format(LOCTEXT("Busy", "{0}\nTime so far: {1}"), Build->What(), FText::AsTimespan(FTimespan::FromSeconds(FMath::FloorToDouble(Build->ElapsedSeconds())))) : Text;
					})]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 12, 0)[SNew(SProgressBar).Visibility(When([this] { return IsBusy(); })).Percent_Lambda([this] { return TOptional<float>(Build ? float(Build->Fraction()) : 0.f); })]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[SNew(SBox).Visibility(When([this] { FText Ignored; return Build && Build->CanRollBack(Ignored); }))
					[Button(TEXT("Landscape.RollBack"), LOCTEXT("RollBack", "Remove New Terrain..."), [this] { RollBack(); }, false, LOCTEXT("RollBackTip", "Deletes the Landscapes that this run has created. Only possible until the window is closed."))]]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[SNew(SBox).Visibility(When([this] { return IsBusy() && !Build->IsRollingBack(); }))
					[Button(TEXT("Landscape.Stop"), LOCTEXT("Stop", "Stop"), [this] { if (IsBusy()) Build->Cancel(); }, false, LOCTEXT("StopTip", "Stops after the present tile. Finished tiles are saved."))]]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[SNew(SBox).Visibility(When([this] { return !IsBusy() && Plan.Has(TEXT("Terrain.Inconsistent")); }))
					[Button(TEXT("Landscape.Align"), LOCTEXT("Align", "Take Over Values"), [this]
					{
						FText Error;
						Text = FRailwayGeodataImport::AlignTerrain(*Route, Error) ? LOCTEXT("Aligned", "The terrain settings now match the elevation data.") : Error;
						URailwayEditorSubsystem::Get()->Refresh();
						Refresh();
					}, false, LOCTEXT("AlignTip", "Writes line and width of the checked elevation data to the terrain settings of the route."))]]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[SNew(SBox).Visibility(When([this] { return !IsBusy(); }))[Button(TEXT("Landscape.Close"), LOCTEXT("Close", "Close"), [this] { RequestClose(); })]]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[Button(TEXT("Landscape.Generate"), LOCTEXT("Generate", "Generate"), [this] { Generate(); }, true, LOCTEXT("GenerateTip", "Creates and saves what is listed above. The Undo history of the editor is cleared."),
					TAttribute<bool>::CreateLambda([this] { return !IsBusy() && ((bTerrain && (Plan.TilesToGenerate() > 0 || Plan.bRefresh)) || (bEnvironment && !Sky.Missing().IsEmpty()) || (bTerrain && Plan.Has(TEXT("Terrain.Unsaved")))); }))]
			]
		]
	];
	Refresh();
	bTerrain = !Plan.Has(TEXT("Terrain.NotReady")); // light and sky do not need geodata
}

void SRailwayLandscapeWindow::Refresh()
{
	UWorld* World = GEditor->GetEditorWorldContext().World();
	Plan = FRailwayTerrainBuild::Check(*Route, World, Settings);
	Sky = RailwayEnvironment::Inspect(World);
	Show();
}

void SRailwayLandscapeWindow::Show()
{
	Panel->SetPlan(Plan);
	Issues->ClearChildren();
	auto Sorted = Plan.Issues;
	Sorted.StableSort([](const auto& A, const auto& B) { return A.Severity > B.Severity; });
	for (const auto& Problem : Sorted) Put(*Issues, IssueLine(RailwayGeodataUi::ToIssue(Problem)));
	SkyBox->ClearChildren();
	for (const FText& Line : Sky.Describe()) Put(*SkyBox, Paragraph(Line), 0);
	Put(*SkyBox, Paragraph(LOCTEXT("SkyHelp", "These are normal Unreal actors in the folder 'Environment'. You can change or delete them. There is no weather or time-of-day system."), true), 0);
	ReportBox->ClearChildren();
	if (!Build || !Build->IsFinished()) return;
	Put(*ReportBox, Title(Build->WasRolledBack() ? LOCTEXT("ReportBack", "The new terrain was removed") : Build->Succeeded() ? LOCTEXT("ReportOk", "The terrain is generated and saved") : LOCTEXT("ReportStopped", "The generation has stopped")), 0);
	if (!Build->GetError().IsEmpty()) Put(*ReportBox, IssueLine({Build->WasCancelled() ? ERailwayIssueSeverity::Info : ERailwayIssueSeverity::Error, NAME_None, Build->GetError(), LOCTEXT("ReportFix", "Generate continues with the open tiles.")}));
	for (const FText& Line : Build->Report()) Put(*ReportBox, Paragraph(Line), 0);
	Put(*ReportBox, SNew(SSeparator).Thickness(1), 8);
}

void SRailwayLandscapeWindow::Generate()
{
	if (IsBusy() || !RailwayWorkspace::AskAboutLevelChanges()) return;
	Text = {};
	bFailed = false;
	if (!bTerrain || (!Plan.HasErrors() && Plan.TilesToGenerate() == 0 && !Plan.bRefresh))
	{
		AddEnvironment();
		Refresh();
		return;
	}
	Build = FRailwayTerrainBuild::Start(*Route, GEditor->GetEditorWorldContext().World(), Settings, Text);
	bFailed = !Build;
	if (Build) Run();
	else Refresh();
}

void SRailwayLandscapeWindow::RollBack()
{
	if (!Build || IsBusy() || FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("ConfirmRollBack", "Delete the Landscapes that this run has created? This cannot be undone. Landscapes that you have changed since stay.")) != EAppReturnType::Yes) return;
	if (!RailwayWorkspace::AskAboutLevelChanges()) return;
	if (Build->RollBack(Text)) Run();
}

void SRailwayLandscapeWindow::Run() { FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SRailwayLandscapeWindow::Step)); }

/** One step per frame. A core ticker, because Slate timers stop while the window is not drawn. */
bool SRailwayLandscapeWindow::Step(float)
{
	if (IsBusy() && Build->Step()) return true;
	Finish();
	return false;
}

void SRailwayLandscapeWindow::Finish()
{
	const bool bBack = Build->WasRolledBack();
	bFailed = !Build->Succeeded() && !bBack;
	Text = bBack ? LOCTEXT("RolledBack", "The new terrain was removed.") : bFailed ? Build->GetError() : LOCTEXT("Done", "The terrain is generated and saved with the level.");
	if (Build->Succeeded() && bEnvironment) AddEnvironment();
	auto* Workspace = URailwayEditorSubsystem::Get();
	Workspace->Refresh();
	if (const auto* Context = Workspace->Context(); Build->Succeeded() && Context && Context->Anchor()) RailwayWorkspace::ShowTerrain(Route->DefinitionId, Context->Anchor()->GetActorLocation());
	Settings.bReplaceBlocks = Settings.bRemoveOrphans = false; // a confirmation is for one run
	Refresh();
}

void SRailwayLandscapeWindow::AddEnvironment()
{
	if (!bEnvironment) return;
	TArray<FString> Packages;
	FText Error;
	FScopedTransaction Transaction(LOCTEXT("SkyUndo", "Add Light and Sky"));
	const bool bOk = RailwayEnvironment::Create(GEditor->GetEditorWorldContext().World(), Packages, Error);
	if (!bOk || Packages.IsEmpty()) Transaction.Cancel();
	bFailed |= !bOk;
	const FText Line = !bOk ? Error : Packages.IsEmpty() ? FText() : LOCTEXT("SkyAdded", "Light and sky were added.");
	if (!Line.IsEmpty()) Text = Text.IsEmpty() ? Line : FText::Format(LOCTEXT("Both", "{0} {1}"), Text, Line);
}

#undef LOCTEXT_NAMESPACE

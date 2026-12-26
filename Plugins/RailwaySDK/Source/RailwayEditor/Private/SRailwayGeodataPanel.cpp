#include "SRailwayGeodataPanel.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CrsCatalog.h"
#include "DesktopPlatformModule.h"
#include "EditorDirectories.h"
#include "Framework/Application/SlateApplication.h"
#include "GeoDataRoots.h"
#include "GeoDataSettings.h"
#include "Interfaces/IMainFrameModule.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteWizard.h"
#include "RailwayWidgets.h"
#include "SRailwayTileMap.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "SRailwayGeodataPanel"

using namespace RailwayUi;

namespace RailwayGeodataUi
{
static TWeakPtr<SWindow> GeodataWindow;
static TWeakPtr<SRailwayGeodataWindow> GeodataContent;

FRailwayEditorIssue ToIssue(const FRailwayGeodataProblem& Problem)
{
	FRailwayEditorIssue Issue;
	Issue.Severity = Problem.Severity == ERailwayGeoDiagnosticSeverity::Error ? ERailwayIssueSeverity::Error : Problem.Severity == ERailwayGeoDiagnosticSeverity::Warning ? ERailwayIssueSeverity::Warning : ERailwayIssueSeverity::Info;
	Issue.Code = Problem.Code;
	Issue.What = Problem.What;
	Issue.Fix = Problem.Fix;
	return Issue;
}

FText StateName(ERailwayGeoFileState State)
{
	switch (State)
	{
	case ERailwayGeoFileState::Checking: return LOCTEXT("StateChecking", "Being checked");
	case ERailwayGeoFileState::Valid: return LOCTEXT("StateValid", "Valid");
	case ERailwayGeoFileState::Partial: return LOCTEXT("StatePartial", "Partly suitable");
	case ERailwayGeoFileState::Invalid: return LOCTEXT("StateInvalid", "Invalid");
	case ERailwayGeoFileState::NotNeeded: return LOCTEXT("StateNotNeeded", "Not needed");
	default: return LOCTEXT("StateNotChecked", "Not checked yet");
	}
}

static const FSlateBrush* StateIcon(ERailwayGeoFileState State)
{
	return FAppStyle::GetBrush(State == ERailwayGeoFileState::Valid ? "Icons.SuccessWithColor" : State == ERailwayGeoFileState::Partial ? "Icons.WarningWithColor"
		: State == ERailwayGeoFileState::Invalid ? "Icons.ErrorWithColor" : State == ERailwayGeoFileState::Checking ? "Icons.Refresh" : "Icons.Minus");
}

static FText Rounded(double Value, int32 Digits = 0)
{
	FNumberFormattingOptions Options;
	Options.SetMaximumFractionalDigits(Digits).SetMinimumFractionalDigits(Digits);
	return FText::AsNumber(Value, &Options);
}

static FText CrsText(const FString& Code, bool bFromFile)
{
	return Code.IsEmpty() ? LOCTEXT("CrsOpen", "not known") : FText::Format(bFromFile ? LOCTEXT("CrsFile", "{0} (from the file)") : LOCTEXT("CrsUser", "{0} (set by you)"), FText::FromString(Code));
}

TArray<FText> DescribeCoverage(const FRailwayGeodataCheck& Check)
{
	TArray<FText> Lines;
	const auto* Manifest = Check.Manifest();
	if (!Manifest) return Lines;
	const auto& C = Check.Coverage();
	Lines.Add(FText::Format(LOCTEXT("PlanLine", "Line {0} km, corridor {1} m on each side: {2} tiles of 1 km"), Rounded(Manifest->CentrelineLengthMeters / 1000, 2), Rounded(Manifest->Corridor.HalfWidthMeters), C.Tiles()));
	if (C.Unknown < C.Tiles())
	{
		Lines.Add(FText::Format(LOCTEXT("CoverageLine", "{0} complete, {1} partly covered, {2} without heights{3}"), C.Full, C.Partial, C.Missing, C.Unknown ? FText::Format(LOCTEXT("UnknownTiles", ", {0} not checked"), C.Unknown) : FText()));
		Lines.Add(FText::Format(LOCTEXT("ShareLine", "Heights for {0} % of the area"), Rounded(100 * C.ValidShare, 1)));
		Lines.Add(C.CoveredHalfWidthMeters >= Manifest->Corridor.HalfWidthMeters ? LOCTEXT("WholeWidth", "The whole corridor has heights.")
			: C.CoveredHalfWidthMeters >= 10 ? FText::Format(LOCTEXT("WidthLine", "Complete up to {0} m on each side of the line"), Rounded(C.CoveredHalfWidthMeters)) : LOCTEXT("NoWidth", "A part of the line itself has no heights."));
	}
	if (C.Needed.bIsValid)
	{
		const int32 Digits = C.Needed.GetSize().GetMax() < 10 ? 4 : 0;
		Lines.Add(FText::Format(LOCTEXT("NeededLine", "Needed area in {0}: X {1} to {2}, Y {3} to {4}"), FText::FromString(C.Crs), Rounded(C.Needed.Min.X, Digits), Rounded(C.Needed.Max.X, Digits), Rounded(C.Needed.Min.Y, Digits), Rounded(C.Needed.Max.Y, Digits)));
	}
	if (C.Cost.TilesToGenerate > 0)
		Lines.Add(FText::Format(LOCTEXT("CostLine", "Estimate for the terrain later: {0} tiles, up to {1} of memory, about {2} min"), C.Cost.TilesToGenerate, FText::AsMemory(C.Cost.PeakLandscapeBytes), Rounded(FMath::Max(1.0, C.Cost.Seconds / 60))));
	return Lines;
}
}

using namespace RailwayGeodataUi;

// ---------------------------------------------------------------- panel

void SRailwayGeodataPanel::Construct(const FArguments& Args)
{
	Session = Args._Session;
	bReference = Args._Reference;
	auto Box = SNew(SVerticalBox);
	const auto Put = [&Box](const TSharedRef<SWidget>& Widget) { Box->AddSlot().AutoHeight().Padding(0, 4)[Widget]; };
	Put(SAssignNew(SourceBox, SBox));
	Put(SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Geodata.Check"), LOCTEXT("Check", "Check Files"), [this] { Session->CheckNow(); }, false, LOCTEXT("CheckTip", "Reads the files again. Unchanged files are only compared, so this is quick."),
			TAttribute<bool>::CreateLambda([this] { return Session->HasWork() && !Session->Check->IsRunning(); }))]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(10, 0)
		[
			SNew(SVerticalBox).Visibility(When([this] { return Session->IsBusy(); }))
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Tag(TEXT("Geodata.Progress")).Text_Lambda([this] { return Session->Check->IsRunning() ? Session->Check->What() : LOCTEXT("Soon", "The check starts in a moment"); }).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[SNew(SProgressBar).Percent_Lambda([this] { return TOptional<float>(Session->Check->IsRunning() ? float(Session->Check->Fraction()) : 0.f); })]
		]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).Visibility(When([this] { return Session->IsBusy(); }))[Button(TEXT("Geodata.Cancel"), LOCTEXT("CancelCheck", "Stop"), [this] { Session->Cancel(); })]]);
	Put(SAssignNew(OtherProblems, SVerticalBox));
	Put(SAssignNew(FileBox, SBox));
	if (bReference) Put(SAssignNew(LineBox, SBox));
	else Put(SAssignNew(HintBox, SBox));
	Put(Systems());
	if (!bReference) Put(SAssignNew(CoverageBox, SBox));
	Put(Provenance());
	ChildSlot[Box];
	Session->OnInputs.AddSP(this, &SRailwayGeodataPanel::Refresh);
	Session->OnDone.AddSP(this, &SRailwayGeodataPanel::Refresh);
	Session->OnStep.AddSP(this, &SRailwayGeodataPanel::ShowFiles);
	Refresh();
}

void SRailwayGeodataPanel::ShowFiles() { FileBox->SetContent(Files()); }

void SRailwayGeodataPanel::Refresh()
{
	SourceBox->SetContent(Sources());
	ShowFiles();
	if (LineBox) LineBox->SetContent(Lines());
	if (HintBox) HintBox->SetContent(Hint());
	if (CoverageBox) CoverageBox->SetContent(Coverage());
	ShowProblems();
}

void SRailwayGeodataPanel::ShowProblems()
{
	for (const auto& Box : ProblemBoxes) Box.Value->ClearChildren();
	OtherProblems->ClearChildren();
	if (!Refused.IsEmpty()) OtherProblems->AddSlot().AutoHeight().Padding(0, 2)[IssueLine({ERailwayIssueSeverity::Error, NAME_None, Refused, {}})];
	for (const auto& Problem : Session->Problems())
	{
		if (Problem.bReference != bReference || Problem.Code == TEXT("Geodata.NotChecked")) continue; // the progress is visible anyway
		if (Problem.Code.ToString().StartsWith(TEXT("Provenance.")) && !Session->bShowAll && !Session->Edited.Contains(Problem.Field)) continue;
		const auto* Box = ProblemBoxes.Find(Problem.Field);
		(Box ? **Box : *OtherProblems).AddSlot().AutoHeight().Padding(0, 3)[IssueLine(ToIssue(Problem))];
	}
}

void SRailwayGeodataPanel::Tell(const FText& Error)
{
	Refused = Error;
	ShowProblems();
}

TSharedRef<SWidget> SRailwayGeodataPanel::Sources()
{
	auto Box = SNew(SVerticalBox);
	const auto Row = [&Box](const FRailwayGeodataEntry& Entry, TFunction<void()> Remove)
	{
		const FText Name = FText::FromString(Entry.DataRoot.ToString() + (Entry.Path.IsEmpty() ? FString() : TEXT(" / ") + Entry.Path));
		Box->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)[SNew(SBox).WidthOverride(16).HeightOverride(16)[SNew(SImage).Image(FAppStyle::GetBrush(Entry.bFolder ? "Icons.FolderClosed" : "Icons.Import"))]]
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(Entry.bFolder ? FText::Format(LOCTEXT("FolderRow", "{0}  (folder with its subfolders)"), Name) : Name).OverflowPolicy(ETextOverflowPolicy::MiddleEllipsis)]
			+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Geodata.Remove"), LOCTEXT("Remove", "Remove"), MoveTemp(Remove), false, LOCTEXT("RemoveTip", "Only removes it from this list. The files stay where they are."))]
		];
	};
	auto Buttons = SNew(SHorizontalBox);
	const auto Put = [&Buttons](const TSharedRef<SWidget>& Widget) { Buttons->AddSlot().AutoWidth().Padding(0, 0, 6, 0)[Widget]; };
	if (bReference)
	{
		if (Session->Inputs.Reference.IsSet()) Row(Session->Inputs.Reference, [this] { Session->RemoveReference(); });
		else if (Session->Target.Existing && !Session->Target.Existing->Corridor.Reference.IsNull())
			Box->AddSlot().AutoHeight().Padding(0, 2)[Paragraph(FText::Format(LOCTEXT("HasLine", "The route already uses the line {0}. It stays unless you choose another file."), FText::FromString(Session->Target.Existing->Corridor.Reference.GetAssetName())), true)];
		Put(Button(TEXT("Geodata.ChooseReference"), Session->Inputs.Reference.IsSet() ? LOCTEXT("ChooseOther", "Choose Another File...") : LOCTEXT("ChooseLine", "Choose File..."), [this] { ChooseFiles(false); }, !Session->Inputs.Reference.IsSet(), LOCTEXT("ChooseLineTip", "KML, KMZ, GeoJSON, GPX or CSV. The file stays where it is.")));
		if (!Session->Inputs.Reference.IsSet())
			for (const auto& Candidate : Session->Check->ReferenceCandidates())
				Put(Button(TEXT("Geodata.UseCandidate"), FText::Format(LOCTEXT("UseCandidate", "Use {0}"), FText::FromString(FPaths::GetCleanFilename(Candidate.Path))), [this, Candidate]
				{
					FText Error;
					if (!Session->ChooseReference(URailwayGeoDataSettings::ResolveDataRoot(Candidate.DataRoot) / Candidate.Path, Error)) Tell(Error);
				}, false, LOCTEXT("CandidateTip", "Found in the folder with the elevation data.")));
	}
	else
	{
		for (int32 I = 0; I < Session->Inputs.Elevation.Num(); ++I) Row(Session->Inputs.Elevation[I], [this, I] { Session->RemoveElevation(I); });
		if (Session->Target.Existing)
			for (const auto& Set : Session->Target.Existing->SourceSets)
				Box->AddSlot().AutoHeight().Padding(0, 2)[Paragraph(FText::Format(LOCTEXT("HasSet", "Already in the route: {0}"), FText::FromString(Set.DataRoot.ToString() + (Set.Files.IsEmpty() && Set.Directory.IsEmpty() ? FString() : TEXT(" / ") + (Set.Files.IsEmpty() ? Set.Directory : FString::Join(Set.Files, TEXT(", ")))))), true)];
		Put(Button(TEXT("Geodata.AddFolder"), LOCTEXT("AddFolder", "Add Folder..."), [this] { ChooseFiles(true); }, Session->Inputs.Elevation.IsEmpty(), LOCTEXT("AddFolderTip", "The whole folder is searched. Files that are not needed are recognised.")));
		Put(Button(TEXT("Geodata.AddFiles"), LOCTEXT("AddFiles", "Add Files..."), [this] { ChooseFiles(false); }, false, LOCTEXT("AddFilesTip", "GeoTIFF, ASC or XYZ. The files stay where they are.")));
	}
	Box->AddSlot().AutoHeight().Padding(0, 4)[Buttons];
	TSharedPtr<SVerticalBox> Problems;
	Box->AddSlot().AutoHeight()[SAssignNew(Problems, SVerticalBox)];
	ProblemBoxes.Add(bReference ? TEXT("Reference") : TEXT("Elevation"), Problems);
	return Box;
}

TSharedRef<SWidget> SRailwayGeodataPanel::Files() const
{
	constexpr int32 Limit = 200;
	auto Rows = !Session->HasWork() ? TArray<FRailwayGeodataFile>() : Session->Check->Files().FilterByPredicate([this](const auto& F) { return F.bReference == bReference; });
	if (Rows.IsEmpty()) return SNullWidget::NullWidget;
	const int32 All = Rows.Num();
	// Problems first; the order of the files does not change otherwise.
	Rows.StableSort([](const auto& A, const auto& B) { return (A.State == ERailwayGeoFileState::Invalid) > (B.State == ERailwayGeoFileState::Invalid); });
	if (All > Limit) Rows.SetNum(Limit);
	auto Box = SNew(SVerticalBox);
	for (const auto& File : Rows)
	{
		auto Texts = SNew(SVerticalBox);
		const auto Line = [&Texts](const FText& Text, bool bSubdued) { if (!Text.IsEmpty()) Texts->AddSlot().AutoHeight()[Paragraph(Text, bSubdued)]; };
		Line(FText::Format(LOCTEXT("FileHead", "{0}: {1}"), FText::FromString(FPaths::GetCleanFilename(File.Path)), StateName(File.State)), false);
		if (!File.Format.IsEmpty())
			Line(FText::Format(LOCTEXT("FileContent", "{0}, {1}. {2}{3}"), FText::FromString(File.Format), FText::AsMemory(uint64(File.SizeBytes)), File.Content, File.Tiles ? FText::Format(LOCTEXT("FileTiles", ". Used in {0} {0}|plural(one=tile,other=tiles)"), File.Tiles) : FText()), true);
		if (!File.Format.IsEmpty())
			Line(FText::Format(bReference && File.Vertical.IsEmpty() ? LOCTEXT("FileCrsLine", "Position {0}") : LOCTEXT("FileCrs", "Position {0}, heights {1}"), CrsText(File.Horizontal, File.bHorizontalFromFile), CrsText(File.Vertical, File.bVerticalFromFile)), true);
		Line(File.Message, false);
		Line(File.Fix, true);
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 1, 8, 0)[SNew(SBox).WidthOverride(16).HeightOverride(16)[SNew(SImage).Image(StateIcon(File.State))]]
			+ SHorizontalBox::Slot().FillWidth(1)[Texts]
		];
	}
	const int32 Others = bReference ? 0 : Session->Check->OtherFiles();
	if (All > Limit || Others)
		Box->AddSlot().AutoHeight().Padding(0, 3)[Paragraph(All > Limit ? FText::Format(LOCTEXT("MoreFiles", "{0} of {1} files are shown."), Limit, All) : FText::Format(LOCTEXT("OtherFiles", "{0} other {0}|plural(one=file,other=files) in the folder {0}|plural(one=is,other=are) not geodata and stay unused."), Others), true)];
	return SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Header")).Padding(10, 6)[SNew(SBox).MaxDesiredHeight(300)[SNew(SScrollBox) + SScrollBox::Slot()[Box]]];
}

TSharedRef<SWidget> SRailwayGeodataPanel::Lines()
{
	auto Box = SNew(SVerticalBox);
	const auto& Found = Session->Check->Lines();
	if (Found.IsEmpty() || !Session->IsCurrent()) return Box;
	Box->AddSlot().AutoHeight().Padding(0, 4)[SNew(STextBlock).Text(LOCTEXT("LinesTitle", "Lines in the file. Terrain is prepared along the selected ones:")).AutoWrapText(true)];
	constexpr int32 Limit = 200;
	for (int32 I = 0; I < FMath::Min(Found.Num(), Limit); ++I)
	{
		const auto& Line = Found[I];
		FText Text = FText::Format(LOCTEXT("LineRow", "{0}: {1} km, {2} points, {3} m from the origin"), FText::FromString(Line.Name.IsEmpty() ? Line.Id : Line.Name), Rounded(Line.LengthMeters / 1000, 3), Line.Points, Rounded(Line.DistanceToOriginMeters));
		if (Line.LonLat.bIsValid)
			Text = FText::Format(LOCTEXT("LineExtent", "{0}\nLongitude {1} to {2}, latitude {3} to {4}"), Text, Rounded(Line.LonLat.Min.X, 5), Rounded(Line.LonLat.Max.X, 5), Rounded(Line.LonLat.Min.Y, 5), Rounded(Line.LonLat.Max.Y, 5));
		Box->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SCheckBox).Tag(FName(TEXT("Geodata.Line"), I + 1)).IsChecked_Lambda([this, Id = Line.Id] { return Session->Inputs.FeatureIds.Contains(Id) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Id = Line.Id](ECheckBoxState State)
			{
				if (State == ECheckBoxState::Checked) Session->Inputs.FeatureIds.AddUnique(Id);
				else Session->Inputs.FeatureIds.Remove(Id);
				Session->Changed(TEXT("Lines"));
			})
			[Paragraph(Text)]
		];
	}
	if (Found.Num() > Limit) Box->AddSlot().AutoHeight()[Paragraph(FText::Format(LOCTEXT("MoreLines", "{0} of {1} lines are shown. Export only the lines of the route into a smaller file."), Limit, Found.Num()), true)];
	TSharedPtr<SVerticalBox> Problems;
	Box->AddSlot().AutoHeight()[SAssignNew(Problems, SVerticalBox)];
	ProblemBoxes.Add(TEXT("Lines"), Problems);
	return Box;
}

TSharedRef<SWidget> SRailwayGeodataPanel::Hint()
{
	const auto& Found = Session->Check->Hint();
	if (Found.IsEmpty() || Session->Inputs.Elevation.IsEmpty()) return SNullWidget::NullWidget;
	const auto Known = [](const FString& Name) { const FString Code = FRailwayGeodataSession::CodeOf(Name); return FText::FromString(Name + (Code.IsEmpty() ? FString() : TEXT(" (EPSG:") + Code + TEXT(")"))); };
	TArray<FText> Lines;
	if (!Found.Horizontal.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("HintHorizontal", "Position: {0}"), Known(Found.Horizontal)));
	if (!Found.Vertical.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("HintVertical", "Heights: {0}"), Known(Found.Vertical)));
	if (!Found.SurveyDate.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("HintDate", "Date of the data: {0}"), FText::FromString(Found.SurveyDate)));
	if (!Found.Copyright.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("HintCopyright", "Copyright: {0}"), FText::FromString(Found.Copyright)));
	return SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Header")).Padding(10, 8)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Paragraph(FText::Format(LOCTEXT("HintTitle", "The provider's text beside the data ({0}) states:"), FText::FromString(Found.File)))]
			+ SVerticalBox::Slot().AutoHeight()[Paragraph(FText::Join(INVTEXT("\n"), Lines), true)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)
		[Button(TEXT("Geodata.UseHint"), LOCTEXT("UseHint", "Use These Values"), [this] { Session->UseHint(); }, Session->Inputs.VerticalCrs.Code.IsEmpty(), LOCTEXT("UseHintTip", "Sets height system and date below. The files themselves do not contain them."))]
	];
}

TSharedRef<SWidget> SRailwayGeodataPanel::Field(FName Id, const FText& Label, const FText& Tip, const TSharedRef<SWidget>& Input)
{
	TSharedPtr<SVerticalBox> Problems;
	const auto Widget = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 4, 12, 0)[SNew(SBox).WidthOverride(170)[SNew(STextBlock).Text(Label).ToolTipText(Tip).AutoWrapText(true)]]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).ToolTipText(Tip)[Input]]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Problems, SVerticalBox)]
		];
	ProblemBoxes.Add(Id, Problems);
	return Widget;
}

TSharedRef<SWidget> SRailwayGeodataPanel::TextField(FName Id, TFunction<FString&()> Value, const FText& Label, const FText& Tip, const FText& HintText, bool bDate)
{
	auto Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SEditableTextBox).Tag(FName((bReference ? TEXT("Reference.") : TEXT("Elevation.")) + Id.ToString())).HintText(HintText).Text_Lambda([Value] { return FText::FromString(Value()); })
			.OnTextChanged_Lambda([this, Id, Value](const FText& Text)
			{
				if (Text.ToString() == Value()) return;
				Value() = Text.ToString();
				Session->Changed(Id);
				ShowProblems();
			})
		];
	if (bDate)
		Row->AddSlot().AutoWidth().Padding(6, 0, 0, 0)[Button(NAME_None, LOCTEXT("Today", "Today"), [this, Id, Value]
		{
			Value() = FDateTime::Now().ToString(TEXT("%Y-%m-%d"));
			Session->Changed(Id);
			ShowProblems();
		})];
	return Field(Id, Label, Tip, Row);
}

TSharedRef<SWidget> SRailwayGeodataPanel::CrsField(FName Id, TFunction<FRailwayCrsReference&()> Value, uint8 Kind, const FText& Label, const FText& Tip)
{
	return Field(Id, Label, Tip,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
		[
			SNew(STextBlock).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text_Lambda([Value]
			{
				const auto& Crs = Value();
				return Crs.Code.IsEmpty() ? LOCTEXT("CrsAuto", "not set; the statement in the file is used") : FText::Format(LOCTEXT("CrsSet", "EPSG:{0}  {1}  (set by you)"), FText::FromString(Crs.Code), FText::FromString(Crs.CachedName));
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
		[
			SNew(SComboButton).Tag(FName(TEXT("Geodata.") + Id.ToString())).ButtonContent()[SNew(STextBlock).Text(LOCTEXT("ChooseCrs", "Choose..."))]
			.OnGetMenuContent_Lambda([this, Id, Value, Kind]
			{
				return CrsPicker(ERailwayCrsKind(Kind), [this, Id, Value](const FString& Code)
				{
					FRailwayCrsReference Crs;
					if (Railway::Geo::MakeCrsReference(Code, Crs) != Railway::Geo::EGeoImportStatus::Ok) return;
					Value() = Crs;
					Session->Changed(Id);
				});
			})
		]
		+ SHorizontalBox::Slot().AutoWidth()[Button(NAME_None, LOCTEXT("Clear", "Clear"), [this, Id, Value] { Value() = {}; Session->Changed(Id); }, false, {}, TAttribute<bool>::CreateLambda([Value] { return !Value().Code.IsEmpty(); }))]);
}

TSharedRef<SWidget> SRailwayGeodataPanel::Systems()
{
	auto Box = SNew(SVerticalBox);
	const auto Put = [&Box](const TSharedRef<SWidget>& Widget, TFunction<bool()> Condition) { Box->AddSlot().AutoHeight().Padding(0, 3)[SNew(SBox).Visibility(When(MoveTemp(Condition)))[Widget]]; };
	if (!bReference)
	{
		const auto Any = [this] { return !Session->Inputs.Elevation.IsEmpty(); };
		Put(CrsField(TEXT("Vertical"), [this]() -> FRailwayCrsReference& { return Session->Inputs.VerticalCrs; }, uint8(ERailwayCrsKind::Vertical), LOCTEXT("Vertical", "Height system"), LOCTEXT("VerticalTip", "What the heights in the files refer to. Many files do not contain it, and it is never guessed.")), Any);
		Put(CrsField(TEXT("Horizontal"), [this]() -> FRailwayCrsReference& { return Session->Inputs.HorizontalCrs; }, uint8(ERailwayCrsKind::Projected), LOCTEXT("Horizontal", "Coordinate system"), LOCTEXT("HorizontalTip", "Only needed when the files do not state it, for example ASC and XYZ. A file that states another one is refused.")), Any);
		Put(Field(TEXT("HeightApproximation"), LOCTEXT("Approximation", "Approximation"), LOCTEXT("HeightApproximationTip", "WGS 84 and ETRS89 differ by less than a metre in Europe."),
			SNew(SCheckBox).Tag(TEXT("Geodata.HeightApproximation")).IsChecked_Lambda([this] { return Session->Inputs.bAcceptWgs84Etrs89Approximation ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Session->Inputs.bAcceptWgs84Etrs89Approximation = State == ECheckBoxState::Checked; Session->Changed(TEXT("HeightApproximation")); })
			[Paragraph(LOCTEXT("HeightApproximationText", "Use WGS 84 and ETRS89 as equal (accuracy about 1 m)"))]),
			[this] { return Session->Inputs.bAcceptWgs84Etrs89Approximation || Session->Check->Problems().ContainsByPredicate([](const auto& P) { return P.Code == TEXT("Elevation.Approximation"); }); });
		return Box;
	}
	const auto IsCsv = [this] { return FPaths::GetExtension(Session->Inputs.Reference.Path).Equals(TEXT("csv"), ESearchCase::IgnoreCase); };
	const auto Settings = [this]() -> FRailwayVectorSettings& { return Session->Inputs.ReferenceSettings; };
	Put(Field(TEXT("Approximation"), LOCTEXT("Approximation", "Approximation"), LOCTEXT("ApproximationTip", "WGS 84 and ETRS89 differ by less than a metre in Europe. For a reference line this does not matter."),
		SNew(SCheckBox).Tag(TEXT("Geodata.Approximation")).IsChecked_Lambda([Settings] { return Settings().bAcceptWgs84Etrs89Approximation ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Settings](ECheckBoxState State) { Settings().bAcceptWgs84Etrs89Approximation = State == ECheckBoxState::Checked; Session->Changed(TEXT("Approximation")); })
		[Paragraph(LOCTEXT("ApproximationText", "Use the WGS 84 positions of the file as ETRS89 (accuracy about 1 m)"))]),
		[this, Settings] { return Settings().bAcceptWgs84Etrs89Approximation || Session->Check->Problems().ContainsByPredicate([](const auto& P) { return P.Code == TEXT("Reference.Approximation"); }); });
	Put(CrsField(TEXT("Crs"), [Settings]() -> FRailwayCrsReference& { return Settings().HorizontalCrs; }, uint8(ERailwayCrsKind::Geographic2D), LOCTEXT("ReferenceCrs", "Coordinates in degrees"), LOCTEXT("ReferenceCrsTip", "The system of longitude and latitude in the table. GPS data usually use WGS 84 (4326).")), IsCsv);
	Put(CrsField(TEXT("CrsMap"), [Settings]() -> FRailwayCrsReference& { return Settings().HorizontalCrs; }, uint8(ERailwayCrsKind::Projected), LOCTEXT("ReferenceCrsMap", "or map coordinates"), LOCTEXT("ReferenceCrsMapTip", "The system of easting and northing in the table, for example 25832.")), IsCsv);
	Put(TextField(TEXT("Csv"), [Settings]() -> FString& { return Settings().CsvXColumn; }, LOCTEXT("CsvX", "Column longitude / easting"), LOCTEXT("CsvTip", "Name in the first row, or # and the number of the column."), INVTEXT("lon")), IsCsv);
	Put(TextField(TEXT("CsvY"), [Settings]() -> FString& { return Settings().CsvYColumn; }, LOCTEXT("CsvY", "Column latitude / northing"), LOCTEXT("CsvTip", "Name in the first row, or # and the number of the column."), INVTEXT("lat")), IsCsv);
	Put(TextField(TEXT("CsvId"), [Settings]() -> FString& { Settings().bCsvLinesById = !Settings().CsvIdColumn.IsEmpty(); return Settings().CsvIdColumn; }, LOCTEXT("CsvId", "Column with the line"), LOCTEXT("CsvIdTip", "Rows with the same value form one line in this order."), INVTEXT("line")), IsCsv);
	Put(TextField(TEXT("CsvDelimiter"), [Settings]() -> FString& { return Settings().CsvDelimiter; }, LOCTEXT("CsvDelimiter", "Separator"), LOCTEXT("CsvDelimiterTip", "Character between the columns, usually , or ;")), IsCsv);
	return Box;
}

TSharedRef<SWidget> SRailwayGeodataPanel::Coverage() const
{
	const auto* Manifest = Session->Check->Manifest();
	if (!Manifest || !Session->IsCurrent() || !Session->HasWork()) return SNullWidget::NullWidget;
	auto Texts = SNew(SVerticalBox);
	for (const FText& Line : DescribeCoverage(*Session->Check)) Texts->AddSlot().AutoHeight().Padding(0, 2)[Paragraph(Line)];
	Texts->AddSlot().AutoHeight().Padding(0, 8, 0, 0)[Paragraph(LOCTEXT("Legend", "Green: complete. Yellow: partly covered. Red: no heights. Grey: not checked. White: the line. Click a tile for details."), true)];
	const auto Detail = Paragraph({}, true);
	Texts->AddSlot().AutoHeight().Padding(0, 4)[Detail];
	const auto Map = SNew(RailwayCorridorUi::SRailwayTileMap).Size(FVector2D(300, 300)).Manifest_Lambda([Weak = TWeakPtr<FRailwayGeodataSession>(Session)]() -> const URailwayTerrainCorridorAsset*
		{
			const auto Pinned = Weak.Pin();
			return Pinned ? Pinned->Check->Manifest() : nullptr;
		})
		.OnTile_Lambda([Weak = TWeakPtr<FRailwayGeodataSession>(Session), Detail](int32 Index)
		{
			const auto Pinned = Weak.Pin();
			const auto* M = Pinned ? Pinned->Check->Manifest() : nullptr;
			if (M && M->Tiles.IsValidIndex(Index)) Detail->SetText(FText::FromString(FRailwayTerrainCorridorService::DescribeTile(*M, M->Tiles[Index])));
		});
	Map->Lines = Session->Check->PlannedLines();
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)[SNew(SBox).WidthOverride(300).HeightOverride(300)[Map]]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(14, 0)[Texts];
}

TSharedRef<SWidget> SRailwayGeodataPanel::Provenance()
{
	const auto Values = [this]() -> FRailwayGeoDataProvenance& { return bReference ? Session->Inputs.ReferenceProvenance : Session->Inputs.ElevationProvenance; };
	auto Box = SNew(SVerticalBox);
	const auto Put = [&Box](const TSharedRef<SWidget>& Widget) { Box->AddSlot().AutoHeight().Padding(0, 3)[Widget]; };
	Put(SNew(STextBlock).Text(LOCTEXT("ProvenanceTitle", "Where is the data from?")).Font(FAppStyle::GetFontStyle("NormalFontBold")));
	Put(Paragraph(LOCTEXT("ProvenanceHelp", "This is saved with the route, because most licences require it. The licence of the SDK does not cover geodata."), true));
	auto Buttons = SNew(SHorizontalBox);
	const auto Presets = FRailwayGeodataImport::Presets(bReference);
	for (int32 I = 0; I < Presets.Num(); ++I)
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 6, 0)[Button(FName(bReference ? TEXT("Reference.Preset") : TEXT("Elevation.Preset"), I + 1), FText::Format(LOCTEXT("PresetButton", "Fill in: {0}"), Presets[I].Name), [this, I] { Session->UsePreset(bReference, I); }, false, LOCTEXT("PresetTip", "Fills in provider and licence of this known source. Check that your files really come from there."))];
	Put(Buttons);
	const FText Optional = LOCTEXT("Optional", "optional");
	Put(TextField(TEXT("Provider"), [Values]() -> FString& { return Values().Provider; }, LOCTEXT("Provider", "Provider"), LOCTEXT("ProviderTip", "Authority, company or person that published the data.")));
	Put(TextField(TEXT("ProductName"), [Values]() -> FString& { return Values().ProductName; }, LOCTEXT("Product", "Data set"), LOCTEXT("ProductTip", "Name of the product, for example DGM1.")));
	Put(TextField(TEXT("SourceUrl"), [Values]() -> FString& { return Values().SourceUrl; }, LOCTEXT("Url", "Download page"), LOCTEXT("UrlTip", "Public address. Do not enter addresses with personal access data."), Optional));
	Put(TextField(TEXT("LicenseId"), [Values]() -> FString& { return Values().LicenseId; }, LOCTEXT("License", "Licence"), LOCTEXT("LicenseTip", "Short name of the licence, for example dl-de/by-2-0 or CC-BY-4.0.")));
	Put(TextField(TEXT("LicenseUrl"), [Values]() -> FString& { return Values().LicenseUrl; }, LOCTEXT("LicenseUrl", "Text of the licence"), LOCTEXT("LicenseUrlTip", "Public address of the licence text."), Optional));
	Put(TextField(TEXT("Attribution"), [Values]() -> FString& { return Values().Attribution; }, LOCTEXT("Attribution", "Source note"), LOCTEXT("AttributionTip", "Exact text that the licence wants to be shown.")));
	Put(TextField(TEXT("AcquisitionDate"), [Values]() -> FString& { return Values().AcquisitionDate; }, bReference ? LOCTEXT("Drawn", "Date of the line") : LOCTEXT("Survey", "Date of the data"), LOCTEXT("SurveyTip", "When the data was surveyed or drawn. A year is enough."), INVTEXT("2024-08-13")));
	Put(TextField(TEXT("DownloadDate"), [Values]() -> FString& { return Values().DownloadDate; }, LOCTEXT("Download", "Download date"), LOCTEXT("DownloadTip", "When you got the file."), INVTEXT("2024-08-13"), true));
	Put(TextField(TEXT("LicenseReviewedBy"), [Values]() -> FString& { return Values().LicenseReviewedBy; }, LOCTEXT("Reviewer", "Licence checked by"), LOCTEXT("ReviewerTip", "Name or pseudonym. Everybody who gets the route can read it.")));
	Put(TextField(TEXT("LicenseReviewDate"), [Values]() -> FString& { return Values().LicenseReviewDate; }, LOCTEXT("Reviewed", "Checked on"), LOCTEXT("ReviewedTip", "When you read the licence."), INVTEXT("2024-08-13"), true));
	const auto Flag = [this, Values](bool FRailwayGeoDataProvenance::*Member, const FText& Text)
	{
		return SNew(SCheckBox).IsChecked_Lambda([Values, Member] { return Values().*Member ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Values, Member](ECheckBoxState State) { Values().*Member = State == ECheckBoxState::Checked; Session->Changed(TEXT("License")); })[SNew(STextBlock).Text(Text)];
	};
	Put(Field(TEXT("Rights"), LOCTEXT("Rights", "The licence allows"), LOCTEXT("RightsTip", "As stated in the licence. Leave it empty if you are not sure."),
		SNew(SHorizontalBox) + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)[Flag(&FRailwayGeoDataProvenance::bRedistributionAllowed, LOCTEXT("Redistribute", "passing on"))]
		+ SHorizontalBox::Slot().AutoWidth()[Flag(&FRailwayGeoDataProvenance::bCommercialUseAllowed, LOCTEXT("Commercial", "commercial use"))]));
	return SNew(SBox).Visibility(When([this] { return bReference ? Session->Inputs.Reference.IsSet() : !Session->Inputs.Elevation.IsEmpty(); }))[Box];
}

bool SRailwayGeodataPanel::Confirm(const FString& Folder) const
{
	FName Key;
	FString Relative;
	FText Why;
	if (FRailwayDataRoots::Find(Folder, Key, Relative) || !FRailwayDataRoots::CanBeRoot(Folder, Why)) return true; // the refusal is shown by the caller
	return FMessageDialog::Open(EAppMsgType::OkCancel, FText::Format(LOCTEXT("NewRoot", "The editor will remember this folder on this computer as '{0}':\n\n{1}\n\nThe files are only read and stay where they are. The route stores only the short name, so other people do not see your folders."),
		FText::FromName(FRailwayDataRoots::SuggestKey(Folder)), FText::FromString(FPaths::ConvertRelativePathToFull(Folder)))) == EAppReturnType::Ok;
}

void SRailwayGeodataPanel::ChooseFiles(bool bFolder)
{
	auto* Platform = FDesktopPlatformModule::Get();
	if (!Platform) return;
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
	const FString Last = FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_IMPORT);
	TArray<FString> Chosen;
	FString Folder;
	const bool bChosen = bFolder ? Platform->OpenDirectoryDialog(Parent, LOCTEXT("FolderDialog", "Folder with elevation data").ToString(), Last, Folder)
		: Platform->OpenFileDialog(Parent, (bReference ? LOCTEXT("LineDialog", "Reference line") : LOCTEXT("FilesDialog", "Elevation files")).ToString(), Last, {},
			bReference ? TEXT("Reference lines (*.kml;*.kmz;*.geojson;*.json;*.gpx;*.csv)|*.kml;*.kmz;*.geojson;*.json;*.gpx;*.csv") : TEXT("Elevation data (*.tif;*.tiff;*.asc;*.xyz)|*.tif;*.tiff;*.asc;*.xyz"),
			bReference ? EFileDialogFlags::None : EFileDialogFlags::Multiple, Chosen) && !Chosen.IsEmpty();
	if (!bChosen) return;
	if (!bFolder) Folder = FPaths::GetPath(Chosen[0]);
	FEditorDirectories::Get().SetLastDirectory(ELastDirectory::GENERIC_IMPORT, Folder);
	if (!Confirm(Folder)) return;
	FText Error;
	bFolder ? Session->AddElevationFolder(Folder, Error) : bReference ? Session->ChooseReference(Chosen[0], Error) : Session->AddElevationFiles(Chosen, Error);
	Tell(Error); // also when only some of the files were refused
}

// ---------------------------------------------------------------- later import

TSharedPtr<SRailwayGeodataWindow> SRailwayGeodataWindow::Current() { return GeodataContent.Pin(); }

TSharedPtr<SRailwayGeodataWindow> SRailwayGeodataWindow::Open()
{
	if (const auto Window = GeodataWindow.Pin())
	{
		Window->BringToFront(true);
		return GeodataContent.Pin();
	}
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	FText Why;
	if (IAssetRegistry::GetChecked().IsLoadingAssets()) Why = LOCTEXT("StillLoading", "The editor is still reading the project. Try again in a moment.");
	else if (!Context || !Context->Route.IsValid()) Why = LOCTEXT("NoRoute", "Open the route first.");
	else if (!Context->Geo.IsValid() || !Context->Geo->bHasGeographicReference) Why = LOCTEXT("NoPlace", "This route has no place on Earth, so it cannot use geodata.");
	else if (FRailwayGeodataImport::FindManifests(Context->Route->DefinitionId).Num() > 1) Why = LOCTEXT("TwoManifests", "The route has more than one corridor manifest. Delete the ones that are not needed first.");
	if (!Why.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, Why);
		return nullptr;
	}
	const auto Content = SNew(SRailwayGeodataWindow, Context->Route.Get());
	const auto Window = SNew(SWindow).Title(FText::Format(LOCTEXT("Window", "Import Geodata: {0}"), Context->Route->DisplayName)).ClientSize(FVector2D(960, 760)).MinWidth(780).MinHeight(520).SupportsMinimize(false)[Content];
	Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([](const TSharedRef<SWindow>&) { if (const auto Open = Current()) Open->RequestClose(); }));
	GeodataWindow = Window;
	GeodataContent = Content;
	const auto Parent = FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").GetParentWindow();
	if (Parent) FSlateApplication::Get().AddWindowAsNativeChild(Window, Parent.ToSharedRef());
	else FSlateApplication::Get().AddWindow(Window);
	return Content;
}

void SRailwayGeodataWindow::CloseNow()
{
	if (const auto Window = GeodataWindow.Pin())
	{
		Window->SetRequestDestroyWindowOverride({});
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().RequestDestroyWindow(Window.ToSharedRef());
	}
	GeodataWindow.Reset();
	GeodataContent.Reset();
}

void SRailwayGeodataWindow::RequestClose()
{
	if (Update)
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("StopImport", "The import is still running. Stop it? The route is then as before.")) != EAppReturnType::Yes) return;
		if (Update) Update->Cancel();
	}
	CloseNow();
}

FRailwayGeodataTarget SRailwayGeodataWindow::MakeTarget() const
{
	const auto Manifests = FRailwayGeodataImport::FindManifests(Route->DefinitionId);
	return {TStrongObjectPtr<const URailwayGeoDefinition>(Route->Geo.LoadSynchronous()), Route->DefinitionId, TStrongObjectPtr<const URailwayTerrainCorridorAsset>(Manifests.Num() == 1 ? Manifests[0] : nullptr)};
}

void SRailwayGeodataWindow::Construct(const FArguments&, URailwayRouteDefinition* InRoute)
{
	Route.Reset(InRoute);
	Session = MakeShared<FRailwayGeodataSession>(Inputs);
	auto Target = MakeTarget();
	if (Target.Existing)
	{
		Inputs.HalfWidthMeters = Target.Existing->Corridor.HalfWidthMeters;
		Inputs.FeatureIds = Target.Existing->Corridor.FeatureIds;
		Inputs.bAcceptWgs84Etrs89Approximation = Target.Existing->SourceSets.ContainsByPredicate([](const auto& S) { return S.bAcceptWgs84Etrs89Approximation; });
	}
	else if (const auto* Terrain = Route->Terrain.LoadSynchronous(); Terrain && !Terrain->Corridor.HalfWidthsMeters.IsEmpty()) Inputs.HalfWidthMeters = Terrain->Corridor.HalfWidthsMeters.Last();
	Width = FString::SanitizeFloat(Inputs.HalfWidthMeters, 0);
	Session->SetTarget(MoveTemp(Target));
	ChildSlot
	[
		SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1)[SAssignNew(Body, SBox)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSeparator).Thickness(1)]
			+ SVerticalBox::Slot().AutoHeight().Padding(12, 10)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Tag(TEXT("Geodata.Message")).AutoWrapText(true).Text_Lambda([this] { return Update ? Update->What() : Text; })]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 12, 0)[SNew(SProgressBar).Visibility(When([this] { return Update.IsValid(); })).Percent_Lambda([this] { return TOptional<float>(Update ? float(Update->Fraction()) : 0.f); })]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[Button(TEXT("Geodata.Close"), LOCTEXT("Close", "Close"), [this]
				{
					if (Update) Update->Cancel(); // Step reports it
					else RequestClose();
				})]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)[Button(TEXT("Geodata.Import"), LOCTEXT("Import", "Import Into Route"), [this] { Import(); }, true, LOCTEXT("ImportTip", "Saves line, corridor and elevation sources with the route. The origin does not change and no terrain is generated."),
					TAttribute<bool>::CreateLambda([this] { return !Update && !bDone && !Session->IsBusy(); }))]
			]
		]
	];
	Show();
}

void SRailwayGeodataWindow::Show()
{
	auto Box = SNew(SVerticalBox);
	const auto Put = [&Box](const TSharedRef<SWidget>& Widget, float Top = 4) { Box->AddSlot().AutoHeight().Padding(0, Top, 0, 4)[Widget]; };
	Put(Title(LOCTEXT("LineTitle", "Reference line")), 0);
	Put(SAssignNew(Panels[0], SRailwayGeodataPanel).Session(Session).Reference(true));
	Put(Title(LOCTEXT("HeightTitle", "Elevation data")), 18);
	Put(SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[SNew(SBox).WidthOverride(170)[SNew(STextBlock).Text(LOCTEXT("Width", "Width on each side"))]]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(120)[SNew(SEditableTextBox).Tag(TEXT("Geodata.Width")).Text_Lambda([this] { return FText::FromString(Width); }).OnTextChanged_Lambda([this](const FText& NewText)
		{
			if (NewText.ToString() == Width) return;
			Width = NewText.ToString();
			// An unreadable number is an invalid width, which the check reports.
			if (!RailwayWizard::ParseNumber(Width, Inputs.HalfWidthMeters)) Inputs.HalfWidthMeters = 0;
			Session->Changed(TEXT("CorridorMeters"));
			for (const auto& Panel : Panels) if (Panel) Panel->ShowProblems();
		})]]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)[SNew(STextBlock).Text(LOCTEXT("Metres", "m"))]);
	Put(SAssignNew(Panels[1], SRailwayGeodataPanel).Session(Session).Reference(false));
	Body->SetContent(SNew(SScrollBox) + SScrollBox::Slot().Padding(20, 16)[Box]);
}

void SRailwayGeodataWindow::Import()
{
	if (Update || !Route) return;
	Session->bShowAll = true;
	for (const auto& Panel : Panels) Panel->ShowProblems();
	Update = FRailwayGeodataUpdate::Start(*Route, Inputs, *Session->Check, Text);
	if (Update) FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SRailwayGeodataWindow::Step));
}

bool SRailwayGeodataWindow::Step(float)
{
	if (!Update) return false;
	if (Update->Step()) return true;
	const TUniquePtr<FRailwayGeodataUpdate> Finished = MoveTemp(Update);
	bDone = Finished->Succeeded();
	if (!bDone) Text = Finished->Error();
	else
	{
		const auto Lines = DescribeCoverage(*Session->Check);
		Text = FText::Format(LOCTEXT("Imported", "The geodata is saved with the route. {0} The terrain itself is generated in a separate step."), Lines.IsEmpty() ? FText() : FText::Format(LOCTEXT("Sentence", "{0}."), Lines[FMath::Min(1, Lines.Num() - 1)]));
	}
	URailwayEditorSubsystem::Get()->Refresh();
	return false;
}

#undef LOCTEXT_NAMESPACE

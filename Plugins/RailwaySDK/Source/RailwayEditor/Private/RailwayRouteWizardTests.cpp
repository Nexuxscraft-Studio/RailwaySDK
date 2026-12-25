#if WITH_DEV_AUTOMATION_TESTS
#include "AssetRegistry/IAssetRegistry.h"
#include "CrsCatalog.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "GeoCore/RouteFrame.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "LevelEditor.h"
#include "LevelEditorSubsystem.h"
#include "LevelEditorViewport.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "ObjectTools.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorModeToolkit.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteCreation.h"
#include "RailwayRouteOutline.h"
#include "RailwayWorkspace.h"
#include "RHIGlobals.h"
#include "SRailwayRouteWizard.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionHandle.h"

namespace RailwayWizardTest
{
constexpr auto Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
using enum ERailwayWizardPage;

/** Provisional test data near Gernrode (SELKETALBAHN_REFERENCE): not surveyed, height system unknown. */
FRailwayRouteDraft Gernrode()
{
	auto Draft = RailwayWizard::MakeDraft();
	RailwayWizard::SetName(Draft, TEXT("Wizard Test ") + FGuid::NewGuid().ToString().Left(8));
	Draft.Latitude = TEXT("51.730031");
	Draft.Longitude = TEXT("11.149353");
	Draft.Height = TEXT("204");
	Draft.Heading = TEXT("90");
	Draft.HeightSource = ERailwayDraftHeightSource::Estimate;
	Draft.Gauge = ERailwayDraftGauge::Mm1000;
	Draft.Place = TEXT("Harz");
	return Draft;
}

bool Has(const TArray<FRailwayWizardIssue>& Issues, FName Code, ERailwayIssueSeverity Severity = ERailwayIssueSeverity::Error)
{
	return Issues.ContainsByPredicate([&](const auto& Issue) { return Issue.Code == Code && Issue.Severity == Severity && !Issue.What.IsEmpty() && !Issue.Fix.IsEmpty(); });
}

/** All content files with their hashes: shows any side effect. */
TMap<FString, FString> Content()
{
	TArray<FString> Files, Folders;
	IFileManager::Get().FindFilesRecursive(Files, *FPaths::ProjectContentDir(), TEXT("*"), true, true);
	TMap<FString, FString> Result;
	for (const FString& File : Files) Result.Add(File, IFileManager::Get().DirectoryExists(*File) ? FString(TEXT("folder")) : LexToString(FMD5Hash::HashFile(*File)));
	return Result;
}

bool Same(FAutomationTestBase& Test, const FString& What, const TMap<FString, FString>& Before, const TMap<FString, FString>& After)
{
	bool bSame = true;
	for (const auto& File : Before)
		if (const FString* Now = After.Find(File.Key); !Now || *Now != File.Value) bSame = Test.TestTrue(What + TEXT(": lost or changed ") + File.Key, false);
	for (const auto& File : After)
		if (!Before.Contains(File.Key)) bSame = Test.TestTrue(What + TEXT(": left over ") + File.Key, false);
	return bSame;
}

/** Drafts go to a folder of their own, so that drafts of the user stay out of the test. */
struct FScope
{
	FString Drafts = FPaths::ProjectSavedDir() / TEXT("RailwayEditor/WizardTest") / FGuid::NewGuid().ToString();
	FScope()
	{
		RailwayDrafts::SetFolder(Drafts);
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
	}
	~FScope()
	{
		FRailwayRouteCreation::Fault = nullptr;
		RailwayDrafts::SetFolder({});
		IFileManager::Get().DeleteDirectory(*Drafts, false, true);
		URailwayEditorSubsystem::Get()->CloseRoute();
	}
};

bool RunAll(FRailwayRouteCreation& Creation, FText& Error)
{
	while (!Creation.IsFinished())
		if (!Creation.Run(Error)) return false;
	return true;
}

bool UndoAll(FAutomationTestBase& Test, FRailwayRouteCreation& Creation)
{
	const auto Plan = Creation.PlanUndo();
	for (const auto& Item : Plan) Test.TestTrue(FString::Printf(TEXT("%s can be removed: %s"), *Item.File, *Item.Reason.ToString()), Item.bRemove);
	FText Error;
	const bool bDone = Creation.Undo(Plan, Error);
	return Test.TestTrue(TEXT("Undo: ") + Error.ToString(), bDone);
}

/** Removes the content of a route that a test changed on purpose. Its folders belong to the test: they contain a random ID. */
void Purge(const TMap<FString, FString>& Clean, const FRailwayRouteDraft& Draft)
{
	URailwayEditorSubsystem::Get()->CloseRoute();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TArray<FString> Folders = ULevel::GetExternalActorsPaths(RailwayWizard::LevelPackage(Draft));
	Folders.Append(ULevel::GetExternalObjectsPaths(RailwayWizard::LevelPackage(Draft)));
	Folders.Add(Draft.Folder);
	TArray<FString> Files;
	for (const FString& Folder : Folders)
	{
		FString Path = FPackageName::LongPackageNameToFilename(Folder);
		if (!Path.Contains(Draft.RouteId) || Clean.Contains(Path)) continue;
		IFileManager::Get().FindFilesRecursive(Files, *Path, TEXT("*"), true, false, false);
		for (const FString& File : Files) // a loaded asset keeps its file open
			if (FString Name; FPackageName::TryConvertFilenameToLongPackageName(File, Name))
				if (UPackage* Package = FindPackage(nullptr, *Name)) ResetLoaders(Package);
		IFileManager::Get().DeleteDirectory(*Path, false, true);
		while (!Clean.Contains(Path = FPaths::GetPath(Path)) && Path.Len() > FPaths::ProjectContentDir().Len())
			if (!IFileManager::Get().DeleteDirectory(*Path, false, false)) break; // only while empty
	}
	IAssetRegistry::GetChecked().ScanModifiedAssetFiles(Files);
}

void CheckRoute(FAutomationTestBase& Test, const FRailwayRouteDraft& Draft)
{
	const TArray<FString> Packages = RailwayWizard::AssetPackages(Draft);
	const auto* Route = LoadObject<URailwayRouteDefinition>(nullptr, *(Packages[2] + TEXT(".") + Draft.RouteId));
	if (!Test.TestNotNull(TEXT("Route asset"), Route)) return;
	const auto* Geo = Route->Geo.LoadSynchronous();
	const auto* Terrain = Route->Terrain.LoadSynchronous();
	if (!Test.TestTrue(TEXT("Linked assets"), Geo && Terrain && Terrain->Geo == Route->Geo)) return;
	Test.TestTrue(TEXT("Place, author and default gauge"), Route->Region.ToString() == Draft.Place && Route->Author == Draft.Author && Route->DefaultGaugeMeters == RailwayWizard::GaugeMeters(Draft) && Route->DefaultGaugeMeters > 0);
	Test.TestTrue(TEXT("Origin is locked"), Geo->bOriginLocked && Geo->OriginGroupHash == Geo->ComputeOriginGroupHash());
	Test.TestTrue(TEXT("Terrain is not shown as imported"), Terrain->RuntimeData.IsNull() && Terrain->Sources.IsEmpty());
	Test.TestEqual(TEXT("Corridor"), Terrain->Corridor.HalfWidthsMeters, TArray<double>{3000});
	UWorld* World = GEditor->GetEditorWorldContext().World();
	Test.TestEqual(TEXT("Level is open"), World->GetPackage()->GetName(), RailwayWizard::LevelPackage(Draft));
	Test.TestTrue(TEXT("World Partition"), World->IsPartitionedWorld());
	TArray<ARailwayRouteAnchor*> Anchors;
	for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
		if (It->Route.ToSoftObjectPath() == FSoftObjectPath(Route)) Anchors.Add(*It);
	if (!Test.TestEqual(TEXT("One anchor"), Anchors.Num(), 1)) return;
	Test.TestTrue(TEXT("Anchor place"), Anchors[0]->GetActorLocation().Equals(RailwayWizard::AnchorLocation(Draft), 1.e-3) && Anchors[0]->GetActorRotation().IsZero());
	Test.TestTrue(TEXT("Nothing is left unsaved"), RailwayWizard::UnsavedLevelPackages().IsEmpty());
	if (!Draft.bGeographic) return;
	const auto* Frames = UWorld::GetSubsystem<URailwayGeoSubsystem>(World);
	const auto Origin = Frames->WorldToGeographic(Route->DefinitionId, Anchors[0]->GetActorLocation());
	if (!Test.TestTrue(TEXT("Geographic frame"), Origin.IsSet())) return;
	Test.TestEqual(TEXT("Latitude"), FMath::RadiansToDegrees(Origin->Geographic.LatRad), 51.730031, 1.e-9);
	Test.TestEqual(TEXT("Longitude"), FMath::RadiansToDegrees(Origin->Geographic.LonRad), 11.149353, 1.e-9);
	Test.TestEqual(TEXT("Height"), Origin->Geographic.HeightM, 204., 1.e-4);
	// Direction 90: route +X points east.
	const auto East = Frames->WorldToGeographic(Route->DefinitionId, Anchors[0]->GetActorLocation() + FVector(100000, 0, 0));
	Test.TestTrue(TEXT("+X is east"), East && East->Geographic.LonRad > Origin->Geographic.LonRad && FMath::Abs(East->Geographic.LatRad - Origin->Geographic.LatRad) < 1.e-6);
}
}
using namespace RailwayWizardTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardCrsTest, "Railway.Editor.Wizard.CoordinateSystems", RailwayWizardTest::Flags)
bool FRailwayWizardCrsTest::RunTest(const FString&)
{
	using namespace Railway::Geo;
	for (const auto& Preset : CrsPresets())
	{
		const double Lat = (Preset.AreaDegrees.Min.Y + Preset.AreaDegrees.Max.Y) / 2, Lon = (Preset.AreaDegrees.Min.X + Preset.AreaDegrees.Max.X) / 2;
		TestTrue(FString(TEXT("Preset is found: ")) + Preset.Name, SuggestCrs(Lat, Lon) == &Preset);
		TestEqual(FString(TEXT("Preset is valid: ")) + Preset.Name, ValidateOrigin(Lat, Lon, 100, Preset.GeographicCode, Preset.VerticalCode, Preset.ProjectedCode).Num(), 0);
		TestTrue(TEXT("Preset states source and date"), FCString::Strlen(Preset.Source) > 0 && FCString::Strlen(Preset.CheckDate) == 10);
	}
	const auto Zone = [](double Lon) { const auto* Preset = SuggestCrs(51, Lon); return Preset ? FString(Preset->ProjectedCode) : FString(); };
	TestEqual(TEXT("Zone 31"), Zone(5.9), FString(TEXT("25831")));
	TestEqual(TEXT("Border 6 degrees"), Zone(6), FString(TEXT("25832")));
	TestEqual(TEXT("Border 12 degrees"), Zone(12), FString(TEXT("25833")));
	TestNull(TEXT("No preset outside Germany"), SuggestCrs(40, -3));

	FRailwayCrsReference Ref;
	TestTrue(TEXT("ETRS89"), MakeCrsReference(TEXT("4258"), Ref) == EGeoImportStatus::Ok && Ref.Kind == ERailwayCrsKind::Geographic2D && Ref.CachedName == TEXT("ETRS89"));
	TestTrue(TEXT("DHHN2016"), MakeCrsReference(TEXT("7837"), Ref) == EGeoImportStatus::Ok && Ref.Kind == ERailwayCrsKind::Vertical && Ref.HeightKind == ERailwayHeightKind::Normal && Ref.Resolution == ERailwayCrsResolution::AssignedByUser);
	TestTrue(TEXT("Unknown code"), MakeCrsReference(TEXT("999999"), Ref) != EGeoImportStatus::Ok);

	const auto Heights = ListCrs(ERailwayCrsKind::Vertical, TEXT("DHHN2016"));
	TestTrue(TEXT("Search by name"), Heights.Status == EGeoImportStatus::Ok && Heights.Value.ContainsByPredicate([](const auto& E) { return E.Code == TEXT("7837"); }));
	const auto Projections = ListCrs(ERailwayCrsKind::Projected, TEXT("25832"));
	TestTrue(TEXT("Search by code"), Projections.Value.Num() == 1 && Projections.Value[0].Kind == ERailwayCrsKind::Projected);
	TestEqual(TEXT("Limit"), ListCrs(ERailwayCrsKind::Projected, {}, 7).Value.Num(), 7);
	TestEqual(TEXT("Nothing found"), ListCrs(ERailwayCrsKind::Vertical, TEXT("no such system")).Value.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardRulesTest, "Railway.Editor.Wizard.Rules", RailwayWizardTest::Flags)
bool FRailwayWizardRulesTest::RunTest(const FString&)
{
	using namespace RailwayWizard;
	const auto Before = Content();
	double Value = 0;
	TestTrue(TEXT("Number"), ParseNumber(TEXT(" -12.5 "), Value) && Value == -12.5);
	for (const TCHAR* Bad : {TEXT(""), TEXT("1,5"), TEXT("1.2.3"), TEXT("12 m"), TEXT("."), TEXT("nan"), TEXT("1e5"), TEXT("--1")}) TestFalse(FString(TEXT("Not a number: ")) + Bad, ParseNumber(Bad, Value));
	TestEqual(TEXT("ID with umlauts"), MakeId(TEXT("Str\u00E4\u00DFe  \u00DCber-Land!")), FString(TEXT("Straesse_Ueber_Land")));
	TestEqual(TEXT("ID with a digit in front"), MakeId(TEXT("99 A")), FString(TEXT("Route_99_A")));

	auto Draft = Gernrode();
	for (const auto& Issue : CheckAll(Draft)) TestTrue(TEXT("Valid configuration: ") + Issue.Code.ToString() + TEXT(" ") + Issue.What.ToString(), Issue.Severity != ERailwayIssueSeverity::Error);
	TestTrue(TEXT("The limit of the preset is shown"), Has(CheckAll(Draft), TEXT("Crs.PresetArea"), ERailwayIssueSeverity::Info));
	{
		auto Zurich = Draft; // inside the box of the German preset
		Zurich.Latitude = TEXT("47.3769");
		Zurich.Longitude = TEXT("8.5417");
		TestTrue(TEXT("Neighbouring country: the assumption is visible"), Has(CheckAll(Zurich), TEXT("Crs.PresetArea"), ERailwayIssueSeverity::Info));
		Zurich.bUsePreset = false;
		Zurich.ProjectedCode.Reset();
		Zurich.VerticalCode = TEXT("5728");
		TestTrue(TEXT("Swiss heights: not supported yet, not called ellipsoidal"), Has(CheckAll(Zurich), TEXT("Crs.VerticalNotYet")) && !Has(CheckAll(Zurich), TEXT("Crs.VerticalUnsupported")));
	}
	TestTrue(TEXT("Estimated height is a warning"), Has(CheckAll(Draft), TEXT("Origin.HeightEstimated"), ERailwayIssueSeverity::Warning));
	TestEqual(TEXT("Preset by position"), Systems(Draft).Projected, FString(TEXT("25832")));

	SetName(Draft, TEXT("Second Name"));
	TestTrue(TEXT("ID, folder and level follow the name"), Draft.RouteId == TEXT("Second_Name") && Draft.Folder == TEXT("/Game/Railway/Routes/Second_Name") && Draft.LevelName == TEXT("L_Second_Name"));
	SetId(Draft, TEXT("Own"));
	SetName(Draft, TEXT("Third"));
	TestTrue(TEXT("An edited ID stays"), Draft.RouteId == TEXT("Own") && Draft.Folder.EndsWith(TEXT("/Own")));
	Draft.Folder = TEXT("/Game/Railway/Mine");
	Draft.bFolderEdited = true;
	SetId(Draft, TEXT("Other"));
	TestEqual(TEXT("An edited folder stays"), Draft.Folder, FString(TEXT("/Game/Railway/Mine")));

	const auto Expect = [this](const TCHAR* What, ERailwayWizardPage Page, FName Code, TFunctionRef<void(FRailwayRouteDraft&)> Change, ERailwayIssueSeverity Severity = ERailwayIssueSeverity::Error)
	{
		auto Changed = Gernrode();
		Change(Changed);
		TestTrue(What, Has(Check(Changed, Page), Code, Severity));
		TestEqual(FString(What) + TEXT(": blocks"), HasErrors(CheckAll(Changed)), Severity == ERailwayIssueSeverity::Error);
	};
	Expect(TEXT("No name"), General, TEXT("Route.NameMissing"), [](auto& D) { D.Name = TEXT(" "); });
	Expect(TEXT("ID with a space"), General, TEXT("Route.IdInvalid"), [](auto& D) { D.RouteId = TEXT("My Route"); });
	Expect(TEXT("ID too long"), General, TEXT("Route.IdInvalid"), [](auto& D) { D.RouteId = FString::ChrN(49, 'a'); });
	Expect(TEXT("Gauge not chosen"), General, TEXT("Gauge.Missing"), [](auto& D) { D.Gauge = ERailwayDraftGauge::NotChosen; });
	for (const TCHAR* Gauge : {TEXT(""), TEXT(" ")}) Expect(TEXT("Own gauge missing"), General, TEXT("Number.Missing"), [Gauge](auto& D) { D.Gauge = ERailwayDraftGauge::Custom; D.CustomGauge = Gauge; });
	for (const TCHAR* Gauge : {TEXT("1,435"), TEXT("760 mm")}) Expect(TEXT("Own gauge is no number"), General, TEXT("Number.Invalid"), [Gauge](auto& D) { D.Gauge = ERailwayDraftGauge::Custom; D.CustomGauge = Gauge; });
	for (const TCHAR* Gauge : {TEXT("1.435"), TEXT("0"), TEXT("-760"), TEXT("99.9"), TEXT("3000.1")}) Expect(TEXT("Own gauge out of range"), General, TEXT("Gauge.Range"), [Gauge](auto& D) { D.Gauge = ERailwayDraftGauge::Custom; D.CustomGauge = Gauge; });
	{
		auto Gauges = Gernrode();
		Gauges.Place.Empty();
		Gauges.Author.Empty();
		TestFalse(TEXT("Place and author are optional"), HasErrors(CheckAll(Gauges)));
		const TPair<ERailwayDraftGauge, double> Known[] = {{ERailwayDraftGauge::NotChosen, 0}, {ERailwayDraftGauge::Mm750, .75}, {ERailwayDraftGauge::Mm900, .9}, {ERailwayDraftGauge::Mm1000, 1}, {ERailwayDraftGauge::Mm1435, 1.435}, {ERailwayDraftGauge::Custom, .76}};
		Gauges.CustomGauge = TEXT("760");
		for (const auto& Entry : Known)
		{
			Gauges.Gauge = Entry.Key;
			TestEqual(TEXT("Gauge in metres"), GaugeMeters(Gauges), Entry.Value, 0.);
		}
	}
	for (const TCHAR* Folder : {TEXT(""), TEXT("/Game"), TEXT("/Game/"), TEXT("/Engine/Routes"), TEXT("C:/Routes"), TEXT("/Game/A B"), TEXT("/Game/A/"), TEXT("/Game/../A"), TEXT("/Game//A")})
		Expect(*(FString(TEXT("Folder ")) + Folder), General, TEXT("Folder.Invalid"), [Folder](auto& D) { D.Folder = Folder; });
	Expect(TEXT("Folder that is not packaged"), General, TEXT("Folder.NotScanned"), [](auto& D) { D.Folder = TEXT("/Game/RailwayOther"); }, ERailwayIssueSeverity::Warning);
	Expect(TEXT("Path too long"), General, TEXT("Path.Invalid"), [](auto& D) { D.Folder = TEXT("/Game/Railway/") + FString::ChrN(300, 'a'); });

	Expect(TEXT("Latitude missing"), Origin, TEXT("Number.Missing"), [](auto& D) { D.Latitude.Empty(); });
	Expect(TEXT("Latitude with comma"), Origin, TEXT("Number.Invalid"), [](auto& D) { D.Latitude = TEXT("51,7"); });
	Expect(TEXT("UTM value as latitude"), Origin, TEXT("Origin.Latitude"), [](auto& D) { D.Latitude = TEXT("5733198.4"); });
	Expect(TEXT("Longitude out of range"), Origin, TEXT("Origin.Longitude"), [](auto& D) { D.Longitude = TEXT("181"); });
	Expect(TEXT("Direction 360"), Origin, TEXT("Origin.Heading"), [](auto& D) { D.Heading = TEXT("360"); });
	Expect(TEXT("Height missing"), Origin, TEXT("Number.Missing"), [](auto& D) { D.Height.Empty(); });
	Expect(TEXT("Height source missing"), Origin, TEXT("Origin.HeightSource"), [](auto& D) { D.HeightSource = ERailwayDraftHeightSource::NotChosen; });
	Expect(TEXT("Swapped position"), Origin, TEXT("Crs.NoPreset"), [](auto& D) { Swap(D.Latitude, D.Longitude); });
	{
		auto Swapped = Gernrode();
		Swap(Swapped.Latitude, Swapped.Longitude);
		TestTrue(TEXT("The hint names the reason"), Check(Swapped, Origin)[0].Fix.ToString().Contains(TEXT("swapped")));
		TestEqual(TEXT("Nothing is corrected"), Swapped.Latitude, FString(TEXT("11.149353")));
	}
	const auto Manual = [](auto& D) { D.bUsePreset = false; D.VerticalCode = TEXT("7837"); };
	Expect(TEXT("Height system missing"), Origin, TEXT("Crs.VerticalMissing"), [](auto& D) { D.bUsePreset = false; });
	Expect(TEXT("Unknown height system"), Origin, TEXT("Crs.VerticalUnknown"), [&](auto& D) { Manual(D); D.VerticalCode = TEXT("4258"); });
	Expect(TEXT("Foreign height system"), Origin, TEXT("Crs.OutsideVertical"), [&](auto& D) { Manual(D); D.VerticalCode = TEXT("5703"); });
	Expect(TEXT("Unknown system"), Origin, TEXT("Crs.GeographicUnknown"), [&](auto& D) { Manual(D); D.GeographicCode = TEXT("999999"); });
	Expect(TEXT("Unsupported system"), Origin, TEXT("Crs.GeographicUnsupported"), [&](auto& D) { Manual(D); D.GeographicCode = TEXT("4314"); });
	Expect(TEXT("Projection of another system"), Origin, TEXT("Crs.ProjectedDatum"), [&](auto& D) { Manual(D); D.ProjectedCode = TEXT("32632"); });
	Expect(TEXT("Neighbour zone"), Origin, TEXT("Crs.OutsideProjected"), [&](auto& D) { Manual(D); D.ProjectedCode = TEXT("25833"); }, ERailwayIssueSeverity::Warning);
	Expect(TEXT("Ground scale without source"), Origin, TEXT("Scale.Source"), [](auto& D) { D.bGroundScale = true; D.EllipsoidalHeight = TEXT("250"); });
	Expect(TEXT("Impossible ellipsoidal height"), Origin, TEXT("Scale.Height"), [](auto& D) { D.bGroundScale = true; D.EllipsoidalHeight = TEXT("900"); D.EllipsoidalHeightSource = TEXT("test"); });

	Expect(TEXT("Corridor"), Elevation, TEXT("Terrain.Corridor"), [](auto& D) { D.CorridorMeters = TEXT("0"); });
	Expect(TEXT("Resolution for later"), Elevation, TEXT("Terrain.LevelLater"), [](auto& D) { D.TerrainLevel = 1; }, ERailwayIssueSeverity::Warning);
	Expect(TEXT("Level name"), Level, TEXT("Level.NameInvalid"), [](auto& D) { D.LevelName = TEXT("a/b"); });
	Expect(TEXT("Level named like an asset"), Level, TEXT("Level.NameUsed"), [](auto& D) { D.LevelName = D.RouteId.ToLower(); });
	Expect(TEXT("No existing level"), Level, TEXT("Level.Missing"), [](auto& D) { D.bNewLevel = false; });
	Expect(TEXT("Place in level"), Level, TEXT("Level.Position"), [](auto& D) { D.WorldX = TEXT("5733198"); });

	Draft = Gernrode();
	Draft.bGeographic = false;
	Draft.Latitude = Draft.Longitude = Draft.Height = TEXT("");
	Draft.HeightSource = ERailwayDraftHeightSource::NotChosen;
	TestFalse(TEXT("A synthetic route needs only name, gauge and direction"), HasErrors(CheckAll(Draft)));

	// Values in the assets.
	Draft = Gernrode();
	Draft.bGroundScale = true;
	Draft.EllipsoidalHeight = TEXT("249");
	Draft.EllipsoidalHeightSource = TEXT("test value");
	Draft.Heading = TEXT("270");
	Draft.TerrainLevel = 2;
	Draft.Gauge = ERailwayDraftGauge::Custom;
	Draft.CustomGauge = TEXT("760");
	Draft.Author = TEXT(" Synthetic author ");
	TStrongObjectPtr Geo(NewObject<URailwayGeoDefinition>());
	TStrongObjectPtr Terrain(NewObject<URailwayTerrainDefinition>());
	TStrongObjectPtr Route(NewObject<URailwayRouteDefinition>());
	FText Error;
	if (TestTrue(TEXT("Definitions"), MakeDefinitions(Draft, *Geo, *Terrain, *Route, Error)))
	{
		TArray<FText> Errors;
		TestTrue(TEXT("Geo is valid"), Geo->Validate(Errors));
		TestEqual(TEXT("Direction in radians"), Geo->HeadingRadians, 1.5 * UE_DOUBLE_PI, 1.e-15);
		TestTrue(TEXT("Estimate is not shown as a survey"), Geo->OriginHeightSource == ERailwayOriginHeightSource::AssignedByUser && Geo->OriginHeightNote.Contains(TEXT("unknown")));
		const auto Expected = Railway::Geo::ComputeGroundScaleFactor(Railway::Geo::FEllipsoid::Grs80(), FMath::DegreesToRadians(51.730031), 249);
		TestTrue(TEXT("Scale of the geo service"), Expected.IsOk() && Geo->RouteProjectionScaleFactor == Expected.Value() && Geo->ScaleFactorSource.Contains(TEXT("test value")));
		TestEqual(TEXT("Resolution"), Terrain->Levels[0].CellSizeMeters, 16.);
		TestTrue(TEXT("Place, author and own gauge"), Route->Region.ToString() == TEXT("Harz") && Route->Author == TEXT("Synthetic author") && Route->DefaultGaugeMeters == .76);
	}
	for (int32 Page = 0; Page < PageCount; ++Page) TestFalse(TEXT("Page has a name"), PageName(ERailwayWizardPage(Page)).IsEmpty());
	const auto Lines = RailwayWizard::Summary(Draft);
	TestTrue(TEXT("Summary"), Lines.Num() > 12);
	for (const TCHAR* Shown : {TEXT("Harz"), TEXT("Synthetic author"), TEXT("760 mm")})
		TestTrue(FString(TEXT("Summary shows ")) + Shown, Lines.ContainsByPredicate([Shown](const auto& Line) { return Line.Value.ToString().Contains(Shown); }));
	Same(*this, TEXT("Checks have no side effects"), Before, Content());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardDraftTest, "Railway.Editor.Wizard.Draft", RailwayWizardTest::Flags)
bool FRailwayWizardDraftTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Before = Content();
	auto Draft = Gernrode();
	Draft.Description = TEXT("Text with \"quotes\" and \u00E4");
	Draft.Latitude = TEXT("51,7"); // a wrong input is kept as typed
	Draft.Page = 3;
	Draft.ReferenceFiles.Add({TEXT("line.kml"), 1234567890123});
	Draft.Imagery = ERailwayDraftImagery::CesiumIon;
	Draft.Gauge = ERailwayDraftGauge::Custom;
	Draft.CustomGauge = TEXT("760,5");
	Draft.Author = TEXT("Synthetic author");
	FText Error;
	TestTrue(TEXT("Save"), RailwayDrafts::Save(Draft, Error));
	FRailwayRouteDraft Loaded;
	if (!TestTrue(TEXT("Load"), RailwayDrafts::Load(RailwayDrafts::DraftFile(Draft.Id), Loaded, Error))) return false;
	TestTrue(TEXT("All values return"), FRailwayRouteDraft::StaticStruct()->CompareScriptStruct(&Draft, &Loaded, PPF_None));
	FString Text;
	FFileHelper::LoadFileToString(Text, *RailwayDrafts::DraftFile(Draft.Id));
	TestFalse(TEXT("No absolute path, no token field"), Text.Contains(TEXT(":/")) || Text.Contains(TEXT(":\\")) || Text.Contains(TEXT("token")) || Text.Contains(FPlatformProcess::UserName()));

	{ // a draft from before the fields for place, author and gauge
		TArray<FString> Kept;
		Text.ParseIntoArrayLines(Kept);
		const int32 All = Kept.Num();
		Kept.RemoveAll([](const FString& Line) { return Line.Contains(TEXT("\"place\"")) || Line.Contains(TEXT("\"author\"")) || Line.Contains(TEXT("\"gauge\"")) || Line.Contains(TEXT("\"customGauge\"")); });
		TestEqual(TEXT("Four fields removed"), All - Kept.Num(), 4);
		const FString File = RailwayDrafts::Folder() / TEXT("older.txt");
		FFileHelper::SaveStringToFile(FString::Join(Kept, TEXT("\n")), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FRailwayRouteDraft Older;
		TestTrue(TEXT("An older draft opens"), RailwayDrafts::Load(File, Older, Error) && Older.Name == Draft.Name && Older.Latitude == Draft.Latitude && Older.Place.IsEmpty() && Older.Author.IsEmpty());
		TestTrue(TEXT("Its gauge must be chosen"), Older.Gauge == ERailwayDraftGauge::NotChosen && Has(RailwayWizard::CheckAll(Older), TEXT("Gauge.Missing")));
	}

	auto Second = Gernrode();
	FPlatformProcess::Sleep(.01f);
	RailwayDrafts::Save(Second, Error);
	FFileHelper::SaveStringToFile(TEXT("{ broken"), *(RailwayDrafts::Folder() / TEXT("broken.json")));
	FFileHelper::SaveStringToFile(Text.Replace(TEXT("\"format\": 1"), TEXT("\"format\": 99")), *(RailwayDrafts::Folder() / TEXT("newer.json")));
	int32 Unreadable = 0;
	const auto List = RailwayDrafts::List(&Unreadable);
	TestTrue(TEXT("List, newest first"), List.Num() == 2 && List[0].Id == Second.Id);
	TestEqual(TEXT("Damaged and newer drafts are counted"), Unreadable, 2);
	RailwayDrafts::Delete(Second.Id);
	TestEqual(TEXT("Delete one"), RailwayDrafts::List().Num(), 1);
	TestTrue(TEXT("Damaged files stay"), IFileManager::Get().FileExists(*(RailwayDrafts::Folder() / TEXT("broken.json"))));
	Same(*this, TEXT("Drafts create no content"), Before, Content());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardCreateTest, "Railway.Editor.Wizard.Create", RailwayWizardTest::Flags)
bool FRailwayWizardCreateTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Before = Content();
	for (const bool bGeographic : {true, false})
	{
		auto Draft = Gernrode();
		Draft.bGeographic = bGeographic;
		Draft.WorldX = TEXT("12.5");
		Draft.WorldZ = TEXT("-3");
		FText Error;
		RailwayDrafts::Save(Draft, Error);
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		if (!TestTrue(TEXT("Start: ") + Error.ToString(), Creation.IsValid())) return false;
		const auto Again = FRailwayRouteCreation::Start(Draft, Error);
		TestFalse(TEXT("The same draft cannot start twice"), Again.IsValid());
		if (!TestTrue(TEXT("Create: ") + Error.ToString(), RunAll(*Creation, Error))) return false;
		CheckRoute(*this, Draft);
		for (const auto& File : Creation->State().Files) AddInfo(TEXT("Created: ") + File.File);

		// The files alone are enough: leave, unload, open again.
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		TestTrue(TEXT("Open the saved level"), GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(RailwayWizard::LevelPackage(Draft)));
		CheckRoute(*this, Draft);
		auto* Workspace = URailwayEditorSubsystem::Get();
		Workspace->Refresh();
		TestTrue(TEXT("The workspace opens the route of the level"), Workspace->Context() && Workspace->Context()->Route == Creation->LoadRoute() && Workspace->Context()->Anchor());
		for (const auto& Issue : Workspace->Issues()) TestTrue(TEXT("Only notes: ") + Issue.What.ToString(), Issue.Severity == ERailwayIssueSeverity::Info);
		TestTrue(TEXT("Missing terrain is named"), Workspace->Issues().ContainsByPredicate([](const auto& Issue) { return Issue.Code == TEXT("Terrain.Empty"); }));

		auto Duplicate = Gernrode();
		RailwayWizard::SetId(Duplicate, Draft.RouteId);
		TestTrue(TEXT("Used ID and used names"), Has(RailwayWizard::CheckAll(Duplicate), TEXT("Route.IdUsed")) && Has(RailwayWizard::CheckAll(Duplicate), TEXT("Asset.Exists")) && Has(RailwayWizard::CheckAll(Duplicate), TEXT("Level.Exists")));
		TestFalse(TEXT("A used ID cannot start"), FRailwayRouteCreation::Start(Duplicate, Error).IsValid());

		if (!UndoAll(*this, *Creation)) return false;
		TestTrue(TEXT("Draft stays after undo, journal goes"), RailwayDrafts::List().Num() == 1 && FRailwayRouteCreation::Interrupted().IsEmpty());
		TestNull(TEXT("Workspace has no deleted route"), Workspace->Context());
		TestFalse(TEXT("The names are free again"), RailwayWizard::HasErrors(RailwayWizard::CheckAll(Draft)));
		RailwayDrafts::Delete(Draft.Id);
	}
	Same(*this, TEXT("Undo leaves nothing"), Before, Content());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardFaultTest, "Railway.Editor.Wizard.Faults", RailwayWizardTest::Flags)
bool FRailwayWizardFaultTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Before = Content();
	AddExpectedMessage(TEXT("Route creation stopped"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, -1);
	for (int32 Step = 0; Step < int32(ERailwayCreationStep::Count); ++Step)
		for (const bool bAfterWork : {false, true})
			for (const bool bContinue : {false, true})
			{
				const FString Case = FString::Printf(TEXT("Step %d %s, %s"), Step, bAfterWork ? TEXT("after") : TEXT("before"), bContinue ? TEXT("continue") : TEXT("undo"));
				const auto Draft = Gernrode();
				FText Error;
				auto Creation = FRailwayRouteCreation::Start(Draft, Error);
				if (!TestTrue(Case + TEXT(" start: ") + Error.ToString(), Creation.IsValid())) return false;
				FRailwayRouteCreation::Fault = [&](ERailwayCreationStep At, bool bAfter) { return int32(At) == Step && bAfter == bAfterWork; };
				TestFalse(Case + TEXT(" stops"), RunAll(*Creation, Error));
				FRailwayRouteCreation::Fault = nullptr;
				// Only the journal survives, as after a crash.
				Creation.Reset();
				TestEqual(Case + TEXT(" is listed"), FRailwayRouteCreation::Interrupted().Num(), 1);
				Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
				if (!TestTrue(Case + TEXT(" resume: ") + Error.ToString(), Creation.IsValid())) return false;
				if (bContinue)
				{
					if (!TestTrue(Case + TEXT(" continues: ") + Error.ToString(), RunAll(*Creation, Error))) return false;
					CheckRoute(*this, Draft);
				}
				if (!UndoAll(*this, *Creation) || !Same(*this, Case, Before, Content())) return false;
			}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardExistingLevelTest, "Railway.Editor.Wizard.ExistingLevel", RailwayWizardTest::Flags)
bool FRailwayWizardExistingLevelTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Clean = Content();
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	// The level of the "user" is made by the wizard itself, plus one actor.
	const auto Host = Gernrode();
	FText Error;
	const auto HostCreation = FRailwayRouteCreation::Start(Host, Error);
	if (!TestTrue(TEXT("Host level: ") + Error.ToString(), HostCreation && RunAll(*HostCreation, Error))) return false;
	auto* Actor = GEditor->GetEditorWorldContext().World()->SpawnActor<AStaticMeshActor>();
	UPackage* ActorPackage = Actor->GetExternalPackage();
	const FGuid ActorId = Actor->GetActorGuid();

	auto Draft = Gernrode();
	Draft.bNewLevel = false;
	Draft.ExistingLevel = RailwayWizard::LevelPackage(Host);
	Draft.WorldX = TEXT("100");
	TestTrue(TEXT("Existing level needs a confirmation"), Has(RailwayWizard::Check(Draft, Level), TEXT("Level.NotConfirmed")));
	Draft.bExistingConfirmed = true;
	TestTrue(TEXT("Existing anchor is found"), RailwayWizard::CountAnchors(Draft.ExistingLevel) == 1 && Has(RailwayWizard::Check(Draft, Level), TEXT("Level.HasRoute"), ERailwayIssueSeverity::Warning));
	TestFalse(TEXT("Unsaved level changes are never discarded"), FRailwayRouteCreation::Start(Draft, Error).IsValid());
	TestTrue(TEXT("The unsaved actor is still there"), IsValid(Actor) && ActorPackage->IsDirty());
	TestTrue(TEXT("Save the actor"), UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true));
	TestTrue(TEXT("Actor of the user keeps the created level"), !HostCreation->PlanUndo().ContainsByPredicate([](const auto& Item) { return Item.bRemove; }));

	const auto Before = Content();
	for (const bool bOpen : {true, false})
	{
		if (!bOpen) UEditorLoadingAndSavingUtils::NewBlankMap(false);
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		if (!TestTrue(TEXT("Create in existing level: ") + Error.ToString(), Creation && RunAll(*Creation, Error))) return false;
		CheckRoute(*this, Draft);
		const auto After = Content();
		for (const auto& File : Before) TestTrue(TEXT("Unchanged: ") + File.Key, After.FindRef(File.Key) == File.Value);
		if (!bOpen) UEditorLoadingAndSavingUtils::NewBlankMap(false); // undo while the level is closed
		if (!UndoAll(*this, *Creation) || !Same(*this, TEXT("Undo in existing level"), Before, Content())) return false;
		TestEqual(TEXT("Only the anchor of the other route is left"), RailwayWizard::CountAnchors(Draft.ExistingLevel), 1);
	}

	if (!TestTrue(TEXT("Level opens after undo"), Levels->LoadLevel(Draft.ExistingLevel))) return false;
	// World Partition does not load distant regions when a level opens, so ask for the actor instead of searching the loaded ones.
	const FWorldPartitionReference Found(GEditor->GetEditorWorldContext().World()->GetWorldPartition(), ActorId);
	TestTrue(TEXT("Actor of the user is still in the level"), Found.IsValid() && Cast<AStaticMeshActor>(Found.GetActor()));
	Purge(Clean, Host);
	Same(*this, TEXT("All test content is gone"), Clean, Content());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardProtectionTest, "Railway.Editor.Wizard.Protection", RailwayWizardTest::Flags)
bool FRailwayWizardProtectionTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Clean = Content();
	const auto Draft = Gernrode();
	FText Error;
	const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
	if (!TestTrue(TEXT("Create: ") + Error.ToString(), Creation && RunAll(*Creation, Error))) return false;
	auto* Route = Creation->LoadRoute();
	const FString File = RailwayWizard::PackageFile(Route->GetPackage()->GetName(), false);
	TArray<uint8> Original;
	FFileHelper::LoadFileToArray(Original, *File);

	const FText Description = Route->Description;
	Route->Description = INVTEXT("Changed by the user");
	Route->MarkPackageDirty();
	const auto Planned = Creation->PlanUndo();
	const auto KeepsAssets = [&](const TArray<FRailwayUndoItem>& Plan)
	{
		int32 Kept = 0;
		for (const auto& Item : Plan)
			if (Item.File.Contains(Draft.RouteId) && Item.File.EndsWith(TEXT(".uasset")) && !Item.bRemove && !Item.Reason.IsEmpty()) ++Kept;
		return Kept == 3;
	};
	TestTrue(TEXT("Unsaved change keeps all three assets"), KeepsAssets(Planned));
	TestTrue(TEXT("Save the change"), UEditorLoadingAndSavingUtils::SavePackages({Route->GetPackage()}, false));
	TestTrue(TEXT("Saved change keeps all three assets"), KeepsAssets(Creation->PlanUndo()));

	// The level is not affected and goes; the changed route stays complete.
	const auto Plan = Creation->PlanUndo();
	const FString Changed = LexToString(FMD5Hash::HashFile(*File));
	TestTrue(TEXT("Undo the rest: ") + Error.ToString(), Creation->Undo(Plan, Error));
	TestEqual(TEXT("The changed asset is untouched"), LexToString(FMD5Hash::HashFile(*File)), Changed);
	TestFalse(TEXT("The level is gone"), FPackageName::DoesPackageExist(RailwayWizard::LevelPackage(Draft)));

	// A new creation must not take or overwrite these files.
	const auto Before = Content();
	auto Other = Gernrode();
	Other.Folder = Draft.Folder;
	TestFalse(TEXT("Another route fits into the same folder"), RailwayWizard::HasErrors(RailwayWizard::CheckAll(Other)));
	const auto Second = FRailwayRouteCreation::Start(Other, Error);
	if (!TestTrue(TEXT("Second route: ") + Error.ToString(), Second && RunAll(*Second, Error))) return false;
	const auto OldPlan = Second->PlanUndo();
	UEditorLoadingAndSavingUtils::SavePackages({Second->LoadRoute()->GetPackage()}, false);
	TestFalse(TEXT("An outdated confirmation is refused"), Second->Undo(OldPlan, Error));
	TestTrue(TEXT("Undo of the second route: ") + Error.ToString(), Second->Undo(Second->PlanUndo(), Error));
	const auto After = Content();
	for (const auto& Entry : Before) TestTrue(TEXT("Undo of the second route leaves the first: ") + Entry.Key, After.FindRef(Entry.Key) == Entry.Value);

	Purge(Clean, Draft);
	Same(*this, TEXT("All test content is gone"), Clean, Content());
	return true;
}

/** The user works on between a stop and its continuation. Nothing of that may be taken over or deleted. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardInterruptionTest, "Railway.Editor.Wizard.Interruption", RailwayWizardTest::Flags)
bool FRailwayWizardInterruptionTest::RunTest(const FString&)
{
	FScope Scope;
	const auto Clean = Content();
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	FText Error;
	const auto StopAt = [&](const FRailwayRouteDraft& Draft, ERailwayCreationStep Step, bool bAfter)
	{
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		FRailwayRouteCreation::Fault = [Step, bAfter](ERailwayCreationStep At, bool bAt) { return At == Step && bAt == bAfter; };
		TestFalse(TEXT("Stops"), Creation && RunAll(*Creation, Error));
		FRailwayRouteCreation::Fault = nullptr;
	};
	const auto AddActor = [&]
	{
		GEditor->GetEditorWorldContext().World()->SpawnActor<AStaticMeshActor>();
		TestTrue(TEXT("The user saves"), UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true) && RailwayWizard::UnsavedLevelPackages().IsEmpty());
	};
	const auto Unchanged = [&](const FString& What, const TMap<FString, FString>& Files)
	{
		const auto Now = Content();
		for (const auto& File : Files) TestTrue(What + TEXT(": ") + File.Key, Now.FindRef(File.Key) == File.Value);
	};

	// 1. Stopped between two steps; the user makes a level with the planned name.
	{
		const auto Draft = Gernrode();
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		if (!TestTrue(TEXT("First step: ") + Error.ToString(), Creation && Creation->Run(Error))) return false;
		const auto Own = Content();
		TestTrue(TEXT("Level of the user"), Levels->NewLevel(RailwayWizard::LevelPackage(Draft), true));
		AddActor();
		auto Theirs = Content();
		for (const auto& File : Own) Theirs.Remove(File.Key);
		TestTrue(TEXT("The user has files"), Theirs.Num() >= 3);
		TestFalse(TEXT("A level of the user is not taken over"), Creation->Run(Error));
		TestTrue(TEXT("The reason names the file"), Error.ToString().Contains(FPackageName::GetShortName(RailwayWizard::LevelPackage(Draft))));
		TestTrue(TEXT("Undo: ") + Error.ToString(), Creation->Undo(Creation->PlanUndo(), Error));
		Unchanged(TEXT("Level of the user stays"), Theirs);
		TestFalse(TEXT("Own assets are gone"), FPackageName::DoesPackageExist(RailwayWizard::AssetPackages(Draft)[2]));
		Purge(Clean, Draft);
	}

	// 2. The same for an asset, before the first step.
	{
		const auto Draft = Gernrode();
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		const FString File = RailwayWizard::PackageFile(RailwayWizard::AssetPackages(Draft)[1], false);
		FFileHelper::SaveStringToFile(TEXT("file of the user"), *File);
		TestFalse(TEXT("An asset of the user is not taken over"), Creation && Creation->Run(Error));
		TestTrue(TEXT("Nothing to undo"), Creation->PlanUndo().IsEmpty() && Creation->Undo({}, Error));
		TestTrue(TEXT("Asset of the user stays"), IFileManager::Get().FileExists(*File));
		Purge(Clean, Draft);
	}

	// 3. Crash after the level was made and before it was noted; the user adds an actor and continues.
	{
		const auto Draft = Gernrode();
		StopAt(Draft, ERailwayCreationStep::Level, true);
		const auto Own = Content();
		AddActor();
		TMap<FString, FString> Theirs = Content();
		for (const auto& File : Own) Theirs.Remove(File.Key);
		Theirs = Theirs.FilterByPredicate([](const auto& File) { return File.Value != TEXT("folder"); });
		TestEqual(TEXT("One actor file"), Theirs.Num(), 1);
		const auto Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
		if (!TestTrue(TEXT("Resume: ") + Error.ToString(), Creation.IsValid())) return false;
		const auto Keeps = [&] { return !Creation->PlanUndo().ContainsByPredicate([](const auto& Item) { return Item.bRemove; }); };
		TestTrue(TEXT("Actor of the user keeps the level before continuing"), Keeps());
		TestTrue(TEXT("Continues: ") + Error.ToString(), RunAll(*Creation, Error));
		TestTrue(TEXT("Actor of the user keeps the level afterwards"), Keeps());
		TestTrue(TEXT("Undo that keeps everything"), Creation->Undo(Creation->PlanUndo(), Error));
		Unchanged(TEXT("Actor of the user stays"), Theirs);
		Purge(Clean, Draft);
	}

	// 4. The assets were not noted: the list must say so, also after continuing.
	{
		const auto Draft = Gernrode();
		StopAt(Draft, ERailwayCreationStep::Assets, true);
		const auto Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
		if (!TestTrue(TEXT("Resume: ") + Error.ToString(), Creation && RunAll(*Creation, Error))) return false;
		const auto Plan = Creation->PlanUndo();
		for (const FString& Package : RailwayWizard::AssetPackages(Draft))
			TestTrue(TEXT("Marked as not verified: ") + Package, Plan.ContainsByPredicate([&](const auto& Item) { return Item.bUnverified && Package.EndsWith(FPaths::GetBaseFilename(Item.File, false)); }));

		// Another saved asset uses the geo reference: assets stay, the unused level goes.
		const FString UserName = Draft.Folder / TEXT("UserTerrain");
		auto* UserTerrain = NewObject<URailwayTerrainDefinition>(CreatePackage(*UserName), TEXT("UserTerrain"), RF_Public | RF_Standalone);
		UserTerrain->Geo = Creation->LoadRoute()->Geo;
		UserTerrain->DefinitionId = FName(Draft.RouteId + TEXT("_User"));
		UserTerrain->DisplayName = INVTEXT("Terrain of the user");
		IAssetRegistry::GetChecked().AssetCreated(UserTerrain);
		UserTerrain->MarkPackageDirty();
		const auto AssetsStay = [&]
		{
			for (const auto& Item : Creation->PlanUndo())
				if (Item.bRemove && RailwayWizard::AssetPackages(Draft).ContainsByPredicate([&](const FString& Package) { return Package.EndsWith(FPaths::GetBaseFilename(Item.File, false)); })) return false;
			return true;
		};
		TestTrue(TEXT("An unsaved user keeps the assets"), AssetsStay());
		TestTrue(TEXT("Save the other asset"), UEditorLoadingAndSavingUtils::SavePackages({UserTerrain->GetPackage()}, false));
		TestTrue(TEXT("A saved user keeps the assets"), AssetsStay());
		TestFalse(TEXT("The older confirmation does not count for changed files"), Creation->PlanUndo() == Plan);
		TestTrue(TEXT("Undo of the unused part: ") + Error.ToString(), Creation->Undo(Creation->PlanUndo(), Error));
		for (const FString& Package : RailwayWizard::AssetPackages(Draft)) TestTrue(TEXT("Used asset stays: ") + Package, FPackageName::DoesPackageExist(Package));
		Purge(Clean, Draft);
	}

	// 5. One asset is missing and a staged file is left, as after a crash inside the step.
	{
		const auto Draft = Gernrode();
		StopAt(Draft, ERailwayCreationStep::Assets, true);
		const FString File = RailwayWizard::PackageFile(RailwayWizard::AssetPackages(Draft)[1], false);
		if (UPackage* Package = FindPackage(nullptr, *RailwayWizard::AssetPackages(Draft)[1])) ObjectTools::DeleteObjectsUnchecked({Package->FindAssetInPackage()});
		TestTrue(TEXT("One is missing"), !IFileManager::Get().FileExists(*File) || IFileManager::Get().Delete(*File));
		FFileHelper::SaveStringToFile(TEXT("staged"), *(File + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp")));
		const auto Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
		TestFalse(TEXT("Incomplete assets are not used"), Creation && Creation->Run(Error));
		UndoAll(*this, *Creation);
		Same(*this, TEXT("Undo of a half step"), Clean, Content());
	}

	// 6. The journal itself.
	{
		const auto Draft = Gernrode();
		StopAt(Draft, ERailwayCreationStep::Assets, true);
		const FString Journal = RailwayDrafts::JournalFile(Draft.Id);
		FString Text;
		FFileHelper::LoadFileToString(Text, *Journal);
		TestFalse(TEXT("No absolute path in the journal"), Text.IsEmpty() || Text.Contains(TEXT(":/")) || Text.Contains(TEXT(":\\")) || Text.Contains(FPlatformProcess::UserName()));
		TestTrue(TEXT("As after a crash while it was replaced"), IFileManager::Get().Move(*(Journal + TEXT(".tmp")), *Journal));
		TestEqual(TEXT("The new journal is found"), FRailwayRouteCreation::Interrupted().Num(), 1);
		const auto Before = Content();
		int32 Unreadable = 0;
		for (const FString& Bad : {Text.Left(Text.Len() / 2), Text.Replace(TEXT("\"anchorPackage\": \"\""), TEXT("\"anchorPackage\": \"/Game/NewMap\"")), Text.Replace(TEXT("\"format\": 1"), TEXT("\"format\": 99"))})
		{
			TestNotEqual(TEXT("The text was changed"), Bad, Text);
			FFileHelper::SaveStringToFile(Bad, *Journal);
			TestTrue(TEXT("A damaged journal is refused"), FRailwayRouteCreation::Interrupted(&Unreadable).IsEmpty() && Unreadable == 1);
		}
		Same(*this, TEXT("Damaged journal"), Before, Content());
		FFileHelper::SaveStringToFile(Text, *Journal);
		const auto Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
		if (!TestTrue(TEXT("Resume: ") + Error.ToString(), Creation.IsValid())) return false;
		Creation->Keep();
		TestTrue(TEXT("Keep forgets the creation and leaves the files"), FRailwayRouteCreation::Interrupted().IsEmpty() && Same(*this, TEXT("Keep"), Before, Content()));
		Purge(Clean, Draft);
	}
	Same(*this, TEXT("All test content is gone"), Clean, Content());
	return true;
}

// ---------------------------------------------------------------- window

namespace RailwayWizardTest
{
TSharedPtr<SWidget> Find(const TSharedRef<SWidget>& Root, FName Tag)
{
	if (Root->GetTag() == Tag) return Root;
	if (!Root->GetVisibility().IsVisible()) return nullptr;
	FChildren* Children = Root->GetChildren();
	for (int32 I = 0; Children && I < Children->Num(); ++I)
		if (const auto Found = Find(Children->GetChildAt(I), Tag)) return Found;
	return nullptr;
}

/** Input goes through the Slate application like that of a user: mouse with rendering, keyboard without. */
struct FUser
{
	FAutomationTestBase& Test;

	TSharedPtr<SWidget> Get(FName Tag) const
	{
		const auto Wizard = SRailwayRouteWizard::Current();
		if (Wizard && GUsingNullRHI) // Slate updates the visibility of fields in the layout pass, which does not run without drawing
		{
			Wizard->MarkPrepassAsDirty();
			Wizard->SlatePrepass();
		}
		const auto Widget = Wizard ? Find(Wizard.ToSharedRef(), Tag) : nullptr;
		Test.TestTrue(TEXT("Control exists: ") + Tag.ToString(), Widget.IsValid());
		return Widget;
	}

	void Click(FName Tag) const
	{
		const auto Widget = Get(Tag);
		if (!Widget) return;
		auto& Slate = FSlateApplication::Get();
		if (!Test.TestTrue(TEXT("Control is enabled: ") + Tag.ToString(), Widget->IsEnabled())) return;
		const FGeometry& Place = Widget->GetTickSpaceGeometry();
		if (GUsingNullRHI || Place.GetLocalSize().X < 1)
		{
			Slate.SetKeyboardFocus(Widget, EFocusCause::Navigation);
			const FKeyEvent Space(EKeys::SpaceBar, FModifierKeysState(), 0, false, 0, 0);
			Slate.ProcessKeyDownEvent(Space);
			Slate.ProcessKeyUpEvent(Space);
			return;
		}
		// Left part: long radio labels do not fill the row.
		const FVector2D Point = Place.LocalToAbsolute(FVector2D(FMath::Min(10., Place.GetLocalSize().X / 2), Place.GetLocalSize().Y / 2));
		const auto Window = Slate.FindWidgetWindow(Widget.ToSharedRef());
		const auto Event = [&Point](const TSet<FKey>& Pressed) { return FPointerEvent(0, FSlateApplication::CursorPointerIndex, Point, Point, Pressed, EKeys::LeftMouseButton, 0, FModifierKeysState()); };
		Slate.ProcessMouseMoveEvent(Event({}));
		Slate.ProcessMouseButtonDownEvent(Window ? Window->GetNativeWindow() : nullptr, Event({EKeys::LeftMouseButton}));
		Slate.ProcessMouseButtonUpEvent(Event({}));
	}

	void Type(FName Tag, const FString& Text) const
	{
		const auto Widget = Get(Tag);
		if (!Widget) return;
		auto& Slate = FSlateApplication::Get();
		Slate.SetKeyboardFocus(Widget, EFocusCause::Navigation);
		const FModifierKeysState Control(false, false, true, false, false, false, false, false, false);
		Slate.ProcessKeyDownEvent(FKeyEvent(EKeys::A, Control, 0, false, 'A', 'A'));
		Slate.ProcessKeyUpEvent(FKeyEvent(EKeys::A, Control, 0, false, 'A', 'A'));
		if (Text.IsEmpty()) Slate.ProcessKeyCharEvent(FCharacterEvent(TCHAR(8), FModifierKeysState(), 0, false)); // backspace
		for (const TCHAR C : Text) Slate.ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false));
	}

	/** Only with -RailwayWizardScreenshots=<folder>. */
	void Shot(const FString& Name, bool bMainWindow = false) const
	{
		FString Folder;
		if (!FParse::Value(FCommandLine::Get(), TEXT("RailwayWizardScreenshots="), Folder) || GUsingNullRHI) return;
		const auto Wizard = SRailwayRouteWizard::Current();
		const auto Window = bMainWindow ? FGlobalTabmanager::Get()->GetRootWindow() : Wizard ? FSlateApplication::Get().FindWidgetWindow(Wizard.ToSharedRef()) : nullptr;
		TArray<FColor> Pixels;
		FIntVector Size(0);
		if (!Test.TestTrue(TEXT("Screenshot ") + Name, Window && FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, Size))) return;
		for (FColor& Pixel : Pixels) Pixel.A = 255;
		Test.TestTrue(TEXT("Screenshot saved ") + Name, FImageUtils::SaveImageByExtension(*(Folder / Name + TEXT(".png")), FImageView(Pixels.GetData(), Size.X, Size.Y)));
	}
};

struct FWindowRun
{
	FScope Scope;
	TMap<FString, FString> Clean = Content();
	FRailwayRouteDraft Made;
	double Started = 0;
	~FWindowRun()
	{
		SRailwayRouteWizard::CloseNow();
		const auto Tabs = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
		for (const FName Id : {RailwayWorkspace::OutlinerTab, RailwayWorkspace::PropertiesTab, RailwayWorkspace::HeightProfileTab, RailwayWorkspace::ValidationTab})
			if (const auto Tab = Tabs->FindExistingLiveTab(Id)) Tab->RequestCloseTab();
		GLevelEditorModeTools().ActivateMode(FBuiltinEditorModes::EM_Default);
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayWizardWindowTest, "Railway.Editor.Wizard.Window", RailwayWizardTest::Flags)
bool FRailwayWizardWindowTest::RunTest(const FString&)
{
	const auto Run = MakeShared<FWindowRun>();
	const FUser User{*this};
	using EPhase = SRailwayRouteWizard::EPhase;
	const auto Step = [](TFunction<void()> Do, float Pause = .3f)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Do] { Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause)); // draw, so that geometry and pictures are current
	};
	const auto WaitFor = [this, Run](EPhase Phase)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run] { Run->Started = FPlatformTime::Seconds(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run, Phase]
		{
			const auto Wizard = SRailwayRouteWizard::Current();
			if (Wizard && Wizard->Phase() == Phase) return true;
			if (Wizard && Wizard->Phase() == EPhase::Running && FPlatformTime::Seconds() - Run->Started < 120) return false;
			return TestTrue(TEXT("The wizard reaches the next state"), false) || true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(.5f));
	};
	const auto Page = [](ERailwayWizardPage Is) { const auto Wizard = SRailwayRouteWizard::Current(); return Wizard && Wizard->Phase() == EPhase::Edit && Wizard->Draft().Page == int32(Is); };

	// Opened from the toolbar tool; cancelled without input.
	Step([] { static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get()).FindTool(TEXT("Railway.NewRoute"))->Execute(); });
	Step([this, User, Page]
	{
		TestTrue(TEXT("Starts at the first page"), Page(General));
		const auto Wizard = SRailwayRouteWizard::Current();
		TestTrue(TEXT("A second click shows the same window"), Wizard == SRailwayRouteWizard::Open());
		User.Click(TEXT("Wizard.Cancel"));
	});
	Step([this, Run]
	{
		TestFalse(TEXT("Cancel closes"), SRailwayRouteWizard::Current().IsValid());
		TestEqual(TEXT("Cancel leaves no draft"), RailwayDrafts::List().Num(), 0);
		Same(*this, TEXT("Cancel"), Run->Clean, Content());
		SRailwayRouteWizard::Open();
	});

	// Georeferenced route, all pages.
	const FString Suffix = FGuid::NewGuid().ToString().Left(4);
	Step([User, Suffix]
	{
		User.Type(TEXT("Name"), TEXT("Gernrode WizardUi ") + Suffix);
		User.Type(TEXT("Description"), TEXT("Provisional test data, not surveyed"));
		User.Type(TEXT("Place"), TEXT("Harz"));
		User.Type(TEXT("Author"), TEXT("Synthetic author"));
		User.Click(FName(TEXT("Gauge"), 5)); // other gauge
	});
	Step([this, User]
	{
		TestTrue(TEXT("The click chose an own gauge"), SRailwayRouteWizard::Current()->Draft().Gauge == ERailwayDraftGauge::Custom);
		User.Type(TEXT("CustomGauge"), TEXT("1.435"));
	});
	Step([this, User]
	{
		TestTrue(TEXT("Metres in the field for millimetres"), Has(SRailwayRouteWizard::Current()->Issues(), TEXT("Gauge.Range")));
		User.Shot(TEXT("01a_General_Gauge"));
		User.Click(FName(TEXT("Gauge"), 3)); // 1000 mm
	});
	Step([this, User, Suffix]
	{
		const auto& Draft = SRailwayRouteWizard::Current()->Draft();
		TestEqual(TEXT("Typed name"), Draft.Name, TEXT("Gernrode WizardUi ") + Suffix);
		TestEqual(TEXT("ID follows"), Draft.RouteId, TEXT("Gernrode_WizardUi_") + Suffix);
		TestTrue(TEXT("Place, author and gauge"), Draft.Place == TEXT("Harz") && Draft.Author == TEXT("Synthetic author") && Draft.Gauge == ERailwayDraftGauge::Mm1000 && !Has(SRailwayRouteWizard::Current()->Issues(), TEXT("Gauge.Range")));
		User.Shot(TEXT("01_General"));
		User.Click(TEXT("Wizard.Next"));
	});
	Step([this, User, Page]
	{
		TestTrue(TEXT("Next"), Page(Origin));
		User.Type(TEXT("Latitude"), TEXT("51,730031"));
		User.Type(TEXT("Longitude"), TEXT("11.149353"));
	});
	Step([this, User]
	{
		TestTrue(TEXT("Comma is refused"), Has(SRailwayRouteWizard::Current()->Issues(), TEXT("Number.Invalid")));
		User.Shot(TEXT("02a_Origin_Error"));
		User.Type(TEXT("Latitude"), TEXT("51.730031"));
		User.Type(TEXT("Height"), TEXT("204"));
		User.Type(TEXT("HeightNote"), TEXT("Test value, height system not confirmed"));
		User.Type(TEXT("Heading"), TEXT("90"));
		User.Click(FName(TEXT("HeightSource"), 3));
	});
	Step([this, User]
	{
		const auto& Draft = SRailwayRouteWizard::Current()->Draft();
		TestTrue(TEXT("Height source by click"), Draft.HeightSource == ERailwayDraftHeightSource::Estimate);
		User.Shot(TEXT("02_Origin"));
		User.Click(TEXT("Wizard.Back"));
	});
	Step([this, User, Page, Suffix]
	{
		TestTrue(TEXT("Back"), Page(General) && SRailwayRouteWizard::Current()->Draft().Name.EndsWith(Suffix));
		TestTrue(TEXT("Going back keeps the inputs"), SRailwayRouteWizard::Current()->Draft().Latitude == TEXT("51.730031"));
		User.Click(FName(TEXT("Wizard.Page"), int32(Reference) + 1)); // page list
	});
	Step([this, User, Page] { TestTrue(TEXT("Page list"), Page(Reference)); User.Shot(TEXT("03_Reference")); User.Click(TEXT("Wizard.Next")); });
	Step([this, User, Page] { TestTrue(TEXT("Elevation"), Page(Elevation)); User.Type(TEXT("CorridorMeters"), TEXT("2500")); User.Shot(TEXT("04_Elevation")); User.Click(TEXT("Wizard.Next")); });
	// Interrupted by the user: the window goes away, the draft comes back.
	Step([] { SRailwayRouteWizard::CloseNow(); });
	Step([] { SRailwayRouteWizard::Open(); });
	Step([this, User]
	{
		TestTrue(TEXT("Drafts are offered"), SRailwayRouteWizard::Current()->Phase() == EPhase::Start);
		User.Shot(TEXT("00_Start"));
		User.Click(TEXT("Wizard.OpenDraft"));
	});
	Step([this, User, Page]
	{
		TestTrue(TEXT("Continues at the saved page with the inputs"), Page(Level) && SRailwayRouteWizard::Current()->Draft().CorridorMeters == TEXT("2500"));
		User.Shot(TEXT("05_Level"));
		User.Click(TEXT("Wizard.Next"));
	});
	Step([this, User, Page] { TestTrue(TEXT("Imagery"), Page(Imagery)); User.Shot(TEXT("06_Imagery")); User.Click(TEXT("Wizard.Next")); });
	Step([this, User, Page, Run]
	{
		TestTrue(TEXT("Summary"), Page(ERailwayWizardPage::Summary));
		User.Shot(TEXT("07_Summary"));
		Same(*this, TEXT("Nothing is created while configuring"), Run->Clean, Content());
		// First run: stops after the level was made, as an error would.
		Run->Made = SRailwayRouteWizard::Current()->Draft();
		FRailwayRouteCreation::Fault = [](ERailwayCreationStep At, bool bAfter) { return At == ERailwayCreationStep::Level && bAfter; };
		User.Click(TEXT("Wizard.Create"));
	});
	WaitFor(EPhase::Stopped);
	Step([User]
	{
		FRailwayRouteCreation::Fault = nullptr;
		User.Shot(TEXT("08a_Stopped"));
		User.Click(TEXT("Wizard.Undo"));
	});
	Step([User] { User.Shot(TEXT("08b_Undo")); User.Click(TEXT("Wizard.UndoNow")); }, 1.f);
	Step([this, User, Run, Page]
	{
		TestTrue(TEXT("Back at the summary with the inputs"), Page(ERailwayWizardPage::Summary) && SRailwayRouteWizard::Current()->Draft().Latitude == TEXT("51.730031"));
		Same(*this, TEXT("Undo in the window"), Run->Clean, Content());
		User.Click(TEXT("Wizard.Create"));
	});
	WaitFor(EPhase::Done);
	Step([this, User, Run]
	{
		auto Expected = Run->Made;
		TestEqual(TEXT("Corridor of the input"), Expected.CorridorMeters, FString(TEXT("2500")));
		User.Shot(TEXT("08_Create"));
		auto* Workspace = URailwayEditorSubsystem::Get();
		const auto* Context = Workspace->Context();
		if (!TestTrue(TEXT("Route is open in the workspace"), Context && Context->Route.IsValid() && Context->Route->DefinitionId == FName(Expected.RouteId) && Context->Anchor())) return;
		TestTrue(TEXT("Railway Mode"), GLevelEditorModeTools().IsModeActive(URailwayEditorMode::ModeId));
		TestTrue(TEXT("Outliner and selection"), Workspace->Outline().IsValid() && Workspace->Selection().Num() == 1 && Workspace->Selection()[0].Kind == RailwaySelection::Route);
		TestTrue(TEXT("Gauge, place and author in the asset"), Context->Route->DefaultGaugeMeters == 1 && Context->Route->Region.ToString() == TEXT("Harz") && Context->Route->Author == TEXT("Synthetic author"));
		TestTrue(TEXT("Corridor in the asset"), Context->Terrain->Corridor.HalfWidthsMeters == TArray<double>{2500});
		TestEqual(TEXT("Position of the anchor"), RailwayRouteOutline::DescribePosition(*Context, Context->Anchor()->GetActorLocation()).ToString(), FString(TEXT("51.730031 N  11.149353 E  H 204.00 m")));
		TestFalse(TEXT("No errors in the route check"), Workspace->Issues().ContainsByPredicate([](const auto& Issue) { return Issue.Severity == ERailwayIssueSeverity::Error; }));
		TestTrue(TEXT("Draft and journal are gone"), RailwayDrafts::List().IsEmpty() && FRailwayRouteCreation::Interrupted().IsEmpty());
		TestTrue(TEXT("Everything is saved"), RailwayWizard::UnsavedLevelPackages().IsEmpty() && !Context->Route->GetPackage()->IsDirty());
		User.Click(TEXT("Wizard.Finish"));
	}, 3.f);
	Step([this, User]
	{
		TestFalse(TEXT("Closed"), SRailwayRouteWizard::Current().IsValid());
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		if (Context && Context->Anchor())
			for (const auto* Client : GEditor->GetLevelViewportClients())
				if (Client->IsPerspective()) TestTrue(TEXT("The camera looks at the origin"), FVector::Dist(Client->GetViewLocation(), Context->Anchor()->GetActorLocation()) < 50000);
		AddInfo(FRailwayEditorModeToolkit::StatusText().ToString());
		TestTrue(TEXT("Camera has coordinates"), FRailwayEditorModeToolkit::StatusText().ToString().Contains(TEXT("51.7")));
		User.Shot(TEXT("09_Workspace"), true);
	});

	// Synthetic route: name and gauge only.
	Step([this, Run] { Purge(Run->Clean, Run->Made); Same(*this, TEXT("Test content is gone"), Run->Clean, Content()); SRailwayRouteWizard::Open(); });
	Step([User, Suffix] { User.Type(TEXT("Name"), TEXT("Synthetic WizardUi ") + Suffix); User.Click(FName(TEXT("bGeographic"), 2)); User.Click(FName(TEXT("Gauge"), 4)); });
	Step([User] { User.Click(FName(TEXT("Wizard.Page"), int32(Origin) + 1)); });
	Step([User] { User.Shot(TEXT("10_Synthetic_Origin")); User.Click(FName(TEXT("Wizard.Page"), int32(ERailwayWizardPage::Summary) + 1)); });
	Step([this, User, Run]
	{
		Run->Made = SRailwayRouteWizard::Current()->Draft();
		TestFalse(TEXT("Synthetic"), Run->Made.bGeographic);
		User.Click(TEXT("Wizard.Create"));
		User.Click(TEXT("Wizard.Stop"));
	});
	WaitFor(EPhase::Stopped);
	Step([this, User]
	{
		const auto Wizard = SRailwayRouteWizard::Current();
		TestTrue(TEXT("Stop leaves unfinished steps"), FRailwayRouteCreation::Interrupted().Num() == 1);
		User.Click(TEXT("Wizard.Continue"));
	});
	WaitFor(EPhase::Done);
	Step([this, User, Run]
	{
		User.Shot(TEXT("11_Synthetic_Create"));
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		TestTrue(TEXT("Synthetic route is open"), Context && Context->Route.IsValid() && Context->Anchor() && !Context->Geo->bHasGeographicReference);
		User.Click(TEXT("Wizard.Finish"));
	}, 2.f);
	Step([this, User, Run]
	{
		User.Shot(TEXT("12_Synthetic_Workspace"), true);
		Purge(Run->Clean, Run->Made);
		Same(*this, TEXT("Test content is gone"), Run->Clean, Content());
	});
	return true;
}
#endif

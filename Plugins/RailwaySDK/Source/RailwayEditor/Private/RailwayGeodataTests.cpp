#if WITH_DEV_AUTOMATION_TESTS
// Build 006.4. All data below are synthetic; the real files of a user are only read with -RealRouteData=<folder>.
#include "RailwayGeodataTestTools.h"
#include "Algo/Count.h"
#include "Widgets/Layout/SScrollBox.h"

using namespace RailwayGeodataTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataRootsTest, "Railway.Editor.Geodata.Paths", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataRootsTest::RunTest(const FString&)
{
	FData Data;
	FName Key, Again;
	FString Relative;
	FText Why;
	TestTrue(TEXT("New root"), FRailwayDataRoots::FindOrAdd(Data.Folder, Key, Relative, Why, false) && !Key.IsNone() && Relative.IsEmpty());
	TestTrue(TEXT("A folder below uses the same root"), FRailwayDataRoots::FindOrAdd(Data.Folder / TEXT("heights"), Again, Relative, Why, false) && Again == Key && Relative == TEXT("heights"));
	TestTrue(TEXT("Trailing slash and other case"), FRailwayDataRoots::Find(Data.Folder.ToUpper() + TEXT("/"), Again, Relative) && Again == Key && Relative.IsEmpty());
	TestFalse(TEXT("A similar name is another folder"), FRailwayDataRoots::Find(Data.Folder + TEXT("2"), Again, Relative));
	const TArray<FString> Refused = {TEXT(""), TEXT("F:/"), TEXT("C:\\"), FString(FPlatformMisc::GetEnvironmentVariable(TEXT("USERPROFILE"))), FString(FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR"))), Data.Folder / TEXT("absent")};
	for (const FString& Folder : Refused)
	{
		Why = {};
		TestTrue(TEXT("Refused with a reason: ") + Folder, !FRailwayDataRoots::CanBeRoot(Folder, Why) && !Why.IsEmpty());
	}
	TestTrue(TEXT("Inside"), FRailwayDataRoots::IsReallyInside(Data.Folder, Data.Folder / TEXT("line.kml")));
	TestFalse(TEXT("Outside"), FRailwayDataRoots::IsReallyInside(Data.Folder / TEXT("heights"), Data.Folder / TEXT("line.kml")));
	{ // A junction that leads out of the data folder.
		const FString Outside = Data.Folder + TEXT("_outside"), Link = Data.Folder / TEXT("heights/link");
		FData::Fill(Data.Inputs);
		const FVector2D O = OriginUtm();
		WriteTiff(Outside / TEXT("a.tif"), O.X - 500, O.Y - 500, 200, 200, 5, 25832, true, Plane);
		FString From = Link, To = Outside;
		FPaths::MakePlatformFilename(From);
		FPaths::MakePlatformFilename(To);
		int32 Code = -1;
		FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *FString::Printf(TEXT("/c mklink /J \"%s\" \"%s\""), *From, *To), &Code, nullptr, nullptr);
		if (TestEqual(TEXT("Junction is made"), Code, 0))
		{
			TestFalse(TEXT("A junction leads out"), FRailwayDataRoots::IsReallyInside(Data.Folder, Link / TEXT("a.tif")));
			Data.Inputs.Elevation = {{Key, TEXT("heights"), true}};
			FData::Run(*Data.Session);
			TestTrue(TEXT("Files behind the junction are not used"), Data.Is(TEXT("a.tif"), ERailwayGeoFileState::Invalid) && Data.File(TEXT("a.tif"))->Message.ToString().Contains(TEXT("link")));
			FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *FString::Printf(TEXT("/c rmdir \"%s\""), *From), &Code, nullptr, nullptr); // only the link
		}
		TestTrue(TEXT("The place outside is untouched"), IFileManager::Get().FileExists(*(Outside / TEXT("a.tif"))));
		IFileManager::Get().DeleteDirectory(*Outside, false, true);
	}
	// Entries that a hand-edited draft could contain.
	for (const TCHAR* Bad : {TEXT("../outside"), TEXT("C:/Windows"), TEXT("/heights"), TEXT("\"heights\"")})
	{
		Data.Inputs.Elevation = {{Key, Bad, true}};
		FData::Run(*Data.Session);
		TestTrue(FString(TEXT("Unsafe entry is refused: ")) + Bad, Data.Has(TEXT("Elevation.Gone")) && Data.Session->Check->Files().IsEmpty());
	}
	Data.Inputs.Elevation.Reset();
	Data.Inputs.Reference = {Key, TEXT("../line.kml"), false};
	FData::Run(*Data.Session);
	TestTrue(TEXT("Unsafe reference is refused"), Data.Has(TEXT("Reference.File")));
	Data.Inputs.Reference = {};
	TestTrue(TEXT("Folder"), Data.Session->AddElevationFolder(Data.Folder / TEXT("heights"), Why, false));
	TestFalse(TEXT("The same folder twice"), Data.Session->AddElevationFolder(Data.Folder / TEXT("heights"), Why, false));
	TestTrue(TEXT("A wider folder replaces the narrower"), Data.Session->AddElevationFolder(Data.Folder, Why, false) && Data.Inputs.Elevation.Num() == 1 && Data.Inputs.Elevation[0].Path.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataFilesTest, "Railway.Editor.Geodata.Files", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataFilesTest::RunTest(const FString&)
{
	using enum ERailwayGeoFileState;
	FData Data;
	const auto Before = Content();
	Data.Heights(TEXT("heights/a.tif"), 1500, 1500, 1500, 1500);
	IFileManager::Get().Copy(*(Data.Folder / TEXT("heights/b_copy.tif")), *(Data.Folder / TEXT("heights/a.tif")));
	Data.Heights(TEXT("heights/far.tif"), 21000, 0, -20000, 1000); // west of the corridor
	Data.Text(TEXT("heights/broken.tif"), TEXT("this is no image"));
	Data.Text(TEXT("heights/readme.pdf"), TEXT("text"));
	Data.Text(TEXT("heights/packed.zip"), TEXT("text"));
	Data.Text(TEXT("heights/cloud.laz"), TEXT("text"));
	Data.Text(TEXT("heights/other.gpx"), TEXT("<gpx/>"));
	Data.Text(TEXT("heights/a.meta"), TEXT("Koordinatenreferenzsystem_Lage:   ETRS89_UTM32\r\nKoordinatenreferenzsystem_Hoehe:   DE_DHHN2016_NH\r\nAktualitaet:   2021-04-27\r\nCopyright-Vermerk:   Synthetic\r\n"));
	Data.Text(TEXT("heights/b.meta"), TEXT("Koordinatenreferenzsystem_Lage:   ETRS89_UTM32\r\nKoordinatenreferenzsystem_Hoehe:   DE_DHHN2016_NH\r\nAktualitaet:   2021-03-24\r\nCopyright-Vermerk:   Synthetic\r\n"));
	if (!TestTrue(TEXT("Choose: ") + Data.Error.ToString(), FData::Choose(*Data.Session, Data.Folder, Data.Error))) return false;
	Data.Session->Target = Target();
	FData::Run(*Data.Session);
	const auto& Check = *Data.Session->Check;
	TestTrue(TEXT("Used file"), Data.Is(TEXT("a.tif"), Valid) && Data.File(TEXT("a.tif"))->Tiles > 0);
	TestTrue(TEXT("CRS and heights from the file"), Data.File(TEXT("a.tif"))->Horizontal == TEXT("EPSG:25832") && Data.File(TEXT("a.tif"))->bHorizontalFromFile && Data.File(TEXT("a.tif"))->Vertical == TEXT("EPSG:7837") && Data.File(TEXT("a.tif"))->bVerticalFromFile);
	TestTrue(TEXT("Same content under another name"), Data.Is(TEXT("b_copy.tif"), NotNeeded) && Data.File(TEXT("b_copy.tif"))->Message.ToString().Contains(TEXT("a.tif")));
	TestTrue(TEXT("Outside the corridor"), Data.Is(TEXT("far.tif"), NotNeeded) && Data.File(TEXT("far.tif"))->Tiles == 0);
	TestTrue(TEXT("Extension is no proof"), Data.Is(TEXT("broken.tif"), Invalid) && !Data.File(TEXT("broken.tif"))->Message.IsEmpty() && Data.Has(TEXT("Elevation.Damaged"), ERailwayGeoDiagnosticSeverity::Warning));
	TestTrue(TEXT("Archives and point clouds are named"), Data.Has(TEXT("Elevation.Packed"), ERailwayGeoDiagnosticSeverity::Warning) && Data.Has(TEXT("Elevation.Clouds"), ERailwayGeoDiagnosticSeverity::Info));
	TestTrue(TEXT("Line in the folder"), Check.ReferenceCandidates().Num() == 1 && Check.ReferenceCandidates()[0].Path.EndsWith(TEXT("other.gpx")));
	TestTrue(TEXT("Text of the provider, oldest date"), Check.Hint().Vertical == TEXT("DE_DHHN2016_NH") && Check.Hint().SurveyDate == TEXT("2021-03-24") && FRailwayGeodataSession::CodeOf(Check.Hint().Vertical) == TEXT("7837"));
	const auto* Manifest = Check.Manifest();
	const auto* Used = Manifest ? Manifest->Files.FindByPredicate([](const auto& F) { return F.Entry.RelativePath.EndsWith(TEXT("/a.tif")); }) : nullptr;
	if (TestNotNull(TEXT("Used file in the manifest"), Used))
	{
		const double West = OriginUtm().X - 1500 + 2.5;
		TestEqual(TEXT("Lowest height"), double(Used->MinHeight), double(Plane(West, 0)), 1.e-3);
		TestEqual(TEXT("Highest height"), double(Used->MaxHeight), double(Plane(West + 2995, 0)), 1.e-3);
	}
	TestFalse(TEXT("No error"), Check.Problems().ContainsByPredicate([](const auto& P) { return P.Severity == ERailwayGeoDiagnosticSeverity::Error; }));
	const int32 Decoded = Check.FilesDecoded();
	TestTrue(TEXT("Files were read"), Decoded > 0);
	FData::Run(*Data.Session);
	TestEqual(TEXT("A second check decodes only the damaged file"), Check.FilesDecoded(), Check.Files().FilterByPredicate([](const auto& F) { return F.State == Invalid; }).Num());

	// Systems: missing, entered, contradictory.
	IFileManager::Get().DeleteDirectory(*(Data.Folder / TEXT("heights")), false, true);
	Data.Heights(TEXT("heights/silent.tif"), 1500, 1500, 1500, 1500, false);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Unknown height system is never assumed"), Data.Has(TEXT("Elevation.HeightSystem")) && Data.Is(TEXT("silent.tif"), Invalid) && Data.File(TEXT("silent.tif"))->Vertical.IsEmpty() && !Data.File(TEXT("silent.tif"))->Fix.IsEmpty());
	Railway::Geo::MakeCrsReference(TEXT("7837"), Data.Inputs.VerticalCrs);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Entered height system"), Data.Is(TEXT("silent.tif"), Valid) && Data.File(TEXT("silent.tif"))->Vertical == TEXT("EPSG:7837") && !Data.File(TEXT("silent.tif"))->bVerticalFromFile);
	Railway::Geo::MakeCrsReference(TEXT("25833"), Data.Inputs.HorizontalCrs);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Contradiction is an error"), Data.Has(TEXT("Elevation.Conflict")) && Data.File(TEXT("silent.tif"))->Message.ToString().Contains(TEXT("25833")));
	Data.Inputs.HorizontalCrs = {};

	// ASC never states a system.
	IFileManager::Get().DeleteDirectory(*(Data.Folder / TEXT("heights")), false, true);
	FString Asc = FString::Printf(TEXT("ncols 60\nnrows 60\nxllcorner %.3f\nyllcorner %.3f\ncellsize 50\nNODATA_value -9999\n"), OriginUtm().X - 1500, OriginUtm().Y - 1500);
	for (int32 I = 0; I < 60; ++I) { for (int32 K = 0; K < 60; ++K) Asc += TEXT("250 "); Asc += TEXT("\n"); }
	Data.Text(TEXT("heights/grid.asc"), Asc);
	FData::Run(*Data.Session);
	TestTrue(TEXT("ASC without a system"), Data.Has(TEXT("Elevation.Crs")));
	Railway::Geo::MakeCrsReference(TEXT("25832"), Data.Inputs.HorizontalCrs);
	FData::Run(*Data.Session);
	TestTrue(TEXT("ASC with entered systems"), Data.Is(TEXT("grid.asc"), Valid) && Data.File(TEXT("grid.asc"))->Horizontal == TEXT("EPSG:25832") && !Data.File(TEXT("grid.asc"))->bHorizontalFromFile);

	// Single files that do not fit.
	Data.Text(TEXT("cloud.las"), TEXT("LASF"));
	TestTrue(TEXT("Add a point cloud"), Data.Session->AddElevationFiles({Data.Folder / TEXT("cloud.las")}, Data.Error, false));
	FData::Run(*Data.Session);
	TestTrue(TEXT("LiDAR is explained"), Data.Has(TEXT("Elevation.Type")) && Data.File(TEXT("cloud.las"))->Message.ToString().Contains(TEXT("LiDAR")));

	// Stop.
	Data.Session->CheckNow();
	Data.Session->Check->Step();
	Data.Session->Cancel();
	TestTrue(TEXT("Cancelled"), Check.WasCancelled() && !Check.IsDone() && !Check.Manifest() && !Data.Session->IsCurrent() && Data.Session->Problems().ContainsByPredicate([](const auto& P) { return P.Code == TEXT("Geodata.NotChecked"); }));
	Same(*this, TEXT("Checks create no content"), Before, Content());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataLinesTest, "Railway.Editor.Geodata.Lines", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataLinesTest::RunTest(const FString&)
{
	FData Data;
	Data.Session->Target = Target();
	TestTrue(TEXT("Choose"), Data.Session->ChooseReference(Data.Folder / TEXT("line.kml"), Data.Error, false));
	FData::Run(*Data.Session);
	TestTrue(TEXT("WGS 84 needs a consent"), Data.Has(TEXT("Reference.Approximation")));
	FData::Fill(Data.Inputs);
	FData::Run(*Data.Session);
	const auto& Check = *Data.Session->Check;
	TestFalse(TEXT("Accepted"), Data.Has(TEXT("Reference.Approximation")));
	TestTrue(TEXT("KML is WGS 84"), Data.File(TEXT("line.kml"))->Horizontal == TEXT("EPSG:4326"));
	if (TestEqual(TEXT("One line"), Check.Lines().Num(), 1))
	{
		TestEqual(TEXT("Length on the ellipsoid"), Check.Lines()[0].LengthMeters, CourseLength(), .05);
		TestEqual(TEXT("Points"), Check.Lines()[0].Points, 2);
		TestEqual(TEXT("Extent"), Check.Lines()[0].LonLat.Max.X, 11.154, 1.e-9);
		TestEqual(TEXT("The single line is chosen"), Data.Inputs.FeatureIds.Num(), 1);
	}
	TestTrue(TEXT("The result still belongs to the inputs"), Data.Session->IsCurrent());
	TestTrue(TEXT("Plan without heights"), Check.Manifest() && Check.Coverage().Unknown == Check.Coverage().Tiles() && Check.Coverage().Tiles() > 0);

	Data.Text(TEXT("two.kml"), Kml({{TEXT("one"), Course}, {TEXT("two"), TArray<FVector2D>{{11.14, 51.74}, {11.15, 51.74}}}}));
	TestTrue(TEXT("Another file"), Data.Session->ChooseReference(Data.Folder / TEXT("two.kml"), Data.Error, false) && Data.Inputs.FeatureIds.IsEmpty() && Data.Inputs.ReferenceProvenance.Provider.IsEmpty());
	FData::Fill(Data.Inputs);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Several lines are a question"), Data.Has(TEXT("Reference.Choose")) && Check.Lines().Num() == 2 && Data.Inputs.FeatureIds.IsEmpty() && !Check.Manifest());
	if (Check.Lines().Num() == 2) Data.Inputs.FeatureIds = {Check.Lines()[1].Id};
	FData::Run(*Data.Session);
	TestTrue(TEXT("Chosen line"), Check.Manifest() && Check.Manifest()->Corridor.FeatureIds == Data.Inputs.FeatureIds);

	const auto Refused = [&](const TCHAR* Name, const FString& Text, FName Code)
	{
		Data.Text(Name, Text);
		Data.Session->ChooseReference(Data.Folder / Name, Data.Error, false);
		FData::Run(*Data.Session);
		TestTrue(FString::Printf(TEXT("%s is refused with %s"), Name, *Code.ToString()), Data.Has(Code) && Data.Is(Name, ERailwayGeoFileState::Invalid) && !Check.Manifest());
	};
	Refused(TEXT("damaged.kml"), TEXT("<kml><Document><Placemark>"), TEXT("Reference.Unreadable"));
	Refused(TEXT("points.kml"), TEXT("<?xml version=\"1.0\"?><kml xmlns=\"http://www.opengis.net/kml/2.2\"><Placemark><name>p</name><Point><coordinates>11.15,51.73</coordinates></Point></Placemark></kml>"), TEXT("Reference.NoLine"));
	Refused(TEXT("line.shp"), TEXT("x"), TEXT("Reference.Type"));
	Refused(TEXT("table.csv"), TEXT("lon,lat,line\n11.145,51.73,a\n11.154,51.73,a\n"), TEXT("Reference.Crs"));
	auto& Csv = Data.Inputs.ReferenceSettings;
	Railway::Geo::MakeCrsReference(TEXT("4326"), Csv.HorizontalCrs);
	FData::Run(*Data.Session);
	TestTrue(TEXT("CSV without columns"), Data.Has(TEXT("Reference.Csv")));
	Csv.CsvXColumn = TEXT("lon"); Csv.CsvYColumn = TEXT("lat"); Csv.CsvIdColumn = TEXT("line"); Csv.CsvDelimiter = TEXT(","); Csv.bCsvLinesById = true;
	Csv.bAcceptWgs84Etrs89Approximation = true;
	FData::Run(*Data.Session);
	TestTrue(TEXT("CSV with columns and system"), Check.Lines().Num() == 1 && Check.Manifest());

	// Provenance names each field.
	FRailwayGeodataInputs Empty;
	Empty.Reference = Data.Inputs.Reference;
	Empty.ReferenceProvenance.DownloadDate = TEXT("26.12.2026");
	const auto Problems = FRailwayGeodataImport::CheckInputs(Empty);
	for (const TCHAR* Field : {TEXT("Provider"), TEXT("ProductName"), TEXT("LicenseId"), TEXT("Attribution"), TEXT("LicenseReviewedBy"), TEXT("AcquisitionDate"), TEXT("DownloadDate"), TEXT("LicenseReviewDate")})
		TestTrue(FString(TEXT("Named: ")) + Field, Problems.ContainsByPredicate([Field](const auto& P) { return P.Field == Field && !P.Fix.IsEmpty(); }));
	for (const bool bReference : {true, false})
		for (const auto& Preset : FRailwayGeodataImport::Presets(bReference))
			TestTrue(TEXT("A preset leaves dates and reviewer to the user"), Preset.Values.DownloadDate.IsEmpty() && Preset.Values.AcquisitionDate.IsEmpty() && Preset.Values.LicenseReviewedBy.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataCoverageTest, "Railway.Editor.Geodata.Coverage", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataCoverageTest::RunTest(const FString&)
{
	FData Data;
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500);
	Data.Session->Target = Target();
	if (!TestTrue(TEXT("Choose"), FData::Choose(*Data.Session, Data.Folder, Data.Error))) return false;
	FData::Run(*Data.Session);
	const auto& C = Data.Session->Check->Coverage();
	TestTrue(TEXT("Complete"), C.Tiles() > 0 && C.Full == C.Tiles() && C.ValidShare == 1 && C.CoveredHalfWidthMeters == 300);
	TestTrue(TEXT("Needed area contains the origin"), C.Crs == TEXT("EPSG:25832") && C.Needed.IsInside(OriginUtm()));
	const int32 Tiles = C.Tiles();

	// The data end 200 m north of the line. The meridian convergence of 1.69 degrees turns the edge by up to 10 m over the line.
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Partly"), C.Tiles() == Tiles && C.Partial + C.Missing > 0 && C.ValidShare < 1 && Data.Has(TEXT("Corridor.Gaps"), ERailwayGeoDiagnosticSeverity::Warning));
	TestTrue(FString::Printf(TEXT("Covered width %.0f m"), C.CoveredHalfWidthMeters), C.CoveredHalfWidthMeters >= 160 && C.CoveredHalfWidthMeters <= 200);

	// A hole of NoData 100 m beside the line stays a hole.
	const FVector2D Hole = OriginUtm() + FVector2D(0, 130);
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500, true, 25832, [&](double E, double N) { return FVector2D::Distance({E, N}, Hole) < 30 ? -9999.f : Plane(E, N); });
	FData::Run(*Data.Session);
	TestTrue(TEXT("NoData is not filled"), C.Partial > 0 && C.ValidShare < 1 && C.ValidShare > .99 && Data.Is(TEXT("a.tif"), ERailwayGeoFileState::Partial));
	TestTrue(FString::Printf(TEXT("Width up to the hole %.0f m"), C.CoveredHalfWidthMeters), C.CoveredHalfWidthMeters >= 70 && C.CoveredHalfWidthMeters <= 100);

	// One missing height between the points of the 10 m raster of the measurement: it spoils the samples from 3 to 7 m beside the origin.
	const FVector2D O = OriginUtm(), Small = O + FVector2D(5, 5);
	WriteTiff(Data.Folder / TEXT("heights/a.tif"), O.X - 2500, O.Y - 2500, 2500, 2500, 2, 25832, true, [&](double E, double N) { return FMath::Abs(E - Small.X) < 1 && FMath::Abs(N - Small.Y) < 1 ? -9999.f : Plane(E, N); });
	FData::Run(*Data.Session);
	TestTrue(TEXT("A small hole on the line is found"), C.Partial == 1 && C.ValidShare < 1 && C.ValidShare > .9999 && C.CoveredHalfWidthMeters == 0);

	// A route in WGS 84 with heights in ETRS89.
	auto Wgs = Target();
	auto* Geo = DuplicateObject<URailwayGeoDefinition>(Wgs.Geo.Get(), GetTransientPackage());
	Railway::Geo::MakeCrsReference(TEXT("4326"), Geo->GeographicCrs);
	Wgs.Geo.Reset(Geo);
	Data.Session->Target = Wgs;
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500);
	FData::Run(*Data.Session);
	TestTrue(TEXT("The approximation needs a consent"), Data.Has(TEXT("Elevation.Approximation")) && C.Full == 0);
	Data.Inputs.bAcceptWgs84Etrs89Approximation = true;
	FData::Run(*Data.Session);
	TestTrue(TEXT("Accepted"), C.Tiles() > 0 && C.Full == C.Tiles());
	TestTrue(TEXT("The consent is in the manifest"), Data.Session->Check->Manifest()->SourceSets.Num() == 1 && Data.Session->Check->Manifest()->SourceSets[0].bAcceptWgs84Etrs89Approximation);
	Data.Inputs.bAcceptWgs84Etrs89Approximation = false;
	FData::Run(*Data.Session);
	TestTrue(TEXT("Without the consent the earlier result does not count"), Data.Has(TEXT("Elevation.Approximation")) && C.Full == 0 && C.CoveredHalfWidthMeters == 0);
	Data.Inputs.bAcceptWgs84Etrs89Approximation = true;
	Data.Session->Target = Target();

	// Other place.
	Data.Heights(TEXT("heights/a.tif"), 21000, 0, -20000, 1000);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Elsewhere"), Data.Has(TEXT("Corridor.Elsewhere")) && C.Missing == C.Tiles() && C.CoveredHalfWidthMeters == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataCreateTest, "Railway.Editor.Geodata.Create", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataCreateTest::RunTest(const FString&)
{
	FScope Scope;
	FData Data;
	const auto Before = Content();
	AddExpectedMessage(TEXT("Route creation stopped"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, -1);
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200);
	FText Error;
	const auto Make = [&](FRailwayRouteDraft& Draft)
	{
		const auto Session = MakeShared<FRailwayGeodataSession>(Draft.Geodata);
		Draft.CorridorMeters = TEXT("300");
		TestTrue(TEXT("Choose"), FData::Choose(*Session, Data.Folder, Error));
		RailwayWizard::SyncGeodata(Draft);
		Session->Target = RailwayWizard::GeodataTarget(Draft);
		FData::Run(*Session);
		TestTrue(TEXT("Current"), Session->IsCurrent());
		return FRailwayRouteCreation::Start(Draft, Error, &*Session->Check);
	};
	for (const bool bRemoved : {false, true}) // a line without heights is allowed; also when heights were chosen and removed again
	{
		if (bRemoved) Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500);
		auto Draft = Gernrode();
		Draft.CorridorMeters = TEXT("300");
		const auto Session = MakeShared<FRailwayGeodataSession>(Draft.Geodata);
		if (bRemoved)
		{
			TestTrue(TEXT("Line and heights"), FData::Choose(*Session, Data.Folder, Error));
			RailwayWizard::SyncGeodata(Draft);
			Session->Target = RailwayWizard::GeodataTarget(Draft);
			FData::Run(*Session);
			TestTrue(TEXT("Heights are complete"), Session->Check->Coverage().Full > 0 && Session->Check->Coverage().Full == Session->Check->Coverage().Tiles());
			Draft.Geodata.Elevation.Reset();
		}
		else TestTrue(TEXT("Line only"), Session->ChooseReference(Data.Folder / TEXT("line.kml"), Error, false));
		FData::Fill(Draft.Geodata);
		RailwayWizard::SyncGeodata(Draft);
		Session->Target = RailwayWizard::GeodataTarget(Draft);
		FData::Run(*Session);
		TestTrue(TEXT("No heights are claimed"), Session->Check->Coverage().Tiles() > 0 && Session->Check->Coverage().Unknown == Session->Check->Coverage().Tiles() && Session->Check->Coverage().ValidShare == 0 && Session->Check->Coverage().CoveredHalfWidthMeters == 0);
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error, &*Session->Check);
		if (!TestTrue(TEXT("Line only is created: ") + Error.ToString(), Creation && RunAll(*Creation, Error))) return false;
		URailwayEditorSubsystem::Get()->OpenRoute(Creation->LoadRoute(), Error);
		TestFalse(TEXT("Line only is not out of date"), URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([](const auto& I) { return I.Code == TEXT("Geodata.OutOfDate"); }));
		const auto Manifests = FRailwayGeodataImport::FindManifests(FName(Draft.RouteId));
		TestTrue(TEXT("The saved manifest claims no heights"), Manifests.Num() == 1 && Manifests[0]->Files.IsEmpty() && !Manifests[0]->Tiles.ContainsByPredicate([](const auto& Tile) { return Tile.Coverage != ERailwayTileCoverage::Unknown; }));
		FRailwayCorridorRequest Request;
		FText Why;
		TestFalse(TEXT("Not ready for the terrain"), FRailwayGeodataImport::MakeCorridorRequest(*Creation->LoadRoute(), GEditor->GetEditorWorldContext().World(), Request, Why));
		{ // state after a crash between the saves of a later import
			auto* Terrain = Creation->LoadRoute()->Terrain.LoadSynchronous();
			const FName Line = Terrain->Corridor.CentrelineSource;
			const auto Mismatch = [] { return URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([](const auto& I) { return I.Code == TEXT("Geodata.LineMismatch"); }); };
			TestFalse(TEXT("Line matches"), Mismatch());
			Terrain->Corridor.CentrelineSource = NAME_None;
			URailwayEditorSubsystem::Get()->OpenRoute(Creation->LoadRoute(), Why);
			TestTrue(TEXT("The missing line is reported"), Mismatch());
			Terrain->Corridor.CentrelineSource = Line;
		}
		URailwayEditorSubsystem::Get()->CloseRoute();
		if (!UndoAll(*this, *Creation) || !Same(*this, TEXT("Undo of line only"), Before, Content())) return false;
	}
	// 0: straight; 1/2: fault before/after the step, then continue; 3: fault after, then undo; 4: files changed; 5: crash in the middle, new process;
	// 6: files changed while stopped after the check; 7: stopped in the middle, then undo.
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200);
	for (int32 Case = 0; Case < 8; ++Case)
	{
		const FString Name = FString::Printf(TEXT("Case %d: "), Case);
		auto Draft = Gernrode();
		TestTrue(Name + TEXT("Nothing blocks"), Make(Draft).IsValid());
		RailwayDrafts::Delete(Draft.Id);
		IFileManager::Get().Delete(*RailwayDrafts::JournalFile(Draft.Id));
		Draft = Gernrode();
		auto Creation = Make(Draft);
		if (!TestTrue(Name + TEXT("Start ") + Error.ToString(), Creation.IsValid())) return false;
		FString Journal;
		FFileHelper::LoadFileToString(Journal, *RailwayDrafts::JournalFile(Draft.Id));
		TestFalse(Name + TEXT("No local path in the journal"), Journal.Contains(TEXT(":/")) && Journal.Contains(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir())));
		if (Case >= 1 && Case <= 3)
		{
			FRailwayRouteCreation::Fault = [Case](ERailwayCreationStep At, bool bAfter) { return At == ERailwayCreationStep::Geodata && bAfter == (Case >= 2); };
			TestFalse(Name + TEXT("Stops"), RunAll(*Creation, Error));
			FRailwayRouteCreation::Fault = nullptr;
			Creation.Reset();
			Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
		}
		if (Case == 4)
		{
			Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 500);
			TestFalse(Name + TEXT("Changed files are not imported"), RunAll(*Creation, Error));
			TestTrue(Name + TEXT("Reason ") + Error.ToString(), Error.ToString().Contains(TEXT("changed since")));
			Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200);
		}
		if (Case == 5)
		{
			while (Creation->Detail().IsEmpty()) if (!TestTrue(Name + TEXT("Runs ") + Error.ToString(), Creation->Run(Error) && !Creation->IsFinished())) return false;
			Creation->Run(Error);
			Creation.Reset();
			Creation = FRailwayRouteCreation::Resume(Draft.Id, Error);
		}
		if (Case == 6)
		{
			const FString Line = Data.Folder / TEXT("line.kml"), Heights = Data.Folder / TEXT("heights/a.tif");
			FString Old;
			FFileHelper::LoadFileToString(Old, *Line);
			while (Creation->Fraction() < .5) if (!TestTrue(Name + TEXT("Checks ") + Error.ToString(), Creation->Run(Error) && !Creation->IsFinished())) return false;
			FFileHelper::SaveStringToFile(Old + TEXT("\n<!-- exported again -->"), *Line);
			TestFalse(Name + TEXT("A changed line is not imported"), RunAll(*Creation, Error));
			TestTrue(Name + TEXT("Reason ") + Error.ToString(), Error.ToString().Contains(TEXT("changed since")));
			FFileHelper::SaveStringToFile(Old, *Line);
			while (Creation->Fraction() < .5) if (!TestTrue(Name + TEXT("Checks again ") + Error.ToString(), Creation->Run(Error) && !Creation->IsFinished())) return false;
			TestTrue(Name + TEXT("Line is imported ") + Error.ToString(), Creation->Run(Error) && !Creation->IsFinished());
			IFileManager::Get().Delete(*Heights);
			TestFalse(Name + TEXT("Missing heights stop the import"), RunAll(*Creation, Error));
			TestFalse(Name + TEXT("With a reason"), Error.IsEmpty());
			Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200);
		}
		if (Case == 7)
			while (Creation->Fraction() < .5) if (!TestTrue(Name + TEXT("Runs ") + Error.ToString(), Creation->Run(Error) && !Creation->IsFinished())) return false;
		if (!TestTrue(Name + TEXT("Resume"), Creation.IsValid())) return false;
		if (Case != 3 && Case != 7)
		{
			if (!TestTrue(Name + TEXT("Runs ") + Error.ToString(), RunAll(*Creation, Error))) return false;
			CheckLinks(*this, *Creation->LoadRoute(), 300);
			auto* Workspace = URailwayEditorSubsystem::Get();
			FText Why;
			Workspace->OpenRoute(Creation->LoadRoute(), Why);
			TestFalse(Name + TEXT("Route check"), Workspace->Issues().ContainsByPredicate([](const auto& I) { return I.Severity == ERailwayIssueSeverity::Error; }));
			TestTrue(Name + TEXT("Gaps are shown"), Workspace->Issues().ContainsByPredicate([](const auto& I) { return I.Code == TEXT("Geodata.Gaps"); }));
			Workspace->CloseRoute();
		}
		const FString Cache = FRailwayTerrainCorridorService::CacheFolder(FName(Draft.RouteId));
		if (!UndoAll(*this, *Creation) || !Same(*this, Name + TEXT("Undo"), Before, Content())) return false;
		for (const TCHAR* Part : {TEXT("_Geo"), TEXT("_Reference"), TEXT("")}) TestNull(Name + TEXT("The name is free again ") + Part, FindPackage(nullptr, *(Draft.Folder / Draft.RouteId + Part)));
		TestFalse(Name + TEXT("No cache is left"), IFileManager::Get().DirectoryExists(*Cache));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataLaterTest, "Railway.Editor.Geodata.LaterImport", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataLaterTest::RunTest(const FString&)
{
	FScope Scope;
	FData Data;
	const auto Clean = Content();
	const auto Draft = Gernrode();
	FText Error;
	const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
	if (!TestTrue(TEXT("Route without geodata: ") + Error.ToString(), Creation && RunAll(*Creation, Error))) return false;
	auto* Route = Creation->LoadRoute();
	auto* Terrain = Route->Terrain.LoadSynchronous();
	const FString GeoHash = HashOf(*Route->Geo.LoadSynchronous()), RouteHash = HashOf(*Route);
	FRailwayCorridorRequest Request;
	TestFalse(TEXT("Nothing to generate yet"), FRailwayGeodataImport::MakeCorridorRequest(*Route, GEditor->GetEditorWorldContext().World(), Request, Error));
	TestFalse(TEXT("With a reason"), Error.IsEmpty());

	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200);
	const auto Check = [&]
	{
		const auto All = FRailwayGeodataImport::FindManifests(Route->DefinitionId);
		Data.Session->Target = {TStrongObjectPtr<const URailwayGeoDefinition>(Route->Geo.LoadSynchronous()), Route->DefinitionId, TStrongObjectPtr<const URailwayTerrainCorridorAsset>(All.Num() ? All[0] : nullptr)};
		FData::Run(*Data.Session);
	};
	const auto Import = [&](TFunction<void(FRailwayGeodataUpdate&)> During = {})
	{
		const auto Update = FRailwayGeodataUpdate::Start(*Route, Data.Inputs, *Data.Session->Check, Error);
		if (!Update) return false;
		if (During) During(*Update);
		while (Update->Step()) {}
		Error = Update->Error();
		return Update->Succeeded();
	};
	TestTrue(TEXT("Choose"), FData::Choose(*Data.Session, Data.Folder, Error));
	TestFalse(TEXT("Not without a check"), Import());
	Check();
	auto Before = Content();
	for (const TCHAR* Stage : {TEXT("Reference"), TEXT("Manifest"), TEXT("Terrain")})
	{
		FRailwayGeodataUpdate::Fault = [Stage](FName At) { return At == Stage; };
		TestFalse(FString(TEXT("Fails at ")) + Stage, Import());
		FRailwayGeodataUpdate::Fault = nullptr;
		if (!Same(*this, FString(TEXT("Rolled back from ")) + Stage, Before, Content())) return false;
		TestTrue(TEXT("In memory too"), Terrain->Corridor.CentrelineSource.IsNone() && !Terrain->GetPackage()->IsDirty() && FRailwayGeodataImport::FindManifests(Route->DefinitionId).IsEmpty());
	}
	TestFalse(TEXT("Cancelled"), Import([](auto& Update) { Update.Step(); Update.Step(); Update.Cancel(); }));
	Same(*this, TEXT("Cancel leaves the route"), Before, Content());
	const FString File = RailwayWizard::PackageFile(Terrain->GetPackage()->GetName(), false);
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*File, true);
	TestFalse(TEXT("Write-protected"), Import());
	TestTrue(TEXT("Reason ") + Error.ToString(), Error.ToString().Contains(TEXT("write-protected")));
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*File, false);
	Terrain->MarkPackageDirty();
	TestFalse(TEXT("Unsaved changes"), Import());
	Terrain->GetPackage()->SetDirtyFlag(false);
	Same(*this, TEXT("Refusals change nothing"), Before, Content());

	// The user edits the terrain settings while the import runs: the edit stays.
	const FText Name = Terrain->DisplayName;
	for (const bool bCancel : {true, false})
	{
		TestFalse(TEXT("Edited meanwhile"), Import([&](auto& Update) { Update.Step(); Terrain->DisplayName = INVTEXT("Edited"); Terrain->MarkPackageDirty(); if (bCancel) Update.Cancel(); }));
		TestTrue(TEXT("The edit is kept"), Terrain->DisplayName.EqualTo(INVTEXT("Edited")) && Terrain->GetPackage()->IsDirty());
		Terrain->DisplayName = Name;
		Terrain->GetPackage()->SetDirtyFlag(false);
	}
	Same(*this, TEXT("Edited meanwhile"), Before, Content());
	// The line is exported again after the check.
	auto Moved = Course;
	Moved[1].X += .001;
	Data.Text(TEXT("line.kml"), Kml({{TEXT("course"), Moved}}));
	TestFalse(TEXT("A changed line is not imported"), Import());
	TestTrue(TEXT("Reason ") + Error.ToString(), Error.ToString().Contains(TEXT("changed since")));
	Data.Text(TEXT("line.kml"), Kml({{TEXT("course"), Course}}));
	Same(*this, TEXT("Changed line"), Before, Content());

	Check(); // after failures the import works again
	if (!TestTrue(TEXT("Import: ") + Error.ToString(), Import())) return false;
	CheckLinks(*this, *Route, 300);
	TestTrue(TEXT("Origin and route asset are untouched"), HashOf(*Route->Geo.LoadSynchronous()) == GeoHash && HashOf(*Route) == RouteHash && Route->Geo->bOriginLocked);
	auto* Workspace = URailwayEditorSubsystem::Get();
	Workspace->OpenRoute(Route, Error);
	TestTrue(TEXT("Gap in the route check"), Workspace->Issues().ContainsByPredicate([](const auto& I) { return I.Code == TEXT("Geodata.Gaps"); }));
	TFunction<bool(const FRailwayOutlineNode&)> Listed = [&Listed](const FRailwayOutlineNode& Node) { return Node.Item.Kind == RailwaySelection::Corridor || Node.Children.ContainsByPredicate([&](const auto& Child) { return Listed(*Child); }); };
	TestTrue(TEXT("Row in the outliner"), Workspace->Outline() && Listed(*Workspace->Outline()));
	Workspace->CloseRoute();

	// More files later: the line stays, the sources grow, the coverage becomes complete.
	const FString OldLine = ManifestOf(Route->DefinitionId)->Corridor.Reference.ToString();
	const int32 OldFull = Algo::CountIf(ManifestOf(Route->DefinitionId)->Tiles, [](const auto& T) { return T.Coverage == ERailwayTileCoverage::Full; });
	Data.Heights(TEXT("more/b.tif"), 2500, -200, 2500, 2500);
	Data.Inputs.Reference = {};
	Data.Inputs.Elevation.Reset();
	TestTrue(TEXT("Add"), Data.Session->AddElevationFolder(Data.Folder / TEXT("more"), Error, false));
	Check();
	Before = Content();
	FRailwayGeodataUpdate::Fault = [](FName At) { return At == TEXT("Terrain"); };
	TestFalse(TEXT("Fails over an existing manifest"), Import());
	FRailwayGeodataUpdate::Fault = nullptr;
	Same(*this, TEXT("The older manifest is back"), Before, Content());
	Check();
	if (!TestTrue(TEXT("Second import: ") + Error.ToString(), Import())) return false;
	auto* Manifest = ManifestOf(Route->DefinitionId);
	const int32 Full = Manifest ? Algo::CountIf(Manifest->Tiles, [](const auto& T) { return T.Coverage == ERailwayTileCoverage::Full; }) : 0;
	TestTrue(TEXT("Line and first source stay"), Manifest && Manifest->Corridor.Reference.ToString() == OldLine && Manifest->SourceSets.Num() == 2);
	TestTrue(FString::Printf(TEXT("Coverage grows from %d to %d of %d"), OldFull, Full, Manifest ? Manifest->Tiles.Num() : 0), Full > OldFull && Full == Manifest->Tiles.Num());
	CheckLinks(*this, *Route, 300);
	TestTrue(TEXT("Origin is still untouched"), HashOf(*Route->Geo.LoadSynchronous()) == GeoHash);

	// Files that disappear between check and import.
	Data.Inputs.Elevation.Reset();
	Data.Heights(TEXT("third/c.tif"), 2500, -200, 2500, 2400);
	TestTrue(TEXT("Third"), Data.Session->AddElevationFolder(Data.Folder / TEXT("third"), Error, false));
	Check();
	IFileManager::Get().Delete(*(Data.Folder / TEXT("third/c.tif")));
	Before = Content();
	TestFalse(TEXT("A missing file stops the import"), Import());
	Same(*this, TEXT("Nothing changed"), Before, Content());
	IFileManager::Get().DeleteDirectory(*FRailwayTerrainCorridorService::CacheFolder(Route->DefinitionId), false, true);
	Purge(Clean, Draft);
	Same(*this, TEXT("All test content is gone"), Clean, Content());
	return true;
}

// ---------------------------------------------------------------- windows

namespace RailwayGeodataTest
{
/** The complete way of a user: wizard with geodata, workspace, later import. Used with synthetic and with real files. */
struct FTour
{
	FWindowRun Run;
	FString Line, Heights;
	TUniquePtr<FData> Data;
	bool bReal = false;
	double Started = 0, Longest = 0, Last = 0;
};

bool Tour(FAutomationTestBase& Test, const TSharedRef<FTour>& Run)
{
	auto* T = &Test;
	const FUser User{Test};
	FUser Later{Test};
	Later.Root = []() -> TSharedPtr<SWidget> { return SRailwayGeodataWindow::Current(); };
	using EPhase = SRailwayRouteWizard::EPhase;
	// The first error ends the tour; only the last step, which cleans up, always runs.
	const auto Step = [T, Run](TFunction<void()> Do, float Pause = .3f, bool bAlways = false)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([T, Run, Do, bAlways] { if (bAlways || !T->HasAnyErrors()) Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause));
	};
	/** Also records the longest time between two frames, as a measure for a blocked editor. */
	const auto Until = [T, Run](const TCHAR* What, TFunction<bool()> Ready)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run] { Run->Started = Run->Last = FPlatformTime::Seconds(); Run->Longest = 0; return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([T, Run, What, Ready]
		{
			if (T->HasAnyErrors()) return true;
			const double Now = FPlatformTime::Seconds();
			Run->Longest = FMath::Max(Run->Longest, Now - Run->Last);
			Run->Last = Now;
			const bool bReady = Ready();
			if (!bReady && Now - Run->Started < 40) return false;
			T->TestTrue(What, bReady);
			T->AddInfo(FString::Printf(TEXT("%s: %.1f s, longest frame %.2f s, memory %.0f MB (peak %.0f MB)"), What, Now - Run->Started, Run->Longest, FPlatformMemory::GetStats().UsedPhysical / 1048576., FPlatformMemory::GetStats().PeakUsedPhysical / 1048576.));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(.4f));
	};
	const auto Session = [] { return SRailwayRouteWizard::Current()->GetGeodata(); };
	const auto Go = [User](ERailwayWizardPage Page) { User.Click(FName(TEXT("Wizard.Page"), int32(Page) + 1)); };
	const auto Provenance = [Run](const FUser& Input, const FString& Prefix)
	{
		if (!Run->bReal) { Input.Type(FName(Prefix + TEXT("Provider")), TEXT("RailwaySDK test")); Input.Type(FName(Prefix + TEXT("ProductName")), TEXT("Synthetic data")); Input.Type(FName(Prefix + TEXT("LicenseId")), TEXT("Own work")); Input.Type(FName(Prefix + TEXT("Attribution")), TEXT("Synthetic")); }
		if (!Run->bReal || Prefix == TEXT("Reference.")) Input.Type(FName(Prefix + TEXT("AcquisitionDate")), TEXT("2026"));
		if (Run->bReal && Prefix == TEXT("Reference.")) Input.Type(TEXT("Reference.Attribution"), TEXT("Synthetic test line"));
		Input.Type(FName(Prefix + TEXT("DownloadDate")), TEXT("2026-12-23"));
		Input.Type(FName(Prefix + TEXT("LicenseReviewedBy")), TEXT("Automated test"));
		Input.Type(FName(Prefix + TEXT("LicenseReviewDate")), TEXT("2026-12-23"));
	};
	const FString Suffix = FGuid::NewGuid().ToString().Left(4);

	Step([] { SRailwayRouteWizard::Open(); });
	Step([User, Suffix] { User.Type(TEXT("Name"), TEXT("Geodata Tour ") + Suffix); User.Click(FName(TEXT("Gauge"), 3)); });
	Step([Go] { Go(Origin); });
	Step([User, Run]
	{
		User.Type(TEXT("Latitude"), Run->bReal ? TEXT("51.725000") : TEXT("51.730031"));
		User.Type(TEXT("Longitude"), Run->bReal ? TEXT("11.135000") : TEXT("11.149353"));
		User.Type(TEXT("Height"), Run->bReal ? TEXT("200") : TEXT("204"));
		User.Type(TEXT("Heading"), TEXT("0"));
		User.Click(FName(TEXT("HeightSource"), 3));
	});
	Step([Go] { Go(Reference); });
	Step([T, User, Run, Session]
	{
		User.Shot(TEXT("20_Reference_Empty"));
		FText Error;
		T->TestTrue(TEXT("Reference: ") + Error.ToString(), Session()->ChooseReference(Run->Line, Error, false)); // the native dialog cannot be driven
	});
	Until(TEXT("Reference is checked"), [Session] { return !Session()->IsBusy() && Session()->IsCurrent(); });
	Step([T, User, Session]
	{
		T->TestTrue(TEXT("The approximation is asked for"), Session()->Problems().ContainsByPredicate([](const auto& P) { return P.Code == TEXT("Reference.Approximation"); }));
		User.Shot(TEXT("21_Reference_Question"));
		User.Reveal(TEXT("Geodata.Approximation"));
	});
	Step([User] { User.Click(TEXT("Geodata.Approximation")); });
	Until(TEXT("Reference is accepted"), [Session] { return !Session()->IsBusy() && Session()->IsCurrent(); });
	Step([User, Run] { if (Run->bReal) User.Reveal(FName(TEXT("Reference.Preset"), 1)); });
	Step([User, Run] { if (Run->bReal) User.Click(FName(TEXT("Reference.Preset"), 1)); });
	Step([User, Provenance] { Provenance(User, TEXT("Reference.")); });
	Step([T, User, Session]
	{
		T->TestTrue(TEXT("Line is chosen by itself"), Session()->Inputs.FeatureIds.Num() == 1 && Session()->Check->Lines().Num() == 1);
		T->TestFalse(TEXT("Reference page has no error"), Session()->Problems().ContainsByPredicate([](const auto& P) { return P.bReference && P.Severity == ERailwayGeoDiagnosticSeverity::Error; }));
		User.Shot(TEXT("22_Reference_Ready"));
	});
	Step([Go] { Go(Elevation); });
	Step([T, User, Run, Session]
	{
		if (!Run->bReal) User.Type(TEXT("CorridorMeters"), TEXT("300"));
		User.Shot(TEXT("23_Elevation_Empty"));
		FText Error;
		T->TestTrue(TEXT("Folder: ") + Error.ToString(), Session()->AddElevationFolder(Run->Heights, Error, false));
	});
	Until(TEXT("Files are recognised"), [Session] { return !Session()->IsBusy() && Session()->IsCurrent(); });
	Step([T, User, Session]
	{
		T->TestTrue(TEXT("The height system is asked for"), Session()->Problems().ContainsByPredicate([](const auto& P) { return P.Code == TEXT("Elevation.HeightSystem"); }));
		User.Shot(TEXT("24_Elevation_HeightSystem"));
		User.Reveal(TEXT("Geodata.UseHint"));
	});
	Step([User] { User.Click(TEXT("Geodata.UseHint")); });
	Step([T, User, Session] { T->TestTrue(TEXT("Hint is taken over"), Session()->Inputs.VerticalCrs.Code == TEXT("7837") && Session()->Inputs.HorizontalCrs.Code.IsEmpty()); }, 1.f);
	Step([User] { User.Shot(TEXT("25_Elevation_Checking")); }, .1f);
	Until(TEXT("Coverage is known"), [Session] { return !Session()->IsBusy() && Session()->IsCurrent(); });
	Step([User, Run] { if (Run->bReal) User.Reveal(FName(TEXT("Elevation.Preset"), 1)); });
	Step([User, Run] { if (Run->bReal) User.Click(FName(TEXT("Elevation.Preset"), 1)); });
	Step([User, Provenance] { Provenance(User, TEXT("Elevation.")); });
	Step([T, User, Session]
	{
		for (const auto& File : Session()->Check->Files()) T->AddInfo(FString::Printf(TEXT("%s: %s, %s, %s, %d tiles. %s"), *File.Path, *RailwayGeodataUi::StateName(File.State).ToString(), *File.Horizontal, *File.Vertical, File.Tiles, *File.Content.ToString()));
		for (const auto& Text : RailwayGeodataUi::DescribeCoverage(*Session()->Check)) T->AddInfo(Text.ToString());
		User.Shot(TEXT("26_Elevation_Checked"));
		User.Reveal(TEXT("Geodata.Horizontal")); // the coverage is below
	});
	Step([User] { User.Shot(TEXT("27_Elevation_Coverage")); User.Reveal(FName(TEXT("bTerrain"), 2)); });
	Step([T, User, Go]
	{
		T->TestTrue(TEXT("Gaps need a consent"), Has(SRailwayRouteWizard::Current()->Issues(), TEXT("Terrain.Gaps")));
		User.Click(FName(TEXT("bTerrain"), 2)); // terrain later; Railway.Editor.Terrain.Tour generates it with the route
		Go(ERailwayWizardPage::Summary);
	});
	Step([T, User, Run]
	{
		T->TestFalse(TEXT("Nothing blocks the creation"), RailwayWizard::HasErrors(SRailwayRouteWizard::Current()->Issues()));
		for (const auto& Issue : SRailwayRouteWizard::Current()->Issues()) if (Issue.Severity == ERailwayIssueSeverity::Error) T->AddInfo(Issue.What.ToString());
		User.Shot(TEXT("28_Summary"));
		Run->Run.Made = SRailwayRouteWizard::Current()->Draft();
		Same(*T, TEXT("Nothing is created while configuring"), Run->Run.Clean, Content());
		User.Click(TEXT("Wizard.Create"));
	}, .1f);
	// Pressed in one frame and released in a later one while the import runs.
	const auto Frame = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([T, User, Frame]
	{
		if (T->HasAnyErrors()) return true;
		const auto Wizard = SRailwayRouteWizard::Current();
		if (!T->TestTrue(TEXT("The import can be stopped"), Wizard && Wizard->Phase() == EPhase::Running) || (!*Frame && !Wizard->IsImporting())) return T->HasAnyErrors();
		if (++*Frame == 2) User.Shot(TEXT("29_Import_Progress"));
		if (*Frame == 3) User.Hold(TEXT("Wizard.Stop"), true);
		if (*Frame == 5) User.Hold(TEXT("Wizard.Stop"), false);
		return *Frame == 5;
	}));
	Until(TEXT("Stopped during the import"), [] { return SRailwayRouteWizard::Current()->Phase() == EPhase::Stopped; });
	Step([User] { User.Click(TEXT("Wizard.Continue")); });
	Until(TEXT("Route is created"), [] { const auto Wizard = SRailwayRouteWizard::Current(); return Wizard && Wizard->Phase() == EPhase::Done; });
	Step([T, User, Run]
	{
		User.Shot(TEXT("30_Report"));
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		if (!T->TestTrue(TEXT("Route is open"), Context && Context->Route.IsValid())) return;
		if (!Run->bReal) CheckLinks(*T, *Context->Route, 300);
		for (const auto& Issue : URailwayEditorSubsystem::Get()->Issues()) T->AddInfo(TEXT("Route check: ") + Issue.Code.ToString() + TEXT(" ") + Issue.What.ToString());
		T->TestFalse(TEXT("Route has no error"), URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([](const auto& I) { return I.Severity == ERailwayIssueSeverity::Error; }));
		User.Click(TEXT("Wizard.Finish"));
	}, 3.f);
	Step([User] { User.Shot(TEXT("31_Workspace"), true); URailwayEditorSubsystem::Get()->CloseRoute(); UEditorLoadingAndSavingUtils::NewBlankMap(false); }, 1.f);

	// Open again from the saved files, then add data to the existing route.
	Step([T, Run]
	{
		const FString Path = RailwayWizard::AssetPackages(Run->Run.Made)[2];
		UEditorLoadingAndSavingUtils::LoadMap(RailwayWizard::PackageFile(RailwayWizard::LevelPackage(Run->Run.Made), true));
		FText Error;
		T->TestTrue(TEXT("Opens again: ") + Error.ToString(), URailwayEditorSubsystem::Get()->OpenRoute(LoadObject<URailwayRouteDefinition>(nullptr, *(Path + TEXT(".") + Run->Run.Made.RouteId)), Error));
		static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get()).FindTool(TEXT("Railway.ImportGeodata"))->Execute();
	}, 1.f);
	Step([T, Later]
	{
		const auto Window = SRailwayGeodataWindow::Current();
		if (!T->TestTrue(TEXT("Window for the later import"), Window.IsValid())) return;
		T->TestTrue(TEXT("Knows the present geodata"), Window->GetSession()->Target.Existing.IsValid());
		Later.Shot(TEXT("32_Later_Open"));
		Later.Type(TEXT("Geodata.Width"), TEXT("250"));
		Window->GetSession()->CheckNow();
	});
	Until(TEXT("Later check"), [] { const auto Window = SRailwayGeodataWindow::Current(); return Window && !Window->GetSession()->Check->IsRunning(); });
	Step([Later] { Later.Shot(TEXT("33_Later_Checked")); Later.Click(TEXT("Geodata.Import")); }, .05f);
	Until(TEXT("Later import"), [] { const auto Window = SRailwayGeodataWindow::Current(); return Window && !Window->IsImporting(); });
	Step([T, Later, Run]
	{
		Later.Shot(TEXT("34_Later_Done"));
		T->AddInfo(SRailwayGeodataWindow::Current()->Message().ToString());
		if (!Run->bReal) CheckLinks(*T, *URailwayEditorSubsystem::Get()->Context()->Route, 250);
		else T->TestTrue(TEXT("New width is saved"), ManifestOf(FName(Run->Run.Made.RouteId)) && ManifestOf(FName(Run->Run.Made.RouteId))->Corridor.HalfWidthMeters == 250);
		Later.Click(TEXT("Geodata.Close"));
	});
	Step([T, User] { T->TestFalse(TEXT("Closed"), SRailwayGeodataWindow::Current().IsValid()); User.Shot(TEXT("35_Later_Workspace"), true); });
	Step([T, Run]
	{
		SRailwayGeodataWindow::CloseNow();
		SRailwayRouteWizard::CloseNow();
		if (Run->Run.Made.RouteId.IsEmpty()) return;
		IFileManager::Get().DeleteDirectory(*FRailwayTerrainCorridorService::CacheFolder(FName(Run->Run.Made.RouteId)), false, true);
		Purge(Run->Run.Clean, Run->Run.Made);
		Same(*T, TEXT("Test content is gone"), Run->Run.Clean, Content());
	}, .3f, true);
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataWindowTest, "Railway.Editor.Geodata.Window", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataWindowTest::RunTest(const FString&)
{
	const auto Run = MakeShared<FTour>();
	Run->Data = MakeUnique<FData>();
	Run->Data->Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 200, false);
	Run->Data->Text(TEXT("heights/a.meta"), TEXT("Koordinatenreferenzsystem_Lage:   ETRS89_UTM32\r\nKoordinatenreferenzsystem_Hoehe:   DE_DHHN2016_NH\r\nAktualitaet:   2021-04-27\r\n"));
	Run->Line = Run->Data->Folder / TEXT("line.kml");
	Run->Heights = Run->Data->Folder / TEXT("heights");
	return Tour(*this, Run);
}

/** Needs the files of the user: -RealRouteData=<folder>. They are only read. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeodataRealTest, "Railway.Editor.Geodata.RealRoute", RailwayWizardTest::WizardTestFlags)
bool FRailwayGeodataRealTest::RunTest(const FString&)
{
	const auto Run = MakeShared<FTour>();
	if (!FParse::Value(FCommandLine::Get(), TEXT("RealRouteData="), Run->Heights))
	{
		AddInfo(TEXT("NOT RUN: needs -RealRouteData=<folder>"));
		return true;
	}
	Run->bReal = true;
	Run->Line = Run->Heights / TEXT("Testlinie_Gernrode.kml");
	return Tour(*this, Run);
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
// Build 005.4 vector import: cross-format positions against the Python reference
// (Scripts/GenerateVectorFixtures.py), CRS/height policies, security through the UE path,
// corridors, densification, multiple anchors and asset persistence with rollback.
#include "Engine/World.h"
#include "GeoDataSettings.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoVectorImport.h"
#include "GeoVectorImportService.h"
#include "HAL/FileManager.h"
#include "IGeoAssetWriter.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PackageTools.h"
#include "RailwayDefinitions.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "UObject/UObjectHash.h"

namespace
{
using namespace Railway::Geo;

FString FixtureDir() { return IPluginManager::Get().FindPlugin(TEXT("RailwaySDK"))->GetBaseDir() / TEXT("Tests/GeoVector"); }

FRailwayCrsReference Epsg(const TCHAR* Code, ERailwayCrsKind Kind, ERailwayHeightKind Height = ERailwayHeightKind::None)
{
	FRailwayCrsReference R;
	R.Authority = TEXT("EPSG");
	R.Code = Code;
	R.Kind = Kind;
	R.HeightKind = Height;
	R.Resolution = ERailwayCrsResolution::AssignedByUser;
	return R;
}

/** Same synthetic origin as the Python fixtures: 51 N, 11 E, H0 200 m, heading 0.3 rad, ETRS89 + DHHN2016. */
URailwayGeoDefinition* MakeGeo(UObject* Outer = GetTransientPackage(), FName Name = NAME_None)
{
	auto* Geo = NewObject<URailwayGeoDefinition>(Outer, Name);
	Geo->DefinitionId = TEXT("VectorGeo504");
	Geo->DisplayName = FText::FromString(TEXT("Synthetic"));
	Geo->bHasGeographicReference = true;
	Geo->LatitudeDegrees = 51.;
	Geo->LongitudeDegrees = 11.;
	Geo->ElevationMeters = 200.;
	Geo->HeadingRadians = 0.3;
	Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Geo->GeographicCrs = Epsg(TEXT("4258"), ERailwayCrsKind::Geographic2D);
	Geo->VerticalCrs = Epsg(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	Geo->RouteProjectionScaleMode = ERailwayRouteProjectionScaleMode::Ellipsoid;
	Geo->RouteProjectionScaleFactor = 1.;
	return Geo;
}

FRailwayVectorSettings BaseSettings()
{
	FRailwayVectorSettings S;
	S.bAcceptWgs84Etrs89Approximation = true;
	S.DensifyStepMeters = 0;
	return S;
}

FRailwayVectorSettings PointsCsv()
{
	FRailwayVectorSettings S = BaseSettings();
	S.HorizontalCrs = Epsg(TEXT("4326"), ERailwayCrsKind::Geographic2D);
	S.VerticalCrs = Epsg(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	S.CsvXColumn = TEXT("lon");
	S.CsvYColumn = TEXT("lat");
	S.CsvZColumn = TEXT("h");
	S.CsvIdColumn = TEXT("id");
	S.CsvNameColumn = TEXT("name");
	return S;
}

FRailwayVectorSettings UtmCsv()
{
	FRailwayVectorSettings S = BaseSettings();
	S.HorizontalCrs = Epsg(TEXT("25832"), ERailwayCrsKind::Projected);
	S.VerticalCrs = Epsg(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	S.CsvDelimiter = TEXT(";");
	S.CsvDecimalSeparator = TEXT(",");
	S.CsvXColumn = TEXT("E");
	S.CsvYColumn = TEXT("N");
	S.CsvZColumn = TEXT("H_DHHN2016");
	S.CsvIdColumn = TEXT("id");
	S.bCsvLinesById = true;
	return S;
}

struct FExpectedVertex
{
	int32 Part = 0, Ring = 0, Vertex = 0;
	FVector Route = FVector::ZeroVector;
	bool bHasZ = false;
};

TMap<FString, TArray<FExpectedVertex>> LoadExpected()
{
	TMap<FString, TArray<FExpectedVertex>> Out;
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *(FixtureDir() / TEXT("expected_route.txt")));
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("#")) || Line.TrimStartAndEnd().IsEmpty()) continue;
		TArray<FString> T;
		Line.ParseIntoArrayWS(T);
		if (T.Num() != 7) continue;
		FExpectedVertex V;
		V.Part = FCString::Atoi(*T[1]);
		V.Ring = FCString::Atoi(*T[2]);
		V.Vertex = FCString::Atoi(*T[3]);
		V.bHasZ = T[6] != TEXT("nan");
		V.Route = FVector(FCString::Atod(*T[4]), FCString::Atod(*T[5]), V.bHasZ ? FCString::Atod(*T[6]) : 0.);
		Out.FindOrAdd(T[0]).Add(V);
	}
	return Out;
}

bool HasRule(const TArray<FRailwayGeoDiagnostic>& Diagnostics, const TCHAR* Rule, ERailwayGeoDiagnosticSeverity Severity)
{
	return Diagnostics.ContainsByPredicate([&](const FRailwayGeoDiagnostic& D) { return D.Rule == Rule && D.Severity == Severity; });
}

FString Rules(const TArray<FRailwayGeoDiagnostic>& Diagnostics)
{
	TArray<FString> Out;
	for (const auto& D : Diagnostics) Out.Add(D.Rule);
	return FString::Join(Out, TEXT(","));
}

FRailwayGeoDataProvenance SyntheticProvenance()
{
	FRailwayGeoDataProvenance P;
	P.Provider = TEXT("RailwaySDK synthetic fixtures");
	P.ProductName = TEXT("GeoVector reference");
	P.LicenseIdScheme = ERailwayLicenseIdScheme::SPDX;
	P.LicenseId = TEXT("CC0-1.0");
	P.Attribution = TEXT("Synthetic test data, not survey data");
	P.bCommercialUseAllowed = P.bRedistributionAllowed = true;
	P.LicenseReviewedBy = TEXT("RailwaySDK tests");
	P.LicenseReviewDate = P.AcquisitionDate = P.DownloadDate = TEXT("2026-01-01");
	return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoVectorCrossFormatTest, "Railway.Geo.Vector.CrossFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoVectorCrossFormatTest::RunTest(const FString&)
{
	const auto Expected = LoadExpected();
	if (!TestTrue(TEXT("Expected reference loaded"), Expected.Contains(TEXT("ref")))) return false;
	auto* Geo = MakeGeo();
	FRailwayVectorSettings Gpx = BaseSettings();
	Gpx.VerticalCrs = Epsg(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	struct FCase
	{
		const TCHAR* File;
		FRailwayVectorSettings Settings;
		double Tolerance;
		bool bHeights;
		TMap<FString, FString> Alias;
	};
	const TMap<FString, FString> GpxAlias = {{TEXT("wpt1"), TEXT("staA")}, {TEXT("wpt2"), TEXT("staB")}, {TEXT("wpt3"), TEXT("staZero")}, {TEXT("trk1"), TEXT("ref")}};
	const TArray<FCase> Cases = {
		{TEXT("reference.kml"), BaseSettings(), 1.e-6, false, {}},
		{TEXT("reference.kmz"), BaseSettings(), 1.e-6, false, {}},
		{TEXT("reference.geojson"), BaseSettings(), 1.e-6, false, {}},
		{TEXT("reference.gpx"), Gpx, 1.e-6, true, GpxAlias},
		{TEXT("points_wgs84.csv"), PointsCsv(), 1.e-6, true, {}},
		// The UTM file stores micrometre-rounded coordinates.
		{TEXT("line_utm32.csv"), UtmCsv(), 1.e-5, true, {}},
	};
	for (const FCase& Case : Cases)
	{
		const FString Path = FixtureDir() / Case.File;
		const auto Probe = ProbeVectorFile(Path, Case.Settings);
		TestEqual(FString(Case.File) + TEXT(" probe status"), Probe.Status, EGeoImportStatus::Ok);
		TestTrue(FString(Case.File) + TEXT(" probe sha"), Probe.Sha256.Len() == 64 && Probe.FeatureCount > 0);
		const auto Out = ImportVectorFile(Path, Case.Settings, *Geo);
		if (!TestEqual(FString(Case.File) + TEXT(" import status [") + Rules(Out.Diagnostics) + TEXT("]"), Out.Status, EGeoImportStatus::Ok)) continue;
		TestEqual(FString(Case.File) + TEXT(" origin group"), Out.Data.OriginGroupHash, Geo->ComputeOriginGroupHash());
		TestTrue(FString(Case.File) + TEXT(" route geo"), Out.Data.RouteGeo.ToSoftObjectPath() == FSoftObjectPath(Geo));
		TestTrue(FString(Case.File) + TEXT(" bounds"), Out.Data.RouteBoundsMeters.IsValid != 0);
		int32 Matched = 0;
		bool bRef = false;
		for (const FRailwayVectorFeature& F : Out.Data.Features)
		{
			const FString* Alias = Case.Alias.Find(F.FeatureId);
			const FString Id = Alias ? *Alias : F.FeatureId;
			const auto* List = Expected.Find(Id);
			if (!List) continue;
			bRef |= Id == TEXT("ref");
			for (const FExpectedVertex& V : *List)
			{
				const FString What = FString::Printf(TEXT("%s %s p%d r%d v%d"), Case.File, *Id, V.Part, V.Ring, V.Vertex);
				if (!F.Parts.IsValidIndex(V.Part) || !F.Parts[V.Part].Rings.IsValidIndex(V.Ring) ||
					!F.Parts[V.Part].Rings[V.Ring].RouteMeters.IsValidIndex(V.Vertex))
				{
					AddError(What + TEXT(" missing"));
					continue;
				}
				const FRailwayVectorPart& Part = F.Parts[V.Part];
				const FRailwayVectorRing& Ring = Part.Rings[V.Ring];
				const FVector P = Ring.RouteMeters[V.Vertex];
				TestTrue(What + TEXT(" horizontal"), FVector2D::Distance(FVector2D(P), FVector2D(V.Route)) <= Case.Tolerance);
				const bool bSourceZ = (Ring.VertexFlags[V.Vertex] & FRailwayVectorRing::HasSourceHeightFlag) != 0;
				TestFalse(What + TEXT(" not densified"), (Ring.VertexFlags[V.Vertex] & FRailwayVectorRing::DensifiedFlag) != 0);
				if (Case.bHeights)
				{
					// A missing height stays missing; height 0 is a real value (-200 m in the route frame).
					TestEqual(What + TEXT(" source height presence"), bSourceZ, V.bHasZ);
					TestEqual(What + TEXT(" route height presence"), Part.bHasRouteHeight, V.bHasZ);
					if (V.bHasZ) TestTrue(What + TEXT(" route height"), FMath::Abs(P.Z - V.Route.Z) <= Case.Tolerance);
				}
				else if (!Part.bHasRouteHeight) TestEqual(What + TEXT(" 2D only"), P.Z, 0.);
				++Matched;
			}
		}
		TestTrue(FString(Case.File) + TEXT(" matched vertices"), Matched > 0);
		const bool bHasLine = FString(Case.File) != TEXT("points_wgs84.csv");
		if (bHasLine) TestTrue(FString(Case.File) + TEXT(" reference line present"), bRef);
		AddInfo(FString::Printf(TEXT("%s: %d features, %d vertices matched, transform %s"), Case.File, Out.Data.Features.Num(), Matched,
			*Out.Data.HorizontalTransform));
	}
	// GeoJSON z is ellipsoidal: without a configured GCG2016 grid it is kept but never silently used.
	const auto GeoJson = ImportVectorFile(FixtureDir() / TEXT("reference.geojson"), BaseSettings(), *Geo);
	TestTrue(TEXT("Ellipsoidal heights flagged"), HasRule(GeoJson.Diagnostics, TEXT("VEC-HEIGHT-NOT-TRANSFORMED"), ERailwayGeoDiagnosticSeverity::Warning));
	TestTrue(TEXT("WGS84/ETRS89 approximation recorded"), GeoJson.Data.bApproximate && GeoJson.Data.HorizontalAccuracyMeters >= 1.);
	if (const auto* Multi = GeoJson.Data.FindFeature(TEXT("multi")))
		TestEqual(TEXT("GeometryCollection kept as one feature"), Multi->Kind, ERailwayVectorGeometryKind::GeometryCollection);
	if (const auto* Area = GeoJson.Data.FindFeature(TEXT("area")))
		TestEqual(TEXT("Polygon hole kept"), Area->Parts.Num() == 1 ? Area->Parts[0].Rings.Num() : 0, 2);
	// GPX <ele> without an assigned vertical CRS is LocalUnspecified and not used.
	const auto GpxNoDatum = ImportVectorFile(FixtureDir() / TEXT("reference.gpx"), BaseSettings(), *Geo);
	TestTrue(TEXT("GPX ele unassigned"), HasRule(GpxNoDatum.Diagnostics, TEXT("VEC-HEIGHT-UNASSIGNED"), ERailwayGeoDiagnosticSeverity::Warning));
	if (const auto* Trk = GpxNoDatum.Data.FindFeature(TEXT("trk1")))
	{
		TestFalse(TEXT("GPX heights unused"), Trk->Parts[0].bHasRouteHeight);
		TestEqual(TEXT("GPX times kept"), Trk->Parts[0].Rings[0].Times.Num(), Trk->Parts[0].Rings[0].RouteMeters.Num());
	}
	// Determinism: identical inputs give identical payloads.
	const auto Again = ImportVectorFile(FixtureDir() / TEXT("line_utm32.csv"), UtmCsv(), *Geo);
	const auto Once = ImportVectorFile(FixtureDir() / TEXT("line_utm32.csv"), UtmCsv(), *Geo);
	TestTrue(TEXT("Deterministic"), Again.Status == EGeoImportStatus::Ok && Again.Data.Features.Num() == Once.Data.Features.Num() &&
		Again.Data.Features[0].Parts[0].Rings[0].RouteMeters == Once.Data.Features[0].Parts[0].Rings[0].RouteMeters);
	TestFalse(TEXT("ETRS89 UTM is not approximate"), Again.Data.bApproximate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoVectorPolicyTest, "Railway.Geo.Vector.Policies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoVectorPolicyTest::RunTest(const FString&)
{
	auto* Geo = MakeGeo();
	const FString Dir = FixtureDir();
	auto Refused = [&](const TCHAR* What, const FString& File, const FRailwayVectorSettings& S, const TCHAR* Rule,
		const URailwayGeoDefinition* Using = nullptr)
	{
		const auto Out = ImportVectorFile(Dir / File, S, Using ? *Using : *Geo);
		TestTrue(FString(What) + TEXT(" refused"), Out.Status != EGeoImportStatus::Ok && Out.Data.IsEmpty());
		TestTrue(FString(What) + TEXT(" rule ") + Rule + TEXT(" [") + Rules(Out.Diagnostics) + TEXT("]"),
			HasRule(Out.Diagnostics, Rule, ERailwayGeoDiagnosticSeverity::Error));
		return Out;
	};
	FRailwayVectorSettings NoCrs = PointsCsv();
	NoCrs.HorizontalCrs = {};
	Refused(TEXT("CSV without CRS"), TEXT("points_wgs84.csv"), NoCrs, TEXT("CRS-REQUIRED"));
	FRailwayVectorSettings Override = BaseSettings();
	Override.HorizontalCrs = Epsg(TEXT("25832"), ERailwayCrsKind::Projected);
	Refused(TEXT("KML CRS override"), TEXT("reference.kml"), Override, TEXT("CRS-OVERRIDE-CONFLICT"));
	FRailwayVectorSettings Strict = BaseSettings();
	Strict.bAcceptWgs84Etrs89Approximation = false;
	Refused(TEXT("WGS84 to ETRS89 without approval"), TEXT("reference.geojson"), Strict, TEXT("VEC-TRANSFORM"));
	Refused(TEXT("Legacy GeoJSON CRS unconfirmed"), TEXT("Invalid/legacy_crs.geojson"), BaseSettings(), TEXT("GEOJSON-LEGACY-CRS"));
	FRailwayVectorSettings Kind3D = PointsCsv();
	Kind3D.HorizontalCrs = Epsg(TEXT("4979"), ERailwayCrsKind::Geographic3D);
	Refused(TEXT("3D CRS as horizontal"), TEXT("points_wgs84.csv"), Kind3D, TEXT("CRS-KIND"));
	FRailwayVectorSettings Unknown = PointsCsv();
	Unknown.HorizontalCrs = Epsg(TEXT("999999"), ERailwayCrsKind::Projected);
	Refused(TEXT("Unknown EPSG"), TEXT("points_wgs84.csv"), Unknown, TEXT("CRS-UNKNOWN"));
	FRailwayVectorSettings NoVertical = PointsCsv();
	NoVertical.VerticalCrs = {};
	Refused(TEXT("CSV heights without vertical CRS"), TEXT("points_wgs84.csv"), NoVertical, TEXT("VEC-VERTICAL-REQUIRED"));
	FRailwayVectorSettings Mismatch = BaseSettings();
	Mismatch.Format = ERailwayVectorFormat::Gpx;
	Refused(TEXT("Format mismatch"), TEXT("reference.kml"), Mismatch, TEXT("VEC-FORMAT-MISMATCH"));
	auto* Local = MakeGeo();
	Local->bHasGeographicReference = false;
	Refused(TEXT("Route without geographic reference"), TEXT("reference.geojson"), BaseSettings(), TEXT("VEC-ROUTE-NOT-GEOGRAPHIC"), Local);

	// Security and invalid geometry through the UE file path (real zlib raw inflate for KMZ).
	const auto Xxe = Refused(TEXT("XXE"), TEXT("Invalid/xxe.kml"), BaseSettings(), TEXT("XML-DTD"));
	TestEqual(TEXT("XXE status"), Xxe.Status, EGeoImportStatus::SecurityRejected);
	TestEqual(TEXT("Traversal status"), ImportVectorFile(Dir / TEXT("Invalid/traversal.kmz"), BaseSettings(), *Geo).Status, EGeoImportStatus::SecurityRejected);
	Refused(TEXT("Absolute KMZ entry"), TEXT("Invalid/absolute.kmz"), BaseSettings(), TEXT("KMZ-TRAVERSAL"));
	Refused(TEXT("ZIP bomb"), TEXT("Invalid/bomb.kmz"), BaseSettings(), TEXT("KMZ-RATIO"));
	TestTrue(TEXT("Truncated KML"), ImportVectorFile(Dir / TEXT("Invalid/truncated.kml"), BaseSettings(), *Geo).Status != EGeoImportStatus::Ok);
	Refused(TEXT("Open ring"), TEXT("Invalid/open_ring.geojson"), BaseSettings(), TEXT("VEC-RING-OPEN"));
	Refused(TEXT("Non-finite"), TEXT("Invalid/infinite.geojson"), BaseSettings(), TEXT("VEC-COORD-NONFINITE"));
	Refused(TEXT("Swapped axes"), TEXT("Invalid/swapped_axes.geojson"), BaseSettings(), TEXT("VEC-COORD-RANGE"));
	Refused(TEXT("Empty"), TEXT("Invalid/empty.geojson"), BaseSettings(), TEXT("VEC-NO-FEATURES"));
	Refused(TEXT("Self-intersection"), TEXT("Invalid/self_intersection.geojson"), BaseSettings(), TEXT("VEC-RING-SELFINTERSECTION"));
	FRailwayVectorSettings BadRows = BaseSettings();
	BadRows.HorizontalCrs = Epsg(TEXT("4326"), ERailwayCrsKind::Geographic2D);
	BadRows.CsvXColumn = TEXT("lon");
	BadRows.CsvYColumn = TEXT("lat");
	Refused(TEXT("Bad CSV rows"), TEXT("Invalid/bad_rows.csv"), BadRows, TEXT("CSV-NUMBER"));
	BadRows.bSkipInvalidFeatures = true;
	const auto Skipped = ImportVectorFile(Dir / TEXT("Invalid/bad_rows.csv"), BadRows, *Geo);
	TestTrue(TEXT("Explicit skip keeps valid rows and reports the rest"), Skipped.Status == EGeoImportStatus::Ok &&
		!Skipped.Data.IsEmpty() && HasRule(Skipped.Diagnostics, TEXT("CSV-NUMBER-SKIPPED"), ERailwayGeoDiagnosticSeverity::Warning));
	FRailwayVectorSettings Legacy = BaseSettings();
	Legacy.bConfirmLegacyGeoJsonCrs = true;
	const auto LegacyOk = ImportVectorFile(Dir / TEXT("Invalid/legacy_crs.geojson"), Legacy, *Geo);
	TestEqual(TEXT("Confirmed legacy CRS [") + Rules(LegacyOk.Diagnostics) + TEXT("]"), LegacyOk.Status, EGeoImportStatus::Ok);
	const auto Dup = ImportVectorFile(Dir / TEXT("Invalid/duplicate_ids.geojson"), BaseSettings(), *Geo);
	TestTrue(TEXT("Duplicate ids made unique"), Dup.Status == EGeoImportStatus::Ok && Dup.Data.FindFeature(TEXT("a~2")) != nullptr);
	const auto Net = ImportVectorFile(Dir / TEXT("Invalid/networklink.kml"), BaseSettings(), *Geo);
	TestTrue(TEXT("NetworkLink never fetched"), Net.Status == EGeoImportStatus::Ok && HasRule(Net.Diagnostics, TEXT("KML-NETWORKLINK"), ERailwayGeoDiagnosticSeverity::Warning));
	TestTrue(TEXT("Missing file"), ImportVectorFile(Dir / TEXT("does_not_exist.kml"), BaseSettings(), *Geo).Status == EGeoImportStatus::IoError);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoVectorDensifyCorridorTest, "Railway.Geo.Vector.DensifyCorridor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoVectorDensifyCorridorTest::RunTest(const FString&)
{
	auto* Geo = MakeGeo();
	const auto Expected = LoadExpected();
	FRailwayVectorSettings S = BaseSettings();
	S.DensifyStepMeters = 10.;
	const auto Out = ImportVectorFile(FixtureDir() / TEXT("reference.geojson"), S, *Geo);
	if (!TestEqual(TEXT("Densified import"), Out.Status, EGeoImportStatus::Ok)) return false;
	const auto* Ref = Out.Data.FindFeature(TEXT("ref"));
	if (!TestNotNull(TEXT("ref"), Ref)) return false;
	const auto& Ring = Ref->Parts[0].Rings[0];
	TArray<FVector> Originals;
	double MaxStep = 0;
	for (int32 I = 0; I < Ring.RouteMeters.Num(); ++I)
	{
		if (I) MaxStep = FMath::Max(MaxStep, FVector2D::Distance(FVector2D(Ring.RouteMeters[I]), FVector2D(Ring.RouteMeters[I - 1])));
		if (!(Ring.VertexFlags[I] & FRailwayVectorRing::DensifiedFlag)) Originals.Add(Ring.RouteMeters[I]);
	}
	TestTrue(FString::Printf(TEXT("Densified segments <= 10 m (max %.4f)"), MaxStep), MaxStep <= 10.0 + 1.e-3);
	TestTrue(TEXT("Vertices inserted"), Ring.RouteMeters.Num() > 100);
	const auto& Ref5 = Expected[TEXT("ref")];
	if (TestEqual(TEXT("Original vertices kept"), Originals.Num(), Ref5.Num()))
		for (int32 I = 0; I < Originals.Num(); ++I)
			TestTrue(TEXT("Original vertex unchanged"), FVector2D::Distance(FVector2D(Originals[I]), FVector2D(Ref5[I].Route)) <= 1.e-6);
	TestEqual(TEXT("Flags per vertex"), Ring.VertexFlags.Num(), Ring.RouteMeters.Num());

	FString Error;
	const auto Corridor = BuildVectorCorridor(Out.Data, TEXT("ref"), 25., *Geo, Error);
	if (!TestTrue(TEXT("Corridor: ") + Error, Corridor.IsSet())) return false;
	double Length = 0;
	for (int32 I = 1; I < Ref5.Num(); ++I) Length += FVector2D::Distance(FVector2D(Ref5[I].Route), FVector2D(Ref5[I - 1].Route));
	TestTrue(FString::Printf(TEXT("Centreline length %.6f vs %.6f"), Corridor->CentrelineLengthMeters, Length),
		FMath::Abs(Corridor->CentrelineLengthMeters - Length) < 1.e-3);
	TestTrue(TEXT("Contains origin"), Corridor->Contains(FVector2D::ZeroVector));
	TestTrue(TEXT("Contains offset inside"), Corridor->Contains(FVector2D(200, 84.4) + FVector2D(-0.39, 0.92) * 24.));
	TestFalse(TEXT("Excludes offset outside"), Corridor->Contains(FVector2D(200, 84.4) + FVector2D(-0.39, 0.92) * 26.));
	TestTrue(TEXT("Tile intersects"), Corridor->Intersects(FBox2D(FVector2D(190, 70), FVector2D(210, 100))));
	TestFalse(TEXT("Far tile"), Corridor->Intersects(FBox2D(FVector2D(-500, 500), FVector2D(-400, 600))));
	TestTrue(TEXT("Geographic envelope covers origin"), Corridor->GeographicBoundsDegrees.IsInside(FVector2D(11., 51.)));
	TestEqual(TEXT("Envelope CRS"), Corridor->GeographicCrs.Code, FString(TEXT("4258")));
	TestFalse(TEXT("Unknown feature"), BuildVectorCorridor(Out.Data, TEXT("nope"), 25., *Geo, Error).IsSet());
	TestFalse(TEXT("Point feature"), BuildVectorCorridor(Out.Data, TEXT("staA"), 25., *Geo, Error).IsSet());
	TestFalse(TEXT("Zero width"), BuildVectorCorridor(Out.Data, TEXT("ref"), 0., *Geo, Error).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoVectorAnchorsTest, "Railway.Geo.Vector.Anchors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoVectorAnchorsTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	auto* Geo = MakeGeo();
	auto* Terrain = NewObject<URailwayTerrainDefinition>();
	Terrain->DefinitionId = TEXT("VectorTerrain504");
	Terrain->DisplayName = Geo->DisplayName;
	Terrain->Geo = Geo;
	auto MakeRoute = [&](const TCHAR* Id)
	{
		auto* Route = NewObject<URailwayRouteDefinition>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), URailwayRouteDefinition::StaticClass(), Id));
		Route->DefinitionId = Id;
		Route->DisplayName = Geo->DisplayName;
		Route->Geo = Geo;
		Route->Terrain = Terrain;
		return Route;
	};
	auto* A = World->SpawnActor<ARailwayRouteAnchor>();
	auto* B = World->SpawnActor<ARailwayRouteAnchor>();
	A->Route = MakeRoute(TEXT("VectorRouteA"));
	B->Route = MakeRoute(TEXT("VectorRouteB"));
	B->SetActorTransform(FTransform(FRotator(0, -41.5, 0), FVector(-250000, 98000, 3100)));
	FText Error;
	if (!TestTrue(TEXT("Register A"), A->RegisterRoute(Error)) || !TestTrue(TEXT("Register B"), B->RegisterRoute(Error))) return false;

	const auto Out = ImportVectorFile(FixtureDir() / TEXT("line_utm32.csv"), UtmCsv(), *Geo);
	if (!TestEqual(TEXT("Import"), Out.Status, EGeoImportStatus::Ok)) return false;
	auto* Source = NewObject<URailwayGeoSourceDefinition>();
	Source->Kind = ERailwayGeoSourceKind::VectorReference;
	Source->VectorData = Out.Data;
	Source->ImporterVersion = VectorImporterVersion;
	TestEqual(TEXT("Both anchors match"), FGeoVectorImportService::MatchingRoutes(World, *Source).Num(), 2);
	TestEqual(TEXT("Drawn for both anchors"), FGeoVectorImportService::Draw(World, *Source, 0.1f, Error), 2);
	FGeoVectorImportService::ClearDrawing(World);
	const auto& Ring = Out.Data.Features[0].Parts[0].Rings[0];
	for (const auto* Anchor : {A, B})
	{
		const FName Id = Anchor->Route.Get()->DefinitionId;
		for (const FVector& P : Ring.RouteMeters)
		{
			const auto Cm = Registry->RouteToWorldCm(Id, FGeoVec3{P.X, P.Y, P.Z});
			if (!TestTrue(TEXT("World point"), Cm.IsSet())) return false;
			TestTrue(TEXT("Anchor transform applied"), Cm->Equals(Railway::Track::Unreal::ToUnrealPosition({P.X, P.Y, P.Z}, Anchor->GetActorTransform()), 1.e-6));
			// Back to geographic: the UTM input re-emerges as the same ETRS89 position on both anchors.
			const auto Geographic = Registry->WorldToGeographic(Id, *Cm);
			if (!TestTrue(TEXT("Inverse"), Geographic.IsSet())) return false;
			TestTrue(TEXT("Physical height"), FMath::Abs(Geographic->Geographic.HeightM - (200. + P.Z)) < 1.e-6);
		}
	}
	const FVector First = Ring.RouteMeters[0];
	const auto WA = Registry->WorldToGeographic(A->Route.Get()->DefinitionId, *Registry->RouteToWorldCm(A->Route.Get()->DefinitionId, FGeoVec3{First.X, First.Y, First.Z}));
	const auto WB = Registry->WorldToGeographic(B->Route.Get()->DefinitionId, *Registry->RouteToWorldCm(B->Route.Get()->DefinitionId, FGeoVec3{First.X, First.Y, First.Z}));
	TestTrue(TEXT("Same geography from both anchors"), WA && WB && FMath::Abs(WA->Geographic.LatRad - WB->Geographic.LatRad) < 1.e-13 &&
		FMath::Abs(WA->Geographic.LonRad - WB->Geographic.LonRad) < 1.e-13);
	TestTrue(TEXT("Origin vertex at 51N 11E"), WA && FMath::Abs(FMath::RadiansToDegrees(WA->Geographic.LatRad) - 51.) < 1.e-8 &&
		FMath::Abs(FMath::RadiansToDegrees(WA->Geographic.LonRad) - 11.) < 1.e-8);

	// A different GeoDefinition must not be drawn on these anchors.
	auto* OtherGeo = MakeGeo();
	const auto Other = ImportVectorFile(FixtureDir() / TEXT("line_utm32.csv"), UtmCsv(), *OtherGeo);
	auto* OtherSource = NewObject<URailwayGeoSourceDefinition>();
	OtherSource->Kind = ERailwayGeoSourceKind::VectorReference;
	OtherSource->VectorData = Other.Data;
	OtherSource->ImporterVersion = VectorImporterVersion;
	TestEqual(TEXT("Foreign geo not drawn"), FGeoVectorImportService::Draw(World, *OtherSource, 0.1f, Error), 0);
	// Origin edits invalidate drawn data until reimport.
	Geo->LatitudeDegrees = 51.001;
	FText Reason;
	TestTrue(TEXT("Out of date after origin change"), FGeoVectorImportService::IsOutOfDate(*Source, Reason));
	TestEqual(TEXT("Stale data not drawn"), FGeoVectorImportService::Draw(World, *Source, 0.1f, Error), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoInputFileTest, "Railway.Geo.Import.InputFile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGeoInputFileTest::RunTest(const FString&)
{
	IFileManager& Files = IFileManager::Get();
	const FString Id = FGuid::NewGuid().ToString();
	const FString Base = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("InputFileTest") / Id);
	const FString Root = Base / TEXT("DGM1");
	const FName Key = *(TEXT("InputFileTest") + Id);
	const FName Gone = *(TEXT("InputFileGone") + Id);
	ON_SCOPE_EXIT
	{
		GetMutableDefault<URailwayGeoDataSettings>()->DataRoots.Remove(Key);
		GetMutableDefault<URailwayGeoDataSettings>()->DataRoots.Remove(Gone);
		Files.DeleteDirectory(*Base, false, true);
	};
	const FString Outside = Base / TEXT("DGM1_other/tile.tif");
	for (const FString& File : {Root / TEXT("tile.tif"), Root / TEXT("sub/deep.tif"), Outside, Base / TEXT("parent.tif")})
		if (!FFileHelper::SaveStringToFile(TEXT("x"), *File)) return false;
	if (!TestTrue(TEXT("Data root"), URailwayGeoDataSettings::SetDataRoot(Key, Root, false))) return false;

	// The file dialog returns paths relative to the process folder when both are on one drive.
	auto AsDialog = [](FString Path)
	{
		const FString Absolute = Path;
		return FPaths::MakePathRelativeTo(Path, *(FString(FPlatformProcess::BaseDir()) / TEXT(""))) && FPaths::IsRelative(Path) ? Path : Absolute;
	};
	const FString Dialog = AsDialog(Root / TEXT("tile.tif"));
	if (!FPaths::IsRelative(Dialog)) AddInfo(TEXT("Project and engine are on different drives: relative dialog results are not tested."));
	struct FAccepted { const TCHAR* What; FString Entry; const TCHAR* Relative; };
	for (const FAccepted& C : TArray<FAccepted>{
		{TEXT("absolute"), Root / TEXT("tile.tif"), TEXT("tile.tif")},
#if PLATFORM_WINDOWS // elsewhere no absolute path starts with a backslash
		{TEXT("backslashes"), (Root / TEXT("sub/deep.tif")).Replace(TEXT("/"), TEXT("\\")), TEXT("sub/deep.tif")},
#endif
		{TEXT("dot segments inside"), Root / TEXT("sub/../tile.tif"), TEXT("tile.tif")},
		{TEXT("relative result of the file dialog"), Dialog, TEXT("tile.tif")},
		{TEXT("file name"), TEXT("tile.tif"), TEXT("tile.tif")},
		{TEXT("relative to the data root"), TEXT("sub\\deep.tif"), TEXT("sub/deep.tif")},
		{TEXT("quoted"), TEXT("\"") + Root / TEXT("tile.tif") + TEXT("\""), TEXT("tile.tif")},
		{TEXT("spaces"), TEXT("  ") + Root / TEXT("tile.tif") + TEXT(" "), TEXT("tile.tif")}})
	{
		FString Absolute, Relative;
		FText Error;
		TestTrue(FString::Printf(TEXT("Accepted: %s (%s)"), C.What, *Error.ToString()), FGeoVectorImportService::ResolveInputFile(Key, C.Entry, Absolute, Relative, Error));
		TestEqual(FString(TEXT("Relative: ")) + C.What, Relative, FString(C.Relative));
		TestEqual(FString(TEXT("Checked path: ")) + C.What, Absolute, Root / C.Relative);
	}
#if PLATFORM_WINDOWS
	{
		FString Absolute, Relative;
		FText Error;
		TestTrue(TEXT("Accepted: other case"), FGeoVectorImportService::ResolveInputFile(Key, (Root / TEXT("tile.tif")).ToUpper(), Absolute, Relative, Error));
	}
#endif

	struct FRefused { const TCHAR* What; FName Key; FString Entry; const TCHAR* Cause; };
	GetMutableDefault<URailwayGeoDataSettings>()->DataRoots.FindOrAdd(Gone).Path = Base / TEXT("Missing");
	for (const FRefused& C : TArray<FRefused>{
		{TEXT("no key"), NAME_None, Root / TEXT("tile.tif"), TEXT("No data root is selected")},
		{TEXT("unknown key"), TEXT("NotMappedAnywhere"), Root / TEXT("tile.tif"), TEXT("is not mapped on this machine")},
		{TEXT("folder of the key is gone"), Gone, Root / TEXT("tile.tif"), TEXT("does not exist")},
		{TEXT("empty"), Key, FString(), TEXT("entry is empty")},
		{TEXT("empty quotes"), Key, TEXT("\"\""), TEXT("entry is empty")},
		{TEXT("missing file"), Key, TEXT("nothing.tif"), TEXT("'nothing.tif' was not found")},
		{TEXT("the root itself"), Key, Root, TEXT("is a folder")},
		{TEXT("sub folder"), Key, TEXT("sub"), TEXT("is a folder")},
		{TEXT("sibling with the same prefix"), Key, Outside, TEXT("'tile.tif' is outside")},
		{TEXT("parent folder"), Key, Base / TEXT("parent.tif"), TEXT("'parent.tif' is outside")},
		{TEXT("relative way out"), Key, TEXT("../parent.tif"), TEXT("'parent.tif' is outside")},
		{TEXT("absolute way out"), Key, Root / TEXT("../DGM1_other/tile.tif"), TEXT("'tile.tif' is outside")},
		{TEXT("dialog result in the sibling folder"), Key, AsDialog(Outside), TEXT("'tile.tif' is outside")},
		{TEXT("dialog result in the parent folder"), Key, AsDialog(Base / TEXT("parent.tif")), TEXT("'parent.tif' is outside")},
		{TEXT("folder typed as key"), FName(*Root), Root / TEXT("tile.tif"), TEXT("needs a key, not a folder")},
		{TEXT("quoted way out"), Key, TEXT("\"..\\parent.tif\""), TEXT("'parent.tif' is outside")},
		{TEXT("alternate data stream"), Key, TEXT("tile.tif:stream"), TEXT("is outside")}})
	{
		FString Absolute, Relative;
		FText Error;
		TestFalse(FString(TEXT("Refused: ")) + C.What, FGeoVectorImportService::ResolveInputFile(C.Key, C.Entry, Absolute, Relative, Error));
		TestTrue(FString::Printf(TEXT("Cause of %s: %s"), C.What, *Error.ToString()), Error.ToString().Contains(C.Cause));
		TestFalse(FString(TEXT("No folder in the message: ")) + C.What, Error.ToString().Contains(Base) || Error.ToString().Contains(Id + TEXT("/")));
		TestTrue(FString(TEXT("No path is returned: ")) + C.What, Absolute.IsEmpty() && Relative.IsEmpty());
	}
	TestFalse(TEXT("An empty folder is no data root"), URailwayGeoDataSettings::SetDataRoot(Key, FString(), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoVectorPersistenceTest, "Railway.Geo.Vector.Persistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoVectorPersistenceTest::RunTest(const FString&)
{
	auto& Files = IFileManager::Get();
	const FString Guid = FGuid::NewGuid().ToString();
	const FString DataDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RailwayGeoVectorTest") / Guid);
	const FString Folder = TEXT("/Game/GeoVector504_") + Guid;
	const FString ContentDir = FPackageName::LongPackageNameToFilename(Folder);
	const FName Key = *(TEXT("VectorTest") + Guid.Left(8));
	if (!Files.MakeDirectory(*DataDir, true)) return false;
	ON_SCOPE_EXIT
	{
		TArray<UPackage*> Loaded;
		ForEachObjectOfClass(UPackage::StaticClass(), [&](UObject* P) { if (P->GetName().StartsWith(Folder)) Loaded.Add(Cast<UPackage>(P)); });
		for (UPackage* P : Loaded) P->SetDirtyFlag(false);
		UPackageTools::UnloadPackages(Loaded);
		Files.DeleteDirectory(*ContentDir, false, true);
		Files.DeleteDirectory(*DataDir, false, true);
		GetMutableDefault<URailwayGeoDataSettings>()->DataRoots.Remove(Key);
	};
	for (const TCHAR* Name : {TEXT("reference.geojson"), TEXT("line_utm32.csv"), TEXT("Invalid/xxe.kml")})
		if (Files.Copy(*(DataDir / FPaths::GetCleanFilename(Name)), *(FixtureDir() / Name)) != COPY_OK) return false;
	if (!TestTrue(TEXT("Data root (not persisted)"), URailwayGeoDataSettings::SetDataRoot(Key, DataDir, false))) return false;

	auto* Geo = MakeGeo();
	auto* Terrain = NewObject<URailwayTerrainDefinition>();
	auto* Route = NewObject<URailwayRouteDefinition>();
	Terrain->DefinitionId = TEXT("VectorTerrain504");
	Route->DefinitionId = TEXT("VectorRoute504");
	Terrain->DisplayName = Route->DisplayName = Geo->DisplayName;
	FText Error;
	if (!TestTrue(TEXT("Route set"), IGeoAssetWriter::Get().CreateRouteSet(Folder, *Geo, *Terrain, *Route, Error))) { AddError(Error.ToString()); return false; }

	FRailwayVectorImportRequest Request;
	Request.Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(Folder / TEXT("VectorRoute504.VectorRoute504")));
	Request.DataRoot = Key;
	Request.DestinationFolder = Folder;
	Request.DisplayName = FText::FromString(TEXT("Synthetic reference"));
	Request.Settings = UtmCsv();
	Request.Provenance = SyntheticProvenance();
	TArray<FRailwayGeoDiagnostic> Diagnostics;

	// Rollback: incomplete licence and hostile XML leave nothing behind.
	Request.DefinitionId = TEXT("NoLicence");
	Request.File.FilePath = DataDir / TEXT("line_utm32.csv");
	Request.Provenance.LicenseId.Reset();
	TestNull(TEXT("Licence refused"), FGeoVectorImportService::Import(Request, Diagnostics, Error));
	TestTrue(TEXT("VEC-LICENSE"), HasRule(Diagnostics, TEXT("VEC-LICENSE"), ERailwayGeoDiagnosticSeverity::Error));
	Request.Provenance = SyntheticProvenance();
	Request.DefinitionId = TEXT("Hostile");
	Request.File.FilePath = DataDir / TEXT("xxe.kml");
	Request.Settings = BaseSettings();
	TestNull(TEXT("XXE refused"), FGeoVectorImportService::Import(Request, Diagnostics, Error));
	for (const TCHAR* Id : {TEXT("NoLicence"), TEXT("Hostile")})
	{
		TestNull(TEXT("No package in memory"), FindPackage(nullptr, *(Folder / Id)));
		TestFalse(TEXT("No package on disk"), FPackageName::DoesPackageExist(Folder / Id));
	}
	FText OutsideError;
	FString Absolute, Relative;
	TestFalse(TEXT("File outside data root"), FGeoVectorImportService::ResolveInputFile(Key, FixtureDir() / TEXT("reference.kml"), Absolute, Relative, OutsideError));

	// Import, persist, unload and reload.
	Request.DefinitionId = TEXT("VectorRef504");
	Request.File.FilePath = TEXT("\"") + DataDir / TEXT("line_utm32.csv") + TEXT("\""); // Explorer "Copy as path"
	Request.Settings = UtmCsv();
	URailwayGeoSourceDefinition* Source = FGeoVectorImportService::Import(Request, Diagnostics, Error);
	if (!TestNotNull(TEXT("Imported: ") + Error.ToString(), Source)) return false;
	TestEqual(TEXT("Relative manifest only"), Source->Files[0].RelativePath, FString(TEXT("line_utm32.csv")));
	TestFalse(TEXT("No absolute path stored"), Source->Files[0].RelativePath.Contains(TEXT(":")));
	TestTrue(TEXT("Settings stored"), Source->Settings.GetPtr<FRailwayVectorSettings>() != nullptr);
	TArray<FText> Errors;
	TestTrue(TEXT("Asset valid"), Source->Validate(Errors));
	const TArray<FVector> Before = Source->VectorData.Features[0].Parts[0].Rings[0].RouteMeters;
	const FString SourcePath = Source->GetPathName();
	const FString ReportFile = FPaths::ProjectSavedDir() / Source->ImportReportKey;
	TestTrue(TEXT("Report per package path"), Source->ImportReportKey.Contains(Folder.Mid(1)) && Files.FileExists(*ReportFile));
	Files.Delete(*ReportFile);
	TestFalse(TEXT("Duplicate import refused"), FGeoVectorImportService::Import(Request, Diagnostics, Error) != nullptr);
	TestFalse(TEXT("Refused import writes no report"), Files.FileExists(*ReportFile));

	TestEqual(TEXT("Unchanged reimport"), FGeoVectorImportService::Reimport(*Source, nullptr, false, Diagnostics, Error), ERailwayVectorReimport::Unchanged);
	FRailwayVectorSettings Dense = UtmCsv();
	Dense.DensifyStepMeters = 5.;
	TestEqual(TEXT("Settings change"), FGeoVectorImportService::Reimport(*Source, &Dense, false, Diagnostics, Error), ERailwayVectorReimport::Updated);
	TestTrue(TEXT("Densified by reimport"), Source->VectorData.Features[0].Parts[0].Rings[0].RouteMeters.Num() > Before.Num());
	FString Text;
	TestTrue(TEXT("Read source copy"), FFileHelper::LoadFileToString(Text, *(DataDir / TEXT("line_utm32.csv"))));
	TestTrue(TEXT("Edit source copy"), FFileHelper::SaveStringToFile(Text + TEXT("\n"), *(DataDir / TEXT("line_utm32.csv"))));
	const FString OldSha = Source->Files[0].Sha256;
	const ERailwayVectorReimport Changed = FGeoVectorImportService::Reimport(*Source, &Dense, false, Diagnostics, Error);
	TestTrue(TEXT("File change [") + Rules(Diagnostics) + TEXT("] ") + Error.ToString(), Changed == ERailwayVectorReimport::Updated);
	TestNotEqual(TEXT("Hash updated"), Source->Files[0].Sha256, OldSha);
	TestEqual(TEXT("Manifest path survives reimport"), Source->Files[0].RelativePath, FString(TEXT("line_utm32.csv")));
	// A failing reimport keeps the previous data untouched.
	const FString GoodSha = Source->Files[0].Sha256;
	const int32 GoodCount = Source->VectorData.Features[0].Parts[0].Rings[0].RouteMeters.Num();
	Files.Copy(*(DataDir / TEXT("line_utm32.csv")), *(DataDir / TEXT("xxe.kml")));
	TestEqual(TEXT("Failed reimport"), FGeoVectorImportService::Reimport(*Source, &Dense, false, Diagnostics, Error), ERailwayVectorReimport::Failed);
	TestTrue(TEXT("Asset untouched"), Source->Files[0].Sha256 == GoodSha &&
		Source->VectorData.Features[0].Parts[0].Rings[0].RouteMeters.Num() == GoodCount);
	FFileHelper::SaveStringToFile(Text + TEXT("\n"), *(DataDir / TEXT("line_utm32.csv")));

	if (!TestTrue(TEXT("Saved"), FGeoVectorImportService::SaveSource(*Source, Error))) return false;
	const int32 SavedFeatures = Source->VectorData.Features.Num();
	const TArray<FVector> Saved = Source->VectorData.Features[0].Parts[0].Rings[0].RouteMeters;
	const TArray<uint8> SavedFlags = Source->VectorData.Features[0].Parts[0].Rings[0].VertexFlags;
	UPackage* Package = Source->GetOutermost();
	Source = nullptr;
	UPackageTools::UnloadPackages({Package});
	auto* Reloaded = LoadObject<URailwayGeoSourceDefinition>(nullptr, *SourcePath);
	if (!TestNotNull(TEXT("Reloaded"), Reloaded)) return false;
	TestEqual(TEXT("Features persisted"), Reloaded->VectorData.Features.Num(), SavedFeatures);
	TestTrue(TEXT("Coordinates persisted bit-exactly"), Reloaded->VectorData.Features[0].Parts[0].Rings[0].RouteMeters == Saved);
	TestTrue(TEXT("Flags persisted"), Reloaded->VectorData.Features[0].Parts[0].Rings[0].VertexFlags == SavedFlags);
	TestTrue(TEXT("Route height persisted"), Reloaded->VectorData.Features[0].Parts[0].bHasRouteHeight);
	Errors.Reset();
	TestTrue(TEXT("Reloaded asset valid"), Reloaded->Validate(Errors));
	FText Reason;
	TestFalse(TEXT("Up to date"), FGeoVectorImportService::IsOutOfDate(*Reloaded, Reason));
	TestEqual(TEXT("Unchanged after reload"), FGeoVectorImportService::Reimport(*Reloaded, nullptr, false, Diagnostics, Error), ERailwayVectorReimport::Unchanged);
	TestEqual(TEXT("Forced reimport"), FGeoVectorImportService::Reimport(*Reloaded, nullptr, true, Diagnostics, Error), ERailwayVectorReimport::Updated);
	TestTrue(TEXT("Forced reimport identical"), Reloaded->VectorData.Features[0].Parts[0].Rings[0].RouteMeters == Saved);
	return true;
}
#endif

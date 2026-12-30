#include "RailwayDefinitions.h"
#include "RailwayTurnoutDefinition.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UnrealType.h"
#include <limits>
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
template<typename T>
T* MakeDefinition()
{
	T* Asset = NewObject<T>();
	Asset->DefinitionId = TEXT("Synthetic");
	Asset->DisplayName = NSLOCTEXT("RailwayTests", "Synthetic", "Synthetic test asset");
	return Asset;
}

void CheckRoundTrip(FAutomationTestBase& Test, URailwayDefinition* Asset)
{
	TArray<FText> Errors;
	Test.TestTrue(TEXT("Accept valid asset"), Asset->Validate(Errors));
	for (const FText& Error : Errors)
	{
		Test.AddError(Error.ToString());
	}

	const FPrimaryAssetId Id = Asset->GetPrimaryAssetId();
	Test.TestTrue(TEXT("Stable primary identity"), Id.IsValid() && Id.PrimaryAssetName == Asset->DefinitionId);

	TArray<uint8> Bytes;
	FObjectWriter Writer(Asset, Bytes);
	Test.TestFalse(TEXT("Serialize"), Writer.IsError());
	URailwayDefinition* Copy = NewObject<URailwayDefinition>(GetTransientPackage(), Asset->GetClass());
	FObjectReader Reader(Copy, Bytes);
	Test.TestFalse(TEXT("Deserialize"), Reader.IsError());
	Test.TestTrue(TEXT("Identity survives object name change"), Copy->GetPrimaryAssetId() == Id);
	Test.TestTrue(TEXT("Restored asset validates"), Copy->Validate(Errors));
	for (TFieldIterator<FProperty> Field(Asset->GetClass()); Field; ++Field)
	{
		if (Field->HasAnyPropertyFlags(CPF_Edit))
		{
			Test.TestTrue(TEXT("Round trip ") + Field->GetName(), Field->Identical_InContainer(Asset, Copy));
		}
	}
}

void CheckRejected(FAutomationTestBase& Test, URailwayDefinition* Asset, const TCHAR* Field)
{
	TArray<FText> Errors;
	Test.TestFalse(FString::Printf(TEXT("Reject invalid %s"), Field), Asset->Validate(Errors));
	Test.TestTrue(FString::Printf(TEXT("Identify %s in diagnostic"), Field),
		Errors.ContainsByPredicate([Field](const FText& Error) { return Error.ToString().Contains(Field); }));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRouteDefinitionTest, "Railway.Definitions.Route",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayRouteDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayRouteDefinition>();
	Asset->Description = FText::FromString(TEXT("Synthetic route"));
	Asset->Geo = TSoftObjectPtr<URailwayGeoDefinition>(FSoftObjectPath(TEXT("/Game/Test/Geo.Geo")));
	TestTrue(TEXT("New fields are not set"), Asset->SchemaVersion == 3 && Asset->Level.IsNull() && Asset->Region.IsEmpty() && Asset->Author.IsEmpty() && Asset->DefaultGaugeMeters == 0);
	CheckRoundTrip(*this, Asset);
	Asset->Region = FText::FromString(TEXT("Synthetic region"));
	Asset->Author = TEXT("Synthetic author");
	Asset->Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Test/Level.Level")));
	for (const double Gauge : {0.1, 0.75, 0.9, 1.0, 1.435, 3.0})
	{
		Asset->DefaultGaugeMeters = Gauge;
		CheckRoundTrip(*this, Asset);
	}
	for (const double Gauge : {-1.0, 0.05, 750.0, 1435.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
	{
		Asset->DefaultGaugeMeters = Gauge;
		CheckRejected(*this, Asset, TEXT("DefaultGaugeMeters"));
	}
	Asset->DefaultGaugeMeters = 1.0;
	Asset->SchemaVersion = 1;
	CheckRejected(*this, Asset, TEXT("SchemaVersion"));
	Asset->SchemaVersion = 2;

#if WITH_EDITOR
	FDataValidationContext Context;
	TestTrue(TEXT("Editor rejects dangling Geo"), Asset->IsDataValid(Context) == EDataValidationResult::Invalid);
#endif
	Asset->Geo.Reset();
	CheckRejected(*this, Asset, TEXT("Geo"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGeoDefinitionTest, "Railway.Definitions.Geo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayGeoDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayGeoDefinition>();
	Asset->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
	Asset->GeographicCrs.Authority = TEXT("TEST");
	Asset->GeographicCrs.Code = TEXT("Synthetic");
	Asset->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
	Asset->VerticalCrs = Asset->GeographicCrs;
	Asset->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
	Asset->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
	Asset->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Asset->LatitudeDegrees = -90.0;
	Asset->LongitudeDegrees = 180.0;
	Asset->ElevationMeters = -13.123456789;
	CheckRoundTrip(*this, Asset);

	Asset->LatitudeDegrees = 90.01;
	CheckRejected(*this, Asset, TEXT("Latitude"));
	Asset->LatitudeDegrees = 0.0;
	Asset->LongitudeDegrees = -181.0;
	CheckRejected(*this, Asset, TEXT("Longitude"));
	Asset->LongitudeDegrees = 0.0;
	Asset->HeadingRadians = std::numeric_limits<double>::infinity();
	CheckRejected(*this, Asset, TEXT("Heading"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTrackDefinitionTest, "Railway.Definitions.Track",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayTrackDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayTrackDefinition>();
	Asset->TrackType = TEXT("Fixture");
	Asset->RailProfile = TEXT("Profile");
	Asset->SleeperType = TEXT("Sleeper");
	Asset->Superstructure = TEXT("Test");
	CheckRoundTrip(*this, Asset);

	Asset->RailProfile = NAME_None;
	CheckRejected(*this, Asset, TEXT("RailProfile"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTrackRuleDefinitionTest, "Railway.Definitions.TrackRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayTrackRuleDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayTrackRuleDefinition>();
	Asset->GaugeMeters = 1.2;
	Asset->MaxSpeedMetersPerSecond = 10.0;
	Asset->MinRadiusMeters = 3.0;
	Asset->MaxGradeRatio = 0.02;
	Asset->MaxCantMeters = 0.1;
	CheckRoundTrip(*this, Asset);

	Asset->MinSpeedMetersPerSecond = 11.0;
	CheckRejected(*this, Asset, TEXT("Speed"));
	Asset->MinSpeedMetersPerSecond = 0.0;
	Asset->GaugeMeters = 0.0;
	CheckRejected(*this, Asset, TEXT("Gauge"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTrackNetworkDefinitionTest, "Railway.Definitions.TrackNetwork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayTrackNetworkDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayTrackNetworkDefinition>();
	Asset->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(TEXT("/Game/Test/Route.Route")));
	Asset->NodeIds.Add(TEXT("A"));
	Asset->SegmentIds.Add(TEXT("B"));
	CheckRoundTrip(*this, Asset);

	Asset->NodeIds.Add(TEXT("A"));
	CheckRejected(*this, Asset, TEXT("Node"));
	Asset->NodeIds.Pop();
	Asset->Route.Reset();
	CheckRejected(*this, Asset, TEXT("Route"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutDefinitionTest, "Railway.Definitions.Turnout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayTurnoutDefinitionTest::RunTest(const FString&)
{
	const auto Findings = [](const URailwayTurnoutDefinition* Asset) { FRailwayFindings F; Asset->Check(F); return F; };
	// A new asset has no dimensions, and every missing one is named.
	auto* Asset = MakeDefinition<URailwayTurnoutDefinition>();
	TestEqual(TEXT("Schema"), Asset->SchemaVersion, 2);
	const TCHAR* Required[] = {TEXT("GaugeMeters"), TEXT("LeadLengthMeters"), TEXT("RadiusMeters"), TEXT("AngleRadians"), TEXT("ThroughLengthMeters"), TEXT("DivergingLegMeters"),
		TEXT("BladeLengthMeters"), TEXT("HeelLengthMeters"), TEXT("TipThicknessMeters"), TEXT("ThrowMeters"), TEXT("BladeFlangewayMeters"), TEXT("FrogBluntWidthMeters"), TEXT("FrogFlangewayMeters"),
		TEXT("CheckFlangewayMeters"), TEXT("FlangewayDepthMeters"), TEXT("WingRail.LengthAfterMeters"), TEXT("CheckRailThrough.LengthBeforeMeters"), TEXT("CheckRailDiverging.FlareWidthMeters"), TEXT("TimberOverhangMeters")};
	const auto Empty = Findings(Asset);
	for (const TCHAR* Field : Required) TestTrue(FString(TEXT("Reported as not set: ")) + Field, Empty.Has(TEXT("NotSet"), Field));

	// Synthetic dimensions.
	Asset->GaugeMeters = 1;
	Asset->LeadLengthMeters = 1;
	Asset->RadiusMeters = 100;
	Asset->AngleRadians = 0.12;
	Asset->ThroughLengthMeters = 20;
	Asset->DivergingLegMeters = 8;
	Asset->BladeLengthMeters = 5;
	Asset->HeelLengthMeters = 1;
	Asset->TipThicknessMeters = 0.003;
	Asset->ThrowMeters = 0.1;
	Asset->BladeFlangewayMeters = 0.04;
	Asset->FrogBluntWidthMeters = 0.01;
	Asset->FrogFlangewayMeters = 0.045;
	Asset->CheckFlangewayMeters = 0.04;
	Asset->FlangewayDepthMeters = 0.04;
	Asset->WingRail = {0.6, 0.2, 0.03};
	Asset->CheckRailThrough = {1, 0.6, 0.3, 0.03};
	Asset->CheckRailDiverging = {1.1, 0.7, 0.4, 0.02};
	Asset->TimberOverhangMeters = 0.45;
	Asset->Timbers.Add({3, 0.1, -0.02, 2.1, 0.22, 0.14});
	Asset->Drive.FurtherRodStationsMeters = {2.5};
	Asset->Materials.Add(TEXT("Rail"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Test/Rail.Rail"))));
	CheckRoundTrip(*this, Asset);

	// What is optional is named, but no error; a model whose dimensions nobody compared never looks as if it had passed.
	auto Good = Findings(Asset);
	TestTrue(TEXT("Optional values are named"), !Good.HasErrors() && Good.Has(TEXT("NoConstruction"), TEXT("Construction")) && Good.Has(TEXT("Derived"), TEXT("HeadWidthMeters")));
	TestEqual(TEXT("Nothing is left out without models"), Good.Num(ERailwayCheckKind::NotChecked), 0);
	auto& Mesh = Asset->Meshes.AddDefaulted_GetRef();
	Mesh.Component = TEXT("Frog");
	Mesh.Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Test/Frog.Frog")));
	Good = Findings(Asset);
	TestTrue(TEXT("Model is not checked"), !Good.HasErrors() && Good.Num(ERailwayCheckKind::NotChecked) == 1 && Good.Has(TEXT("MeshDimensions"), TEXT("Meshes[0].Mesh")));
	Asset->Meshes.Add(FRailwayTurnoutMesh(Asset->Meshes[0]));
	CheckRejected(*this, Asset, TEXT("Meshes[1].Component"));
	Asset->Meshes.Reset();

	const auto Reject = [this, Asset](double& Value, const TCHAR* Field, std::initializer_list<double> Bad)
	{
		const double Before = Value;
		for (const double B : Bad)
		{
			Value = B;
			CheckRejected(*this, Asset, Field);
		}
		Value = Before;
	};
	const double NaN = std::numeric_limits<double>::quiet_NaN(), Inf = std::numeric_limits<double>::infinity();
	Reject(Asset->AngleRadians, TEXT("AngleRadians"), {0, -0.1, 1.6, NaN, Inf});
	Reject(Asset->GaugeMeters, TEXT("GaugeMeters"), {0, -1, NaN});
	Reject(Asset->LeadLengthMeters, TEXT("LeadLengthMeters"), {-1, -0.5, NaN});
	Reject(Asset->HeadWidthMeters, TEXT("HeadWidthMeters"), {-0.06, NaN});
	Reject(Asset->BladeTopDrop.DepthMeters, TEXT("BladeTopDrop.DepthMeters"), {-0.01, Inf});
	Reject(Asset->CheckRailRaiseMeters, TEXT("CheckRailRaiseMeters"), {NaN});
	Reject(Asset->Timbers[0].LengthMeters, TEXT("Timbers[0].LengthMeters"), {0, NaN});
	Reject(Asset->CheckRailDiverging.FlareLengthMeters, TEXT("CheckRailDiverging.FlareLengthMeters"), {-1, -2});
	Asset->LeadLengthMeters = Asset->DivergingLegMeters = 0;
	CheckRoundTrip(*this, Asset); // 0 is a real length

	// A pivoted blade needs no bending zone.
	Asset->HeelLengthMeters = 0;
	CheckRejected(*this, Asset, TEXT("HeelLengthMeters"));
	Asset->HeelType = ERailwayBladeHeel::Pivoted;
	CheckRoundTrip(*this, Asset);

	// Names of a newer SDK are loaded as numbers behind the last value.
	Asset->Kind = static_cast<ERailwayTurnoutKind>(1);
	TestTrue(TEXT("Unknown kind is not supported"), Findings(Asset).Num(ERailwayCheckKind::Unsupported) == 1);
	CheckRejected(*this, Asset, TEXT("Kind"));
	Asset->Kind = ERailwayTurnoutKind::Simple;

	Asset->Provenance.bSynthetic = false;
	CheckRejected(*this, Asset, TEXT("Provenance.Source"));
	Asset->Provenance.bSynthetic = true;
	Asset->SchemaVersion = 3;
	CheckRejected(*this, Asset, TEXT("SchemaVersion"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayStationDefinitionTest, "Railway.Definitions.Station",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayStationDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayStationDefinition>();
	Asset->PositionMeters = FVector(100000.123456789, 0.0, -2.0);
	Asset->Platforms.Emplace(FSoftObjectPath(TEXT("/Game/Test/Platform.Platform")));
	CheckRoundTrip(*this, Asset);

	Asset->Platforms.AddDefaulted();
	CheckRejected(*this, Asset, TEXT("Platform"));
	Asset->Platforms.Pop();
	Asset->PositionMeters.X = std::numeric_limits<double>::quiet_NaN();
	CheckRejected(*this, Asset, TEXT("Position"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPlatformDefinitionTest, "Railway.Definitions.Platform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayPlatformDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayPlatformDefinition>();
	Asset->LengthMeters = 3.0;
	Asset->WidthMeters = 1.0;
	Asset->HeightMeters = 0.4;
	Asset->LateralOffsetMeters = -2.0;
	Asset->AnchorPointsMeters.Emplace(1.0, 0.0, 0.4);
	CheckRoundTrip(*this, Asset);

	Asset->WidthMeters = -1.0;
	CheckRejected(*this, Asset, TEXT("Width"));
	Asset->WidthMeters = 1.0;
	Asset->AnchorPointsMeters[0].Z = std::numeric_limits<double>::infinity();
	CheckRejected(*this, Asset, TEXT("Anchor"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayVehicleDefinitionTest, "Railway.Definitions.Vehicle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayVehicleDefinitionTest::RunTest(const FString&)
{
	auto* Asset = MakeDefinition<URailwayVehicleDefinition>();
	Asset->VehicleType = TEXT("Fixture");
	Asset->MassKilograms = 5.0;
	Asset->LengthMeters = 3.0;
	Asset->WidthMeters = 2.0;
	Asset->HeightMeters = 1.0;
	Asset->GaugeMeters = 1.0;
	CheckRoundTrip(*this, Asset);

	Asset->GaugeMeters = -1.0;
	CheckRejected(*this, Asset, TEXT("Gauge"));
	Asset->GaugeMeters = 1.0;
	Asset->MassKilograms = std::numeric_limits<double>::quiet_NaN();
	CheckRejected(*this, Asset, TEXT("Mass"));
	Asset->MassKilograms = 5.0;
	Asset->DefinitionId = NAME_None;
	CheckRejected(*this, Asset, TEXT("DefinitionId"));
	Asset->DefinitionId = TEXT("NewId");
	Asset->DisplayName = FText::GetEmpty();
	CheckRejected(*this, Asset, TEXT("DisplayName"));
	Asset->DisplayName = FText::FromString(TEXT("Name"));
	Asset->SchemaVersion = 2;
	CheckRejected(*this, Asset, TEXT("SchemaVersion"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayOriginProtectionTest, "Railway.Definitions.OriginProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayOriginProtectionTest::RunTest(const FString&)
{
	const auto* Defaults = GetDefault<URailwayGeoDefinition>();
	TestTrue(TEXT("Frozen defaults"), Defaults->SchemaVersion == 2 && !Defaults->bOriginLocked &&
		Defaults->bHasGeographicReference && Defaults->RouteProjectionScaleFactor == 1.0 &&
		Defaults->RouteProjectionScaleMode == ERailwayRouteProjectionScaleMode::Ellipsoid &&
		Defaults->OriginHeightSource == ERailwayOriginHeightSource::Unknown &&
		Defaults->LatitudeDegrees == 0 && Defaults->LongitudeDegrees == 0 &&
		Defaults->ElevationMeters == 0 && Defaults->HeadingRadians == 0 &&
		Defaults->GeographicCrs.Kind == ERailwayCrsKind::None && Defaults->VerticalCrs.Kind == ERailwayCrsKind::None);
	auto* Local = MakeDefinition<URailwayGeoDefinition>();
	Local->bHasGeographicReference = false;
	Local->LatitudeDegrees = 100;
	TestTrue(TEXT("Lock local route"), Local->LockOrigin());
	CheckRoundTrip(*this, Local);
	Local->HeadingRadians = 0.123;
	CheckRejected(*this, Local, TEXT("OriginGroupHash"));
	TestFalse(TEXT("Refuse to bless modified locked value"), Local->LockOrigin());

	auto* Legacy = MakeDefinition<URailwayGeoDefinition>();
	Legacy->CRS_DEPRECATED = TEXT("EPSG:1234");
	Legacy->VerticalDatum_DEPRECATED = TEXT(" EPSG:5678");
	Legacy->MigrateSchemaOne();
	TestTrue(TEXT("Exact token only"), Legacy->bOriginLocked &&
		Legacy->ReferenceProjectedCrs.Resolution == ERailwayCrsResolution::MigratedFromToken &&
		Legacy->ReferenceProjectedCrs.Kind == ERailwayCrsKind::None &&
		Legacy->VerticalCrs.Resolution == ERailwayCrsResolution::Unresolved &&
		Legacy->LegacyVerticalDatumText == TEXT(" EPSG:5678"));
	CheckRejected(*this, Legacy, TEXT("GeographicCrs"));
	FRailwayCrsReference Horizontal;
	Horizontal.Authority = TEXT("TEST");
	Horizontal.Code = TEXT("Horizontal");
	Horizontal.Kind = ERailwayCrsKind::Geographic2D;
	Horizontal.Resolution = ERailwayCrsResolution::AssignedByUser;
	auto Vertical = Horizontal;
	Vertical.Code = TEXT("Vertical");
	Vertical.Kind = ERailwayCrsKind::Vertical;
	Vertical.HeightKind = ERailwayHeightKind::Normal;
	const FString Hash = Legacy->OriginGroupHash;
	TestTrue(TEXT("Resolve while locked"), Legacy->ResolveCrs(Horizontal, Vertical) && Hash != Legacy->OriginGroupHash);
	TestFalse(TEXT("Prevent reassignment"), Legacy->ResolveCrs(Horizontal, Vertical));
	CheckRoundTrip(*this, Legacy);
#if WITH_EDITORONLY_DATA
	auto* Source = MakeDefinition<URailwayGeoSourceDefinition>();
	auto& File = Source->Files.AddDefaulted_GetRef();
	File.Sha256 = FString::ChrN(64, '0');
	for (const TCHAR* Path : { TEXT(""), TEXT("/absolute"), TEXT("x/../y"), TEXT("C:/x"), TEXT("x\\y"), TEXT("//host/x") })
	{
		File.RelativePath = Path;
		CheckRejected(*this, Source, TEXT("RelativePath"));
	}
#endif
	return true;
}

#endif

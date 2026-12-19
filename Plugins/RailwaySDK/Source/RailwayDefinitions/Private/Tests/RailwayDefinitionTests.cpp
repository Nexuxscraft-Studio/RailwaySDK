#include "RailwayDefinitions.h"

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
	CheckRoundTrip(*this, Asset);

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
	Asset->CRS = TEXT("Synthetic");
	Asset->VerticalDatum = TEXT("Local");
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
	auto* Asset = MakeDefinition<URailwayTurnoutDefinition>();
	Asset->TurnoutType = TEXT("Test");
	Asset->LengthMeters = 2.0;
	Asset->RadiusMeters = 7.0;
	Asset->AngleRadians = 0.25;
	CheckRoundTrip(*this, Asset);

	Asset->AngleRadians = 0.0;
	CheckRejected(*this, Asset, TEXT("Angle"));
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

#endif

#include "RailwayMath.h"
#include "RailwaySimulation.h"
#include "RailwayLogging.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <type_traits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayUnitsTest, "Railway.Core.Units",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayUnitsTest::RunTest(const FString&)
{
	using namespace Railway::Units;
	static_assert(!std::is_convertible_v<FMeters, FUnrealCentimeters>);
	static_assert(!std::is_convertible_v<double, FRadians>);
	TestEqual(TEXT("UnrealCentimeters"), ToUnrealCentimeters(FMeters(1.25)).Value, 125.0, 1e-12);
	TestEqual(TEXT("Meters"), ToMeters(FUnrealCentimeters(125)).Value, 1.25, 1e-12);
	TestEqual(TEXT("KilometersPerHour"), ToKilometersPerHour(FMetersPerSecond(10)).Value, 36.0, 1e-12);
	TestEqual(TEXT("MetersPerSecond"), ToMetersPerSecond(FKilometersPerHour(36)).Value, 10.0, 1e-12);
	TestEqual(TEXT("Degrees"), ToDegrees(FRadians(3.141592653589793)).Value, 180.0, 1e-12);
	TestEqual(TEXT("Radians"), ToRadians(FDegrees(180)).Value, 3.141592653589793, 1e-12);
	TestEqual(TEXT("Tonnes"), ToTonnes(FKilograms(1250)).Value, 1.25, 1e-12);
	TestEqual(TEXT("Kilograms"), ToKilograms(FTonnes(1.25)).Value, 1250.0, 1e-12);
	TestEqual(TEXT("Kilonewtons"), ToKilonewtons(FNewtons(3500)).Value, 3.5, 1e-12);
	TestEqual(TEXT("Newtons"), ToNewtons(FKilonewtons(3.5)).Value, 3500.0, 1e-12);
	const FMeters Distance(-1234567.890123);
	TestEqual(TEXT("Large signed round trip"), ToMeters(ToUnrealCentimeters(Distance)).Value, Distance.Value, 1e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPrecisionTest, "Railway.Core.Precision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayPrecisionTest::RunTest(const FString&)
{
	using Railway::Units::FRadians;
	TestEqual(TEXT("Sinc limit"), Railway::Math::Sinc(FRadians(0)), 1.0, 1e-15);
	TestEqual(TEXT("Cosc near zero"), Railway::Math::Cosc(FRadians(-1e-10)), -5e-11, 1e-24);
	TestEqual(TEXT("Sinc small"), Railway::Math::Sinc(FRadians(0.0001)), 0.9999999983333333, 1e-15);
	TestEqual(TEXT("Cosc pi"), Railway::Math::Cosc(FRadians(std::numbers::pi)), 2.0 / std::numbers::pi, 1e-15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFrameTimesTest, "Railway.Core.FrameTimes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayFrameTimesTest::RunTest(const FString&)
{
	UE_LOG(LogRailwaySimulation, Log, TEXT("Testing fixed-step simulation"));
	for (int FPS : {17, 30, 60, 144})
	{
		Railway::FFixedStepSimulation Clock;
		int Steps = 0;
		for (int Frame = 0; Frame < FPS * 60; ++Frame)
		{
			Steps += Clock.Advance(1.0 / FPS);
		}
		TestEqual(FString::Printf(TEXT("Steps at %d FPS"), FPS), Steps, 6000);
		TestTrue(TEXT("Counter"), Clock.GetStepCount() == 6000);
		TestEqual(TEXT("Elapsed"), Clock.GetSimulationTimeSeconds(), 60.0, 1e-10);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLifecycleTest, "Railway.Core.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayLifecycleTest::RunTest(const FString&)
{
	Railway::FFixedStepSimulation Clock;
	TestTrue(TEXT("Configure"), Clock.Configure(50.0, 3));
	TestEqual(TEXT("Catch-up limit"), Clock.Advance(0.205), 3);
	TestEqual(TEXT("Dropped whole steps"), Clock.GetSimulationTimeSeconds(), 0.06, 1e-12);
	Clock.Pause();
	TestEqual(TEXT("Paused"), Clock.Advance(1.0), 0);
	TestEqual(TEXT("Fraction preserved"), Clock.GetAccumulatorSeconds(), 0.005, 1e-12);
	Clock.Resume();
	TestEqual(TEXT("Resume"), Clock.Advance(0.015), 1);
	Clock.Advance(0.009);
	Clock.Pause();
	Clock.Reset();
	TestFalse(TEXT("Running"), Clock.IsPaused());
	TestTrue(TEXT("Counter cleared"), Clock.GetStepCount() == 0);
	TestEqual(TEXT("Time cleared"), Clock.GetSimulationTimeSeconds(), 0.0, 1e-12);
	TestEqual(TEXT("Fraction cleared"), Clock.GetAccumulatorSeconds(), 0.0, 1e-12);
	TestEqual(TEXT("Frequency retained"), Clock.GetStepSeconds(), 0.02, 1e-12);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayInvalidInputsTest, "Railway.Core.InvalidInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayInvalidInputsTest::RunTest(const FString&)
{
	Railway::FFixedStepSimulation Clock;
	Clock.Advance(0.014);
	for (double Value : {-1.0, 0.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
	{
		TestFalse(TEXT("Invalid frequency"), Clock.Configure(Value));
		TestEqual(TEXT("No advance"), Clock.Advance(Value), 0);
	}
	TestFalse(TEXT("Elapsed time would overflow"), Clock.Configure(1e-300));
	TestFalse(TEXT("Invalid limit"), Clock.Configure(50.0, 0));
	TestEqual(TEXT("State preserved"), Clock.Advance(0.006), 1);
	TestTrue(TEXT("Counter preserved"), Clock.GetStepCount() == 2);
	return true;
}

#endif

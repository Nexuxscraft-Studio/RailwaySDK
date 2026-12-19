#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "TrackProfileCases.h"

namespace Railway::Track::Tests
{
static auto ProfileReporter(FAutomationTestBase& Test)
{
	return [&Test](const char* Label, double Actual, double Expected, double Tolerance)
	{
		const double Error = std::abs(Actual - Expected);
		if (!(Error <= Tolerance))
		{
			Test.AddError(FString::Printf(TEXT("%s actual %.17g expected %.17g error %.17g tolerance %.17g"),
				ANSI_TO_TCHAR(Label), Actual, Expected, Error, Tolerance));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProfileReferenceTest, "Railway.Track.Profile.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProfileReferenceTest::RunTest(const FString&)
{
	ProfileReference(ProfileReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProfileTableTest, "Railway.Track.Profile.Table",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProfileTableTest::RunTest(const FString&)
{
	ProfileTable(ProfileReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProfileInverseTest, "Railway.Track.Profile.Inverse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProfileInverseTest::RunTest(const FString&)
{
	ProfileInverse(ProfileReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProfileValidationTest, "Railway.Track.Profile.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProfileValidationTest::RunTest(const FString&)
{
	ProfileValidation(ProfileReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProfileRangeTest, "Railway.Track.Profile.Range",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProfileRangeTest::RunTest(const FString&)
{
	ProfileRange(ProfileReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProfilePrecisionTest, "Railway.Track.Profile.Precision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProfilePrecisionTest::RunTest(const FString&)
{
	ProfilePrecision(ProfileReporter(*this));
	return !HasAnyErrors();
}

}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "CantFrameTests.inl"

namespace Railway::Track::Tests
{
static auto CantReporter(FAutomationTestBase& Test)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackCantFrameReferenceTest, "Railway.Track.CantFrame.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackCantFrameReferenceTest::RunTest(const FString&)
{
	CantFrameReference(CantReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackCantFrameSweepTest, "Railway.Track.CantFrame.Sweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackCantFrameSweepTest::RunTest(const FString&)
{
	CantFrameSweep(CantReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackCantFrameValidationTest, "Railway.Track.CantFrame.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackCantFrameValidationTest::RunTest(const FString&)
{
	CantFrameValidation(CantReporter(*this));
	return !HasAnyErrors();
}

}
#endif

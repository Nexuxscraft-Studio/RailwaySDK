#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AlignmentBuilderTests.inl"
#include "BuilderNumericTests.inl"
#include "ProjectionTests.inl"

namespace Railway::Track::Tests
{
static auto BuilderReporter(FAutomationTestBase& Test)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackProjectionReferenceTest, "Railway.Track.Projection.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackProjectionReferenceTest::RunTest(const FString&)
{
	ProjectionReference(BuilderReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBuilderReferenceTest, "Railway.Track.Builder.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBuilderReferenceTest::RunTest(const FString&)
{
	BuilderReference(BuilderReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBuilderValidationTest, "Railway.Track.Builder.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBuilderValidationTest::RunTest(const FString&)
{
	BuilderValidation(BuilderReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBuilderLongChainTest, "Railway.Track.Builder.LongChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBuilderLongChainTest::RunTest(const FString&)
{
	BuilderLongChain(BuilderReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBuilderExtremeGradesTest, "Railway.Track.Builder.ExtremeGrades",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBuilderExtremeGradesTest::RunTest(const FString&)
{
	BuilderExtremeGrades(BuilderReporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBuilderNonFiniteTest, "Railway.Track.Builder.NonFinite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBuilderNonFiniteTest::RunTest(const FString&)
{
	BuilderNonFinite(BuilderReporter(*this));
	return !HasAnyErrors();
}

}
#endif

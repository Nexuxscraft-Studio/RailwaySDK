#include "TrackFoundationCases.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "TrackStraightCases.h"
#include "TrackArcCases.h"
#include "TrackClothoidCases.h"
#include "ReviewReferenceTests.inl"
#include "BoundaryReviewTests.inl"

namespace Railway::Track::Tests
{
static auto Reporter(FAutomationTestBase& Test)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBasisTest, "Railway.Track.Foundation.Basis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBasisTest::RunTest(const FString&)
{
	Basis(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackCantTest, "Railway.Track.Foundation.Cant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackCantTest::RunTest(const FString&)
{
	Cant(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackReverseTest, "Railway.Track.Foundation.Reverse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackReverseTest::RunTest(const FString&)
{
	Reverse(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackQuadratureTest, "Railway.Track.Foundation.Quadrature",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackQuadratureTest::RunTest(const FString&)
{
	Quadrature(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackInvalidTest, "Railway.Track.Foundation.Invalid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackInvalidTest::RunTest(const FString&)
{
	Invalid(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackStraightReferenceTest, "Railway.Track.Straight.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackStraightReferenceTest::RunTest(const FString&)
{
	StraightReference(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackStraightBoundariesTest, "Railway.Track.Straight.Boundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackStraightBoundariesTest::RunTest(const FString&)
{
	StraightBoundaries(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackStraightInvalidTest, "Railway.Track.Straight.Invalid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackStraightInvalidTest::RunTest(const FString&)
{
	StraightInvalid(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackStraightLookupTest, "Railway.Track.Straight.Lookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackStraightLookupTest::RunTest(const FString&)
{
	StraightLookup(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackArcReferenceTest, "Railway.Track.Arc.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackArcReferenceTest::RunTest(const FString&)
{
	ArcReference(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackArcSmallTest, "Railway.Track.Arc.Small",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackArcSmallTest::RunTest(const FString&)
{
	ArcSmall(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackArcIntegrationTest, "Railway.Track.Arc.Integration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackArcIntegrationTest::RunTest(const FString&)
{
	ArcIntegration(Reporter(*this));
	return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackClothoidReferenceTest, "Railway.Track.Clothoid.Reference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackClothoidReferenceTest::RunTest(const FString&)
{
	ClothoidReference(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackClothoidContinuityTest, "Railway.Track.Clothoid.Continuity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackClothoidContinuityTest::RunTest(const FString&)
{
	ClothoidContinuity(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackClothoidIntegrationTest, "Railway.Track.Clothoid.Integration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackClothoidIntegrationTest::RunTest(const FString&)
{
	ClothoidIntegration(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackClothoidReviewReferenceTest, "Railway.Track.Review.ClothoidReviewReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackClothoidReviewReferenceTest::RunTest(const FString&)
{
	ClothoidReviewReference(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackClothoidReviewCoordinatesTest, "Railway.Track.Review.ClothoidReviewCoordinates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackClothoidReviewCoordinatesTest::RunTest(const FString&)
{
	ClothoidReviewCoordinates(Reporter(*this));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackBoundaryReviewTest, "Railway.Track.Review.BoundaryReview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackBoundaryReviewTest::RunTest(const FString&)
{
	BoundaryReview(Reporter(*this));
	return !HasAnyErrors();
}

}
#endif

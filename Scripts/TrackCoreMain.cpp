#include "TrackFoundationCases.h"
#include "TrackStraightCases.h"
#include "TrackArcCases.h"
#include "TrackClothoidCases.h"
#include "ReviewReferenceTests.inl"
#include "BoundaryReviewTests.inl"
#include "TrackProfileCases.h"
#include "CantFrameTests.inl"
#include "AlignmentBuilderTests.inl"
#include "BuilderNumericTests.inl"
#include "ProjectionTests.inl"
#include <cstdio>

int main()
{
	using namespace Railway::Track::Tests;
	int Failures = 0;
	auto Near = [&](const char* Label, double Actual, double Expected, double Tolerance)
	{
		const double Error = std::abs(Actual - Expected);
		if (!(Error <= Tolerance))
		{
			std::fprintf(stderr, "%s actual %.17g expected %.17g error %.17g tolerance %.17g\n",
				Label, Actual, Expected, Error, Tolerance);
			++Failures;
		}
	};
	Basis(Near);
	Cant(Near);
	Reverse(Near);
	Quadrature(Near);
	Invalid(Near);
	StraightReference(Near);
	StraightBoundaries(Near);
	StraightInvalid(Near);
	StraightLookup(Near);
	ArcReference(Near);
	ArcSmall(Near);
	ArcIntegration(Near);
	ClothoidReference(Near);
	ClothoidContinuity(Near);
	ClothoidIntegration(Near);
	ClothoidReviewReference(Near);
	ClothoidReviewCoordinates(Near);
	BoundaryReview(Near);
	ProfileReference(Near);
	ProfileTable(Near);
	ProfileInverse(Near);
	ProfileValidation(Near);
	ProfileRange(Near);
	ProfilePrecision(Near);
	CantFrameReference(Near);
	CantFrameSweep(Near);
	CantFrameValidation(Near);
	BuilderReference(Near);
	ProjectionReference(Near);
	BuilderValidation(Near);
	BuilderLongChain(Near);
	BuilderExtremeGrades(Near);
	BuilderNonFinite(Near);
	std::printf("TrackCore: %d failures\n", Failures);
	return Failures ? 1 : 0;
}

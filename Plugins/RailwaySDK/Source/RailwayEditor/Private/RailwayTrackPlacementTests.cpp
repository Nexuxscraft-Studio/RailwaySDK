#if WITH_DEV_AUTOMATION_TESTS
// Mathematics of the track placement. The cases also compile without the engine.
#include "Misc/AutomationTest.h"
#include "Tests/TrackPlacementCases.inl"

namespace RailwayPlacementTest
{
using FCase = void (*)(const Railway::Edit::Tests::FCheck&);
const TMap<FString, FCase>& Cases()
{
	using namespace Railway::Edit::Tests;
	static const TMap<FString, FCase> All = {{TEXT("Straights"), &Straights}, {TEXT("Curves"), &Curves}, {TEXT("Transitions"), &Transitions}, {TEXT("Joins"), &Joins}, {TEXT("Heights"), &Heights},
		{TEXT("Cants"), &Cants}, {TEXT("Appends"), &Appends}, {TEXT("Parallels"), &Parallels}, {TEXT("Fits"), &Fits}, {TEXT("Regressions"), &Regressions}};
	return All;
}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayPlacementTest, "Railway.Editor.Placement", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FRailwayPlacementTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const auto& Case : RailwayPlacementTest::Cases())
	{
		Names.Add(Case.Key);
		Commands.Add(Case.Key);
	}
	Names.Add(TEXT("Fuzz"));
	Commands.Add(TEXT("Fuzz"));
}
bool FRailwayPlacementTest::RunTest(const FString& Name)
{
	int32 Count = 0;
	const Railway::Edit::Tests::FCheck Check{[this, &Count](const std::string& What, double Actual, double Expected, double Tolerance)
	{
		++Count;
		if (!(FMath::Abs(Actual - Expected) <= Tolerance)) AddError(FString::Printf(TEXT("%s: %.12g, expected %.12g within %.3g"), UTF8_TO_TCHAR(What.c_str()), Actual, Expected, Tolerance));
	}};
	if (const auto* Case = RailwayPlacementTest::Cases().Find(Name)) (*Case)(Check);
	else
	{
		double Worst = 0;
		Railway::Edit::Tests::Fuzz(Check, 400, &Worst);
		AddInfo(FString::Printf(TEXT("Laid %d parts, %d parallels, %d refused; largest lateral error %.3f mm"), Railway::Edit::Tests::Counts[0], Railway::Edit::Tests::Counts[1], Railway::Edit::Tests::Counts[2], Worst * 1000));
	}
	return TestTrue(FString::Printf(TEXT("%d checks"), Count), Count >= 5);
}
#endif

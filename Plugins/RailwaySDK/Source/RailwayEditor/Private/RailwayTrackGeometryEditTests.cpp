#if WITH_DEV_AUTOMATION_TESTS
// Mathematics of changes of laid track. The cases also compile without the engine.
#include "Misc/AutomationTest.h"
#include "Tests/TrackGeometryEditCases.inl"

namespace RailwayGeometryEditTest
{
using FCase = void (*)(const Railway::Edit::Tests::FCheck&);
const TMap<FString, FCase>& Cases()
{
	using namespace Railway::Edit::Tests;
	static const TMap<FString, FCase> All = {{TEXT("Splits"), &Splits}, {TEXT("CutIntervals"), &CutIntervals}, {TEXT("JoinLimits"), &JoinLimits}, {TEXT("Reverses"), &Reverses}, {TEXT("Elements"), &Elements}, {TEXT("Drags"), &Drags}, {TEXT("ProfilePoints"), &ProfilePoints}, {TEXT("CantPoints"), &CantPoints}, {TEXT("FromGround"), &FromGround}, {TEXT("HardCuts"), &HardCuts}};
	return All;
}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayGeometryEditTest, "Railway.Editor.GeometryEdit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FRailwayGeometryEditTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const auto& Case : RailwayGeometryEditTest::Cases())
	{
		Names.Add(Case.Key);
		Commands.Add(Case.Key);
	}
	Names.Add(TEXT("RandomChanges"));
	Commands.Add(TEXT("RandomChanges"));
}
bool FRailwayGeometryEditTest::RunTest(const FString& Name)
{
	int32 Count = 0;
	const Railway::Edit::Tests::FCheck Check{[this, &Count](const std::string& What, double Actual, double Expected, double Tolerance)
	{
		++Count;
		if (!(FMath::Abs(Actual - Expected) <= Tolerance)) AddError(FString::Printf(TEXT("%s: %.12g, expected %.12g within %.3g"), UTF8_TO_TCHAR(What.c_str()), Actual, Expected, Tolerance));
	}};
	if (const auto* Case = RailwayGeometryEditTest::Cases().Find(Name)) (*Case)(Check);
	else
	{
		int Accepted = 0, Refused = 0;
		Railway::Edit::Tests::RandomChanges(Check, 150, &Accepted, &Refused);
		AddInfo(FString::Printf(TEXT("%d changes accepted, %d refused"), Accepted, Refused));
	}
	return TestTrue(FString::Printf(TEXT("%d checks"), Count), Count >= 5);
}
#endif

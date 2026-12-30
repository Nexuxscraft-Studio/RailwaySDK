#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "TurnoutTestList.h"

namespace Railway::Turnouts::Tests
{
namespace
{
class FAutomationReporter final : public FReporter
{
public:
	explicit FAutomationReporter(FAutomationTestBase& InTest) : Test(InTest) {}
	void Near(const std::string& Label, double Actual, double Expected, double Tolerance) override
	{
		const double Error = std::abs(Actual - Expected);
		if (!(Error <= Tolerance))
		{
			Test.AddError(FString::Printf(TEXT("%s actual %.17g expected %.17g error %.17g tolerance %.17g"),
				UTF8_TO_TCHAR(Label.c_str()), Actual, Expected, Error, Tolerance));
		}
	}
	void True(const std::string& Label, bool bValue) override
	{
		if (!bValue) Test.AddError(UTF8_TO_TCHAR(Label.c_str()));
	}

private:
	FAutomationTestBase& Test;
};
}
}

// The same cases as in the standalone program, one entry for each function.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayTurnoutCoreTest, "Railway.Turnouts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FRailwayTurnoutCoreTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	for (const Railway::Turnouts::Tests::FTurnoutTest& Test : Railway::Turnouts::Tests::K_Tests)
	{
		OutNames.Add(UTF8_TO_TCHAR(Test.Name));
		OutCommands.Add(UTF8_TO_TCHAR(Test.Name));
	}
}

bool FRailwayTurnoutCoreTest::RunTest(const FString& Name)
{
	Railway::Turnouts::Tests::FAutomationReporter Reporter(*this);
	for (const Railway::Turnouts::Tests::FTurnoutTest& Test : Railway::Turnouts::Tests::K_Tests)
	{
		if (Name == UTF8_TO_TCHAR(Test.Name))
		{
			Test.Run(Reporter);
			return !HasAnyErrors();
		}
	}
	AddError(FString::Printf(TEXT("Unknown turnout test %s"), *Name));
	return false;
}
#endif

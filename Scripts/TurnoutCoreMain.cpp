#include "TurnoutTestList.h"
#include <cstdio>
#include <fstream>
#include <iomanip>

// Runs every test, prints one line each and writes every compared value to TurnoutCoreValues.csv.
namespace
{
class FRecorder final : public Railway::Turnouts::Tests::FReporter
{
public:
	explicit FRecorder(std::ofstream& InFile) : File(InFile) {}
	void Near(const std::string& Label, double Actual, double Expected, double Tolerance) override
	{
		const double Error = std::abs(Actual - Expected);
		const bool bPassed = Error <= Tolerance;
		++Values;
		File << Test << ',' << '"' << Label << '"' << ',' << std::setprecision(17) << Expected << ',' << Actual << ','
			<< std::setprecision(3) << Error << ',' << (Expected != 0 ? Error / std::abs(Expected) : 0) << ',' << Tolerance << ','
			<< (bPassed ? "passed" : "FAILED") << '\n';
		if (Tolerance > 0 && Error / Tolerance > Share) { Share = Error / Tolerance; Worst = Error; Limit = Tolerance; Where = Label; }
		if (bPassed) return;
		++Failures;
		std::fprintf(stderr, "%s: %s actual %.17g expected %.17g error %.3g tolerance %.3g\n", Test, Label.c_str(), Actual, Expected, Error, Tolerance);
	}
	void True(const std::string& Label, bool bValue) override
	{
		++Conditions;
		if (bValue) return;
		++Failures;
		std::fprintf(stderr, "%s: %s\n", Test, Label.c_str());
	}

	std::ofstream& File;
	const char* Test = "";
	int Values = 0, Conditions = 0, Failures = 0;
	double Share = 0, Worst = 0, Limit = 0;
	std::string Where;
};
}

int main()
{
	std::ofstream File("TurnoutCoreValues.csv");
	File << "test,value,expected,calculated,absolute difference,relative difference,tolerance,result\n";
	int Failed = 0, Values = 0, Conditions = 0, Count = 0;
	for (const auto& Test : Railway::Turnouts::Tests::K_Tests)
	{
		FRecorder Recorder(File);
		Recorder.Test = Test.Name;
		Test.Run(Recorder);
		++Count;
		Failed += Recorder.Failures > 0;
		Values += Recorder.Values;
		Conditions += Recorder.Conditions;
		std::printf("%-28s %s  %5d values, %5d conditions", Test.Name, Recorder.Failures ? "FAILED" : "passed", Recorder.Values, Recorder.Conditions);
		if (Recorder.Limit > 0) std::printf("; closest to its limit: %s, %.2e of %.0e", Recorder.Where.c_str(), Recorder.Worst, Recorder.Limit);
		std::printf("\n");
	}
	std::printf("TurnoutCore: %d of %d tests passed, %d values and %d conditions\n", Count - Failed, Count, Values, Conditions);
	return Failed ? 1 : 0;
}

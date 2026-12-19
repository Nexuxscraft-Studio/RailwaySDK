#pragma once

#include <cmath>
#include <cstdint>
#include <limits>

namespace Railway
{
/** Standalone clock. The caller runs one update of GetStepSeconds() per returned step. */
class FFixedStepSimulation
{
public:
	/** Start a fresh timeline on success. Invalid settings leave the clock untouched. */
	bool Configure(double InFrequencyHz, int InMaxSteps = 8)
	{
		if (!std::isfinite(InFrequencyHz) || InFrequencyHz <= 0.0 || InMaxSteps <= 0)
		{
			return false;
		}

		const double Period = 1.0 / InFrequencyHz;
		if (!std::isfinite(Period) || Period <= 0.0 || Period > (std::numeric_limits<double>::max)() / 0x1p64)
		{
			return false;
		}

		FrequencyHz = InFrequencyHz;
		MaxSteps = InMaxSteps;
		Reset();
		return true;
	}

	/** Drop whole steps beyond the catch-up budget, preserving sub-step progress. */
	int Advance(double DeltaSeconds)
	{
		if (bPaused || !std::isfinite(DeltaSeconds) || DeltaSeconds <= 0.0)
		{
			return 0;
		}

		const double Incoming = DeltaSeconds * FrequencyHz;
		if (!std::isfinite(Incoming))
		{
			return 0;
		}

		// Split first so even a very large hitch cannot erase the previous fraction.
		double Whole;
		double Fraction = FractionalSteps + std::modf(Incoming, &Whole);
		// Allow for rounding at exact boundaries, e.g. 60 frames at 100 Hz.
		constexpr double Tolerance = 256.0 * std::numeric_limits<double>::epsilon();
		if (Fraction >= 1.0 - Tolerance)
		{
			Whole += 1.0;
			Fraction = Fraction < 1.0 ? 0.0 : Fraction - 1.0;
		}

		const int Steps = Whole >= MaxSteps ? MaxSteps : static_cast<int>(Whole);
		if (StepCount > (std::numeric_limits<std::uint64_t>::max)() - static_cast<std::uint64_t>(Steps))
		{
			return 0;
		}
		StepCount += static_cast<std::uint64_t>(Steps);
		FractionalSteps = Fraction;
		return Steps;
	}

	void Pause() { bPaused = true; }
	void Resume() { bPaused = false; }
	bool IsPaused() const { return bPaused; }

	/** Resume at time zero with the current frequency and catch-up budget. */
	void Reset()
	{
		StepCount = 0;
		FractionalSteps = 0.0;
		bPaused = false;
	}

	std::uint64_t GetStepCount() const { return StepCount; }
	double GetStepSeconds() const { return 1.0 / FrequencyHz; }
	double GetSimulationTimeSeconds() const { return static_cast<double>(StepCount) / FrequencyHz; }
	double GetAccumulatorSeconds() const { return FractionalSteps / FrequencyHz; }

private:
	double FrequencyHz = 100.0;
	double FractionalSteps = 0.0;
	std::uint64_t StepCount = 0;
	int MaxSteps = 8;
	bool bPaused = false;
};
}

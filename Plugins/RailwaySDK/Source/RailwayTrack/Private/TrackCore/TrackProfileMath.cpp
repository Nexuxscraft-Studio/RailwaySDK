#include "TrackCore/TrackProfileMath.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track::ProfileMath
{
double Elevation(const FProfileElement& E, double U)
{
	return E.StartElevation + U * (E.StartGrade + 0.5 * E.GradeRate * U);
}

double Grade(const FProfileElement& E, double U)
{
	return E.StartGrade + E.GradeRate * U;
}

double Curvature(const FProfileElement& E, double U)
{
	const double G = Grade(E, U);
	const double Q = 1.0 + G * G;
	return E.GradeRate / (Q * std::sqrt(Q));
}

double Pitch(const FProfileElement& E, double U)
{
	return std::atan(Grade(E, U));
}

static double DistanceRate(double G)
{
	return std::sqrt(1.0 + G * G);
}

double Distance(const FProfileElement& E, double U)
{
	if (E.GradeRate == 0.0)
		return U * DistanceRate(E.StartGrade);

	// GL-6 avoids subtracting nearly equal antiderivatives for tiny grade changes.
	const double Half = 0.5 * U;
	double Sum = 0.0;
	for (std::size_t I = 0; I < K_GL6Nodes.size(); ++I)
	{
		const double V = Half * (1.0 + K_GL6Nodes[I]);
		Sum += K_GL6Weights[I] * DistanceRate(Grade(E, V));
	}
	return Half * Sum;
}

static TTrackResult<double> InverseImpl(const FProfileElement& E, double LocalDistance, int Limit)
{
	double Low = 0.0;
	double High = E.Length;
	double U = std::clamp(LocalDistance / DistanceRate(E.StartGrade), Low, High);
	if (E.GradeRate == 0.0)
		return {U, ETrackStatus::Ok};

	// Keep the arithmetic local even when the absolute station is large.
	for (int I = 0; I < std::min(Limit, K_DistanceIterationLimit); ++I)
	{
		const double Residual = Distance(E, U) - LocalDistance;
		const double Step = Residual / DistanceRate(Grade(E, U));
		const double Next = U - Step;
		if (std::abs(Step) <= K_DistanceInverseTolerance * std::max(1.0, E.StartStation.Value + U))
			return {std::clamp(Next, Low, High), ETrackStatus::Ok};

		if (Residual < 0.0)
			Low = U;
		else
			High = U;
		U = Next > Low && Next < High ? Next : Low + 0.5 * (High - Low);
	}
	return {U, ETrackStatus::NotConverged};
}

TTrackResult<double> Inverse(const FProfileElement& E, double LocalDistance)
{
	return InverseImpl(E, LocalDistance, K_DistanceIterationLimit);
}

#if (defined(WITH_DEV_AUTOMATION_TESTS) && WITH_DEV_AUTOMATION_TESTS) || defined(RAILWAYTRACK_STANDALONE_TESTS)
TTrackResult<double> InverseForTest(const FProfileElement& E, double LocalDistance, int Limit)
{
	return InverseImpl(E, LocalDistance, Limit);
}
#endif
}

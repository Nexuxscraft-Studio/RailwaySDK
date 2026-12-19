#include "TrackProfileBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <cmath>
#include <limits>
#include <utility>

namespace Railway::Track
{
EProfileError BuildProfile(std::span<const FProfilePointDesc> Points, FStation Length,
	double MaxGradeBreak, std::vector<FProfileElement>& Out)
{
	if (Points.size() < 2 || Points.size() > (std::numeric_limits<std::int32_t>::max)() / 2)
	{
		return EProfileError::MissingData;
	}
	if (!std::isfinite(Length.Value) || !std::isfinite(MaxGradeBreak)) return EProfileError::NonFinite;
	if (Length.Value <= 0) return EProfileError::NonPositiveLength;
	if (MaxGradeBreak < 0) return EProfileError::InvalidPolicy;

	for (std::size_t I = 0; I < Points.size(); ++I)
	{
		const auto& P = Points[I];
		if (!std::isfinite(P.Station) || !std::isfinite(P.Elevation) || !std::isfinite(P.VerticalCurveLength))
		{
			return EProfileError::NonFinite;
		}
		if (P.VerticalCurveLength < 0) return EProfileError::InvalidCurveLength;
		if (I && P.Station <= Points[I - 1].Station) return EProfileError::NonMonotonicStations;
	}
	if (Points.front().VerticalCurveLength != 0 || Points.back().VerticalCurveLength != 0)
	{
		return EProfileError::InvalidCurveLength;
	}
	const double Tolerance = K_StationAbsoluteTolerance + K_StationRelativeTolerance * Length.Value;
	if (Points.front().Station != 0 || std::abs(Points.back().Station - Length.Value) > Tolerance)
	{
		return EProfileError::ProfileCoverage;
	}

	std::vector<FProfileElement> Elements;
	Elements.reserve(Points.size() * 2 - 3);
	double Incoming = 0;
	for (std::size_t I = 0; I + 1 < Points.size(); ++I)
	{
		const auto& P = Points[I];
		const auto& Q = Points[I + 1];
		// Snap the accepted final station before computing either grade or extent.
		const double NextStation = I + 2 == Points.size() ? Length.Value : Q.Station;
		if (NextStation <= P.Station) return EProfileError::NonMonotonicStations;
		const double Grade = (Q.Elevation - P.Elevation) / (NextStation - P.Station);
		if (std::abs(Grade) >= 0.5) return EProfileError::GradeSanity;

		const double Half = 0.5 * P.VerticalCurveLength;
		const double Begin = P.Station - Half;
		const double End = P.Station + Half;
		const double NextBegin = NextStation - 0.5 * Q.VerticalCurveLength;
		if (End > NextBegin) return EProfileError::VerticalCurveOverlap;
		const double Delta = Grade - Incoming;
		if (P.VerticalCurveLength > 0)
		{
			if (!(Begin < P.Station && P.Station < End)) return EProfileError::InvalidCurveLength;
			const double Rate = Delta / P.VerticalCurveLength;
			if (!std::isfinite(Rate)) return EProfileError::NonFinite;
			Elements.push_back({FStation(Begin), P.VerticalCurveLength, P.Elevation - Incoming * Half,
				Incoming, Rate, {}});
		}
		else if (I && std::abs(Delta) > MaxGradeBreak)
		{
			return EProfileError::GradeBreak;
		}
		// Touching curves have no intervening tangent. Anchor every height at its own PVI.
		if (End < NextBegin)
		{
			Elements.push_back({FStation(End), NextBegin - End, P.Elevation + Grade * Half, Grade, 0, {}});
		}
		Incoming = Grade;
	}
	Out = std::move(Elements);
	return EProfileError::None;
}
}

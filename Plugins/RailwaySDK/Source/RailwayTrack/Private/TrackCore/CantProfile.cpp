#include "TrackCore/CantProfile.h"
#include "TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <cmath>
#include <limits>
#include <utility>

namespace Railway::Track
{
ECantError BuildCant(std::span<const FCantPointDesc> Points, FStation Length,
	FTrackGaugeDesc Gauge, ECantPivot Pivot, std::vector<FCantInterval>& Out)
{
	if (Points.size() < 2 || Points.size() - 1 > (std::numeric_limits<std::int32_t>::max)())
	{
		return ECantError::MissingData;
	}
	const double Width = Gauge.CantReferenceWidth;
	if (!std::isfinite(Length.Value) || !std::isfinite(Width) || !std::isfinite(Gauge.Gauge)
		|| !std::isfinite(Gauge.GaugeMeasurementDepth)) return ECantError::NonFinite;
	if (Length.Value <= 0) return ECantError::NonPositiveLength;
	if (Pivot != ECantPivot::Centerline && Pivot != ECantPivot::LowRail) return ECantError::InvalidPivot;
	if (Width <= 0) return ECantError::CantExceedsWidth;
	if (Gauge.Gauge <= 0 || Width <= Gauge.Gauge || Gauge.GaugeMeasurementDepth < 0)
	{
		return ECantError::GaugeParameters;
	}

	for (std::size_t I = 0; I < Points.size(); ++I)
	{
		const auto& P = Points[I];
		if (!std::isfinite(P.Station) || !std::isfinite(P.Cant)) return ECantError::NonFinite;
		if (P.RampToNext != ECantRampShape::Linear) return ECantError::InvalidRampShape;
		if (std::abs(P.Cant) >= Width) return ECantError::CantExceedsWidth;
		if (I && P.Station <= Points[I - 1].Station) return ECantError::NonMonotonicStations;
	}
	const double Tolerance = K_StationAbsoluteTolerance + K_StationRelativeTolerance * Length.Value;
	if (Points.front().Station != 0 || std::abs(Points.back().Station - Length.Value) > Tolerance)
	{
		return ECantError::CantCoverage;
	}

	std::vector<FCantInterval> Intervals;
	Intervals.reserve(Points.size() - 1);
	for (std::size_t I = 1; I < Points.size(); ++I)
	{
		const auto& A = Points[I - 1];
		const auto& B = Points[I];
		const double End = I + 1 == Points.size() ? Length.Value : B.Station;
		if (End <= A.Station) return ECantError::NonMonotonicStations;
		const double Gradient = (B.Cant - A.Cant) / (End - A.Station);
		if (!std::isfinite(Gradient)) return ECantError::NonFinite;
		Intervals.push_back({FStation(A.Station), A.Cant, B.Cant, Gradient});
	}
	Out = std::move(Intervals);
	return ECantError::None;
}

TTrackResult<FTrackCant> FTrackAlignment::EvaluateCant(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Found = LocateCant(S, Side, Policy, Cursor);
	if (!Found.IsOk() && Found.Status != ETrackStatus::Clamped) return {{}, Found.Status};
	const auto I = static_cast<std::size_t>(Found.Value);
	const auto& E = Cant[I];
	const double End = I + 1 == Cant.size() ? HorizontalLength : Cant[I + 1].StartStation.Value;
	// Interpolate from the nearer endpoint to preserve tiny heights near a ramp end.
	const double FromStart = S - E.StartStation;
	const double ToEnd = End - S.Value;
	const double Extent = End - E.StartStation.Value;
	FTrackCant Result;
	Result.Height = FromStart <= ToEnd
		? std::lerp(E.StartHeight, E.EndHeight, FromStart / Extent)
		: std::lerp(E.EndHeight, E.StartHeight, ToEnd / Extent);
	Result.Gradient = E.Gradient;
	if (CantHeightToAngle(Result.Height, GaugeParams.CantReferenceWidth, Result.Angle) != ETrackStatus::Ok)
	{
		return {};
	}
	return {Result, Found.Status};
}
}

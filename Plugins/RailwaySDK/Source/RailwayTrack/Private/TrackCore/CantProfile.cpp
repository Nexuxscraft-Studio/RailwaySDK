#include "TrackCore/CantProfile.h"
#include "TrackHorizontalBuilder.h"
#include "TrackProfileValidation.h"
#include "TrackCore/TrackConstants.h"
#include <limits>
#include <utility>

namespace Railway::Track
{
ECantError BuildCant(std::span<const FCantPointDesc> Points, FStation Length,
	FTrackGaugeDesc Gauge, ECantPivot Pivot, std::vector<FCantInterval>& Out)
{
	if (!std::isfinite(Length.Value)) return ECantError::NonFinite;
	if (Length.Value <= 0) return ECantError::NonPositiveLength;
	return ExpandCant(Points, Length, Gauge, Pivot, Out, nullptr, {});
}

ECantError ExpandCant(std::span<const FCantPointDesc> Points, FStation Length,
	FTrackGaugeDesc Gauge, ECantPivot Pivot, std::vector<FCantInterval>& Out,
	FTrackBuildReport* Report, const FTrackValidationPolicy& Policy)
{
	using E = ECantError;
	using C = ETrackIssueCode;
	TProfileChecks<E> Check{Report};
	const double Width = Gauge.CantReferenceWidth;
	const bool WidthValid = Check.Finite(0, Width, "GaugeParams.CantReferenceWidth");
	const bool GaugeValid = Check.Finite(0, Gauge.Gauge, "GaugeParams.Gauge");
	if (Pivot != ECantPivot::Centerline && Pivot != ECantPivot::LowRail)
		Check.Error(E::InvalidPivot, C::UnsupportedType, 0, static_cast<double>(Pivot), 0, "CantPivot");
	if (WidthValid && Width <= 0)
		Check.Error(E::CantExceedsWidth, C::CantExceedsWidth, 0, Width, 0, "GaugeParams.CantReferenceWidth");
	if (GaugeValid && Gauge.Gauge <= 0)
		Check.Error(E::GaugeParameters, C::GaugeParameters, 0, Gauge.Gauge, 0, "GaugeParams.Gauge");
	if (GaugeValid && WidthValid && Width <= Gauge.Gauge)
		Check.Error(E::GaugeParameters, C::GaugeParameters, 0, Width, Gauge.Gauge, "GaugeParams.CantReferenceWidth");
	if (Check.Finite(0, Gauge.GaugeMeasurementDepth, "GaugeParams.GaugeMeasurementDepth") && Gauge.GaugeMeasurementDepth < 0)
		Check.Error(E::GaugeParameters, C::GaugeParameters, 0, Gauge.GaugeMeasurementDepth, 0, "GaugeParams.GaugeMeasurementDepth");
	if (GaugeValid && std::isfinite(Policy.ExpectedGauge) && std::abs(Gauge.Gauge - Policy.ExpectedGauge) > 1e-6)
		Check.Error(E::GaugeParameters, C::GaugeMismatchRule, 0, Gauge.Gauge, Policy.ExpectedGauge, "GaugeParams.Gauge");

	if (Points.size() < 2 || Points.size() - 1 > (std::numeric_limits<std::int32_t>::max)())
	{
		Check.Error(E::MissingData, C::MissingData, 0, static_cast<double>(Points.size()), 2, "Cant");
		return Check.First;
	}
	const double Tolerance = K_StationAbsoluteTolerance + K_StationRelativeTolerance * Length.Value;
	const bool Covered = std::abs(Points.back().Station - Length.Value) <= Tolerance;
	std::vector<FCantInterval> Intervals;
	Intervals.reserve(Points.size() - 1);
	for (std::size_t I = 0; I < Points.size(); ++I)
	{
		const auto& P = Points[I];
		const double S = P.Station;
		const bool ValidStation = Check.Finite(S, S, "Cant.Station");
		const bool ValidHeight = Check.Finite(S, P.Cant, "Cant.Cant");
		if (P.RampToNext != ECantRampShape::Linear)
			Check.Error(E::InvalidRampShape, C::UnsupportedType, S, static_cast<double>(P.RampToNext), 0, "Cant.RampToNext");
		if (ValidHeight && WidthValid && Width > 0 && std::abs(P.Cant) >= Width)
			Check.Error(E::CantExceedsWidth, C::CantExceedsWidth, S, P.Cant, Width, "Cant.Cant");
		if (!ValidStation) continue;
		if (ValidHeight && std::abs(P.Cant) > Policy.MaxCant)
			Check.Warning(C::CantAboveRule, S, P.Cant, Policy.MaxCant, "Cant.Cant");
		if ((!I && S != 0) || (I + 1 == Points.size() && std::isfinite(Length.Value) && !Covered))
			Check.Error(E::CantCoverage, C::CantCoverage, S, S, I ? Length.Value : 0, "Cant.Station");
		if (!I) continue;
		const auto& A = Points[I - 1];
		if (!std::isfinite(A.Station)) continue;
		const double End = Covered && I + 1 == Points.size() ? Length.Value : S;
		if (S <= A.Station || End <= A.Station)
		{
			Check.Error(E::NonMonotonicStations, C::NonMonotonicStations, S, S, A.Station, "Cant.Station");
			continue;
		}
		if (!ValidHeight || !std::isfinite(A.Cant)) continue;
		const double Gradient = (P.Cant - A.Cant) / (End - A.Station);
		if (!Check.Finite(A.Station, Gradient, "Cant.Gradient")) continue;
		if (Policy.bCheckCantGradientContinuity && I > 1 && Intervals.size() == I - 1 && Gradient != Intervals.back().Gradient)
			Check.Warning(C::CantGradientJump, A.Station, Gradient - Intervals.back().Gradient, 0, "Cant.Gradient");
		Intervals.push_back({FStation(A.Station), A.Cant, P.Cant, Gradient});
	}
	if (Check.First == E::None) Out = std::move(Intervals);
	return Check.First;
}

double InterpolateCant(const FCantInterval& E, double End, double Station)
{
	// Interpolate from the nearer endpoint to preserve tiny heights near a ramp end.
	const double FromStart = Station - E.StartStation.Value;
	const double ToEnd = End - Station;
	const double Extent = End - E.StartStation.Value;
	return FromStart <= ToEnd
		? std::lerp(E.StartHeight, E.EndHeight, FromStart / Extent)
		: std::lerp(E.EndHeight, E.StartHeight, ToEnd / Extent);
}

TTrackResult<FTrackCant> FTrackAlignment::EvaluateCant(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Found = LocateCant(S, Side, Policy, Cursor);
	if (!Found.IsOk() && Found.Status != ETrackStatus::Clamped) return {{}, Found.Status};
	const auto I = static_cast<std::size_t>(Found.Value);
	const auto& E = Cant[I];
	const double End = I + 1 == Cant.size() ? HorizontalLength : Cant[I + 1].StartStation.Value;
	FTrackCant Result;
	Result.Height = InterpolateCant(E, End, S.Value);
	Result.Gradient = E.Gradient;
	if (CantHeightToAngle(Result.Height, GaugeParams.CantReferenceWidth, Result.Angle) != ETrackStatus::Ok)
	{
		return {};
	}
	return {Result, Found.Status};
}
}

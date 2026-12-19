#include "TrackProfileBuilder.h"
#include "TrackProfileValidation.h"
#include "TrackCore/TrackConstants.h"
#include <limits>
#include <utility>

namespace Railway::Track
{
EProfileError BuildProfile(std::span<const FProfilePointDesc> Points, FStation Length,
	double MaxGradeBreak, std::vector<FProfileElement>& Out)
{
	if (!std::isfinite(Length.Value) || !std::isfinite(MaxGradeBreak)) return EProfileError::NonFinite;
	if (Length.Value <= 0) return EProfileError::NonPositiveLength;
	if (MaxGradeBreak < 0) return EProfileError::InvalidPolicy;
	return ExpandProfile(Points, Length, MaxGradeBreak, Out, nullptr, FTrackValidationPolicy::Unchecked);
}

EProfileError ExpandProfile(std::span<const FProfilePointDesc> Points, FStation Length,
	double MaxGradeBreak, std::vector<FProfileElement>& Out, FTrackBuildReport* Report, double MaxGrade)
{
	using E = EProfileError;
	using C = ETrackIssueCode;
	TProfileChecks<E> Check{Report};
	if (Points.size() < 2 || Points.size() > (std::numeric_limits<std::int32_t>::max)() / 2)
	{
		Check.Error(E::MissingData, C::MissingData, 0, static_cast<double>(Points.size()), 2, "Profile");
		return Check.First;
	}

	const double Tolerance = K_StationAbsoluteTolerance + K_StationRelativeTolerance * Length.Value;
	const bool Covered = std::abs(Points.back().Station - Length.Value) <= Tolerance;
	for (std::size_t I = 0; I < Points.size(); ++I)
	{
		const auto& P = Points[I];
		const double S = P.Station;
		Check.Finite(S, P.Elevation, "Profile.Elevation");
		const double L = P.VerticalCurveLength;
		if (Check.Finite(S, L, "Profile.VerticalCurveLength") &&
			(L < 0 || ((I == 0 || I + 1 == Points.size()) && L != 0)))
		{
			Check.Error(E::InvalidCurveLength, C::InvalidCurveLength, S, L, 0, "Profile.VerticalCurveLength");
		}
		if (!Check.Finite(S, S, "Profile.Station")) continue;
		if (I && S <= Points[I - 1].Station)
			Check.Error(E::NonMonotonicStations, C::NonMonotonicStations, S, S, Points[I - 1].Station, "Profile.Station");
		if ((!I && S != 0) || (I + 1 == Points.size() && std::isfinite(Length.Value) && !Covered))
			Check.Error(E::ProfileCoverage, C::ProfileCoverage, S, S, I ? Length.Value : 0, "Profile.Station");
	}

	std::vector<FProfileElement> Elements;
	Elements.reserve(Points.size() * 2 - 3);
	double Incoming = 0;
	bool HasIncoming = false;
	for (std::size_t I = 0; I + 1 < Points.size(); ++I)
	{
		const auto& P = Points[I];
		const auto& Q = Points[I + 1];
		const double NextStation = Covered && I + 2 == Points.size() ? Length.Value : Q.Station;
		if (!std::isfinite(P.Station) || !std::isfinite(NextStation) || NextStation <= P.Station
			|| !std::isfinite(P.Elevation) || !std::isfinite(Q.Elevation))
		{
			if (NextStation <= P.Station && Q.Station > P.Station)
				Check.Error(E::NonMonotonicStations, C::NonMonotonicStations, NextStation, NextStation, P.Station, "Profile.Station");
			HasIncoming = false;
			continue;
		}
		const double Grade = (Q.Elevation - P.Elevation) / (NextStation - P.Station);
		const bool Valid = std::abs(Grade) < 0.5;
		if (!Valid) Check.Error(E::GradeSanity, C::GradeSanity, P.Station, Grade, 0.5, "Profile.Grade");
		else if (std::abs(Grade) > MaxGrade)
			Check.Warning(C::GradeAboveRule, P.Station, Grade, MaxGrade, "Profile.Grade");

		const double Half = 0.5 * P.VerticalCurveLength;
		const double Begin = P.Station - Half;
		const double End = P.Station + Half;
		const double NextBegin = NextStation - 0.5 * Q.VerticalCurveLength;
		if (End > NextBegin)
			Check.Error(E::VerticalCurveOverlap, C::VerticalCurveOverlap, Q.Station, End, NextBegin, "Profile.VerticalCurveLength");
		const double Delta = Grade - Incoming;
		if (P.VerticalCurveLength > 0 && HasIncoming && Valid)
		{
			if (!(Begin < P.Station && P.Station < End))
				Check.Error(E::InvalidCurveLength, C::InvalidCurveLength, P.Station, P.VerticalCurveLength, 0, "Profile.VerticalCurveLength");
			const double Rate = Delta / P.VerticalCurveLength;
			Check.Finite(P.Station, Rate, "Profile.GradeRate");
			Elements.push_back({FStation(Begin), P.VerticalCurveLength, P.Elevation - Incoming * Half,
				Incoming, Rate, {}});
		}
		else if (HasIncoming && Valid && P.VerticalCurveLength == 0 && std::abs(Delta) > MaxGradeBreak)
		{
			Check.Error(E::GradeBreak, C::GradeBreak, P.Station, Delta, MaxGradeBreak, "Profile.Grade");
		}
		// Touching curves have no intervening tangent. Anchor every height at its own PVI.
		if (End < NextBegin)
			Elements.push_back({FStation(End), NextBegin - End, P.Elevation + Grade * Half, Grade, 0, {}});
		Incoming = Grade;
		HasIncoming = Valid;
	}
	if (Check.First == E::None) Out = std::move(Elements);
	return Check.First;
}
}

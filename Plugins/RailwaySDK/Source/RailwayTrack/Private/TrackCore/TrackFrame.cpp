#include "TrackCore/TrackAlignment.h"
#include "TrackRuntimeRecords.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
namespace
{
bool IsFinitePoint(FTrackVec3 Point)
{
	return std::isfinite(Point.X) && std::isfinite(Point.Y) && std::isfinite(Point.Z);
}
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluateReferencePosition(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Plan = EvaluatePlanPosition(S, Policy, Cursor);
	if (!Plan.IsOk() && Plan.Status != ETrackStatus::Clamped) return {{}, Plan.Status};
	const FTrackVec3 Point{Plan.Value.X, Plan.Value.Y, EvaluateElevation(S, Policy, Cursor).Value};
	if (!IsFinitePoint(Point)) return {};
	return {Point, Plan.Status};
}

TTrackResult<FTrackBasis> FTrackAlignment::EvaluateOrientation(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Roll = EvaluateCant(S, Side, Policy, Cursor);
	if (!Roll.IsOk() && Roll.Status != ETrackStatus::Clamped) return {{}, Roll.Status};
	const double Yaw = EvaluateHeading(S, Side, Policy, Cursor).Value;
	const double Pitch = EvaluatePitch(S, Side, Policy, Cursor).Value;
	return {MakeTrackBasis(Yaw, Pitch, Roll.Value.Angle), Roll.Status};
}

TTrackResult<FTrackFrame> FTrackAlignment::EvaluateTrackFrame(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	FTrackCursor Local;
	if (!Cursor) Cursor = &Local;
	const auto Roll = EvaluateCant(S, Side, Policy, Cursor);
	if (!Roll.IsOk() && Roll.Status != ETrackStatus::Clamped) return {{}, Roll.Status};

	FTrackFrame F;
	S.Value = std::clamp(S.Value, 0.0, HorizontalLength);
	F.Station = S;
	const double Epsilon = K_StationAbsoluteTolerance + K_StationRelativeTolerance * HorizontalLength;
	F.bAtStart = S.Value <= Epsilon;
	F.bAtEnd = HorizontalLength - S.Value <= Epsilon;
	F.Cant = Roll.Value;
	F.CantInterval = Cursor->Cant;

	// Continuous quantities use After. Finish with the requested side to preserve cursor ownership.
	const auto Point = EvaluateReferencePosition(S, Policy, Cursor);
	if (!Point.IsOk()) return {{}, Point.Status};
	F.ReferencePoint = Point.Value;
	F.Distance = StationToDistance(S, Policy, Cursor).Value;
	F.Heading = EvaluateHeading(S, Side, Policy, Cursor).Value;
	F.Grade = EvaluateGradient(S, Side, Policy, Cursor).Value;
	F.Pitch = std::atan(F.Grade);
	F.Curvature = EvaluateCurvature(S, Side, Policy, Cursor).Value;
	F.HorizontalElement = Cursor->Horizontal;
	F.ProfileElement = Cursor->Profile;
	F.Basis = MakeTrackBasis(F.Heading, F.Pitch, F.Cant.Angle);
	F.Origin = F.ReferencePoint;
	if (CantPivot == ECantPivot::LowRail)
	{
		// e |sin(phi)| / 2 = |h| / 2 along the uncanted normal, including its plan component.
		const auto U0 = MakeTrackBasis(F.Heading, F.Pitch, 0).U;
		F.Origin = F.Origin + U0 * (0.5 * std::abs(F.Cant.Height));
		if (!IsFinitePoint(F.Origin)) return {};
	}
	return {F, Roll.Status};
}

TTrackResult<FTrackFrameRates> FTrackAlignment::EvaluateFrameRates(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Roll = EvaluateCant(S, Side, Policy, Cursor);
	if (!Roll.IsOk() && Roll.Status != ETrackStatus::Clamped) return {{}, Roll.Status};
	const auto P = LocateProfile(S, Side, Policy, Cursor).Value;
	const double Grade = EvaluateGradient(S, Side, Policy, Cursor).Value;
	const double Yaw = EvaluateHeading(S, Side, Policy, Cursor).Value;
	const auto Uncanted = MakeTrackBasis(Yaw, std::atan(Grade), 0);
	const double E = GaugeParams.CantReferenceWidth;
	const double H = std::abs(Roll.Value.Height);
	// Factor e^2-h^2 to avoid cancellation near the domain boundary and squaring e.
	const double Denominator = E * std::sqrt(std::min(1.0, ((E - H) / E) * (1 + H / E)));
	FTrackFrameRates Rates;
	Rates.HeadingRate = EvaluateCurvature(S, Side, Policy, Cursor).Value.Horizontal;
	const double Scale = std::hypot(1.0, Grade);
	Rates.PitchRate = (Profile[P.Index].GradeRate / Scale) / Scale;
	Rates.CantRate = Roll.Value.Gradient / Denominator;
	Rates.AngularVelocity = FTrackVec3{0, 0, Rates.HeadingRate}
		- Uncanted.R * Rates.PitchRate - Uncanted.T * Rates.CantRate;
	if (!IsFinitePoint(Rates.AngularVelocity)) return {};
	return {Rates, Roll.Status};
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluatePosition(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Frame = EvaluateTrackFrame(S, ETrackSide::After, Policy, Cursor);
	return {Frame.Value.Origin, Frame.Status};
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluateRail(
	FStation S, ERailSide Rail, ERailReference Ref, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	if ((Rail != ERailSide::Left && Rail != ERailSide::Right)
		|| (Ref != ERailReference::RunningSurface && Ref != ERailReference::GaugePoint)) return {};
	const auto Frame = EvaluateTrackFrame(S, ETrackSide::After, Policy, Cursor);
	if (!Frame.IsOk() && Frame.Status != ETrackStatus::Clamped) return {{}, Frame.Status};
	const bool GaugePoint = Ref == ERailReference::GaugePoint;
	const double Width = GaugePoint ? GaugeParams.Gauge : GaugeParams.CantReferenceWidth;
	const double Offset = (Rail == ERailSide::Left ? -0.5 : 0.5) * Width;
	const auto& F = Frame.Value;
	auto Point = F.Origin + F.Basis.R * Offset;
	if (GaugePoint) Point = Point - F.Basis.U * GaugeParams.GaugeMeasurementDepth;
	if (!IsFinitePoint(Point)) return {};
	return {Point, Frame.Status};
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluateLeftRail(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	return EvaluateRail(S, ERailSide::Left, ERailReference::RunningSurface, Policy, Cursor);
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluateRightRail(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	return EvaluateRail(S, ERailSide::Right, ERailReference::RunningSurface, Policy, Cursor);
}
}

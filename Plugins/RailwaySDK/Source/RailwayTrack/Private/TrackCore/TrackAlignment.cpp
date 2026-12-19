#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include "TrackHorizontalBuilder.h"
#include "RailwayMath.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
double WrapAngle(double Angle)
{
	if (!std::isfinite(Angle))
	{
		return std::numeric_limits<double>::quiet_NaN();
	}
	const double Wrapped = std::remainder(Angle, 2 * K_Pi);
	return Wrapped == -K_Pi ? K_Pi : Wrapped;
}

ETrackStatus CantHeightToAngle(double Height, double Width, double& OutAngle)
{
	OutAngle = 0;
	if (!std::isfinite(Height) || !std::isfinite(Width) || std::abs(Height) >= Width)
	{
		return ETrackStatus::InvalidInput;
	}
	OutAngle = std::asin(Height / Width);
	return ETrackStatus::Ok;
}

ETrackStatus CantAngleToHeight(double Angle, double Width, double& OutHeight)
{
	OutHeight = 0;
	if (!std::isfinite(Angle) || !std::isfinite(Width) || Width <= 0 || std::abs(Angle) >= K_Pi / 2)
	{
		return ETrackStatus::InvalidInput;
	}
	OutHeight = Width * std::sin(Angle);
	return ETrackStatus::Ok;
}

FTrackBasis MakeTrackBasis(double Heading, double Pitch, double CantAngle)
{
	if (!std::isfinite(Heading) || !std::isfinite(Pitch) || !std::isfinite(CantAngle)
		|| std::abs(Pitch) >= K_Pi / 2 || std::abs(CantAngle) >= K_Pi / 2)
	{
		return {};
	}
	const double C = std::cos(Heading), S = std::sin(Heading);
	const double CP = std::cos(Pitch), SP = std::sin(Pitch);
	const FTrackVec3 T{C * CP, S * CP, SP};
	const FTrackVec3 Right{-S, C, 0};
	const FTrackVec3 Up{-C * SP, -S * SP, CP};
	const double CC = std::cos(CantAngle), SC = std::sin(CantAngle);
	return {T, Right * CC - Up * SC, Up * CC + Right * SC};
}

FTrackFrame OrientFrame(const FTrackFrame& Frame, ETrackDirection Direction)
{
	for (const auto V : {Frame.Origin, Frame.ReferencePoint, Frame.Basis.T, Frame.Basis.R, Frame.Basis.U})
	{
		if (!std::isfinite(V.X) || !std::isfinite(V.Y) || !std::isfinite(V.Z))
		{
			return {};
		}
	}
	for (double Value : {Frame.Station.Value, Frame.Distance.Value, Frame.Heading, Frame.Pitch, Frame.Grade,
		Frame.Curvature.Horizontal, Frame.Curvature.HorizontalRate, Frame.Curvature.Vertical,
		Frame.Cant.Height, Frame.Cant.Angle, Frame.Cant.Gradient})
	{
		if (!std::isfinite(Value))
		{
			return {};
		}
	}
	if (Direction == ETrackDirection::Forward)
	{
		return Frame;
	}
	if (Direction != ETrackDirection::Reverse)
	{
		return {};
	}
	FTrackFrame Result = Frame;
	Result.Basis.T = Frame.Basis.T * -1;
	Result.Basis.R = Frame.Basis.R * -1;
	Result.Heading = WrapAngle(WrapAngle(Frame.Heading) + K_Pi);
	Result.Pitch *= -1;
	Result.Grade *= -1;
	Result.Curvature.Horizontal *= -1;
	Result.Cant.Height *= -1;
	Result.Cant.Angle *= -1;
	return Result;
}

double FTrackAlignment::GetHorizontalLength() const
{
	return HorizontalLength;
}

std::int32_t FTrackAlignment::GetElementCount() const
{
	return static_cast<std::int32_t>(Horizontal.size());
}

TTrackResult<FTrackElementLocation> FTrackAlignment::GetElement(std::int32_t Index) const
{
	if (Index < 0 || Index >= GetElementCount())
	{
		return {};
	}
	const auto& E = Horizontal[Index];
	return {{Index, E.Id, E.Type, E.StartStation, E.Length, 0}, ETrackStatus::Ok};
}

TTrackResult<FTrackElementLocation> FTrackAlignment::FindElementAtStation(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	if (!std::isfinite(S.Value) || (Side != ETrackSide::Before && Side != ETrackSide::After)
		|| (Policy != EOutOfRangePolicy::Reject && Policy != EOutOfRangePolicy::Clamp))
	{
		return {};
	}
	const double Epsilon = K_StationAbsoluteTolerance + K_StationRelativeTolerance * HorizontalLength;
	ETrackStatus Status = ETrackStatus::Ok;
	if (S.Value < -Epsilon || S.Value > HorizontalLength + Epsilon)
	{
		if (Policy == EOutOfRangePolicy::Reject)
		{
			return {{}, ETrackStatus::OutOfRange};
		}
		Status = ETrackStatus::Clamped;
	}
	S.Value = std::clamp(S.Value, 0.0, HorizontalLength);

	// Compare against the stored compensated prefixes, never a reconstructed joint.
	const auto Last = GetElementCount() - 1;
	auto StartsBefore = [&](const FHorizontalElement& E)
	{
		return E.StartStation < S || (Side == ETrackSide::After && E.StartStation == S);
	};
	auto Owns = [&](std::int32_t I)
	{
		return I >= 0 && I <= Last && (I == 0 || StartsBefore(Horizontal[I]))
			&& (I == Last || !StartsBefore(Horizontal[I + 1]));
	};
	std::int32_t Index = -1;
	if (Cursor && Cursor->AlignmentSerial == Serial && Cursor->Horizontal >= 0 && Cursor->Horizontal <= Last)
	{
		const auto Hint = Cursor->Horizontal;
		for (auto Candidate : {Hint, Hint + 1, Hint - 1})
		{
			if (Owns(Candidate))
			{
				Index = Candidate;
				break;
			}
		}
	}
	if (Index < 0)
	{
		const auto It = std::partition_point(Horizontal.begin() + 1, Horizontal.end(), StartsBefore);
		Index = static_cast<std::int32_t>(It - Horizontal.begin()) - 1;
	}
	if (Cursor)
	{
		if (Cursor->AlignmentSerial != Serial)
		{
			*Cursor = FTrackCursor{Serial};
		}
		Cursor->Horizontal = Index;
	}

	auto Location = GetElement(Index).Value;
	const double End = Index == Last ? HorizontalLength : Horizontal[Index + 1].StartStation.Value;
	Location.LocalStation = S.Value == End ? Location.Length
		: std::clamp(S - Location.StartStation, 0.0, Location.Length);
	return {Location, Status};
}

TTrackResult<FTrackVec2> FTrackAlignment::EvaluatePlanPosition(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Result = FindElementAtStation(S, ETrackSide::After, Policy, Cursor);
	if (Result.Status != ETrackStatus::Ok && Result.Status != ETrackStatus::Clamped)
	{
		return {{}, Result.Status};
	}
	const auto P = PlanPosition(Horizontal[Result.Value.Index], Result.Value.LocalStation);
	if (!std::isfinite(P.X) || !std::isfinite(P.Y)) return {};
	return {P, Result.Status};
}

static FTrackVec2 RotatePlan(FTrackVec2 Direction, FTrackVec2 V)
{
	return {Direction.X * V.X - Direction.Y * V.Y, Direction.Y * V.X + Direction.X * V.Y};
}

static double Turn(double K, double Rate, double U)
{
	return U * (K + 0.5 * (Rate * U));
}

// GL-8 in the knot frame. No division by the curvature change, even at the arc limit.
static FTrackVec2 IntegratePiece(double K, double Rate, double Distance)
{
	const double Half = 0.5 * Distance;
	FTrackVec2 Sum{};
	for (int I = 0; I < K_ClothoidQuadratureOrder; ++I)
	{
		const double Phase = Turn(K, Rate, Half * (1 + K_GL8Nodes[I]));
		Sum = Sum + FTrackVec2{std::cos(Phase), std::sin(Phase)} * K_GL8Weights[I];
	}
	return Sum * Half;
}

void BuildClothoidKnots(FHorizontalElement& E)
{
	const double K = std::max(std::abs(E.K0), std::abs(E.K1));
	const int N = std::max(1, static_cast<int>(std::ceil(K * E.Length / K_ClothoidHeadingBudget)));
	const double H = E.Length / N;
	E.Knots.clear();
	E.Knots.reserve(N + 1);
	FTrackVec2 Local{};
	for (int I = 0; I <= N; ++I)
	{
		const double U = I == N ? E.Length : I * H;
		const double Angle = Turn(E.K0, E.Rate, U);
		const double Heading = E.StartHeading + Angle;
		const double Kap = I == N ? E.K1 : E.K0 + E.Rate * U;
		E.Knots.push_back({Local, {std::cos(Heading), std::sin(Heading)}, Kap});
		if (I < N)
		{
			Local = Local + RotatePlan({std::cos(Angle), std::sin(Angle)}, IntegratePiece(Kap, E.Rate, H));
		}
	}
}

FTrackVec2 PlanPosition(const FHorizontalElement& E, double U)
{
	if (E.Type == EHorizontalElementType::Clothoid)
	{
		const auto N = E.Knots.size() - 1;
		const double H = E.Length / N;
		const auto I = U == E.Length ? N : std::min(N - 1, static_cast<std::size_t>(U / H));
		const auto& Knot = E.Knots[I];
		const auto Offset = RotatePlan(E.Knots.front().Direction, Knot.LocalPosition);
		const double Tau = U - I * H;
		if (I == N || Tau == 0) return E.StartPos + Offset;
		return E.StartPos + Offset + RotatePlan(Knot.Direction, IntegratePiece(Knot.Curvature, E.Rate, Tau));
	}
	// The chord follows the mean heading. Never subtract two distant radius vectors.
	const double HalfTurn = 0.5 * (E.K0 * U);
	const double Mean = E.StartHeading + HalfTurn;
	const double Chord = E.Type == EHorizontalElementType::Arc
		? U * Math::Sinc(Units::FRadians(HalfTurn)) : U;
	return E.StartPos + FTrackVec2{std::cos(Mean), std::sin(Mean)} * Chord;
}

TTrackResult<double> FTrackAlignment::EvaluateHeading(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Result = FindElementAtStation(S, Side, Policy, Cursor);
	if (Result.Status != ETrackStatus::Ok && Result.Status != ETrackStatus::Clamped)
	{
		return {{}, Result.Status};
	}
	const auto& E = Horizontal[Result.Value.Index];
	return {WrapAngle(E.StartHeading + Turn(E.K0, E.Rate, Result.Value.LocalStation)), Result.Status};
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluateTangent(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Heading = EvaluateHeading(S, Side, Policy, Cursor);
	if (!Heading.IsOk() && Heading.Status != ETrackStatus::Clamped) return {{}, Heading.Status};
	return {{std::cos(Heading.Value), std::sin(Heading.Value), 0}, Heading.Status};
}

TTrackResult<FTrackCurvature> FTrackAlignment::EvaluateCurvature(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Result = FindElementAtStation(S, Side, Policy, Cursor);
	if (!Result.IsOk() && Result.Status != ETrackStatus::Clamped) return {{}, Result.Status};
	const auto& E = Horizontal[Result.Value.Index];
	const double U = Result.Value.LocalStation;
	return {{U == E.Length ? E.K1 : E.K0 + E.Rate * U, E.Rate, 0}, Result.Status};
}

TTrackResult<double> FTrackAlignment::GetArcRadius(std::int32_t Index) const
{
	if (Index < 0 || Index >= GetElementCount() || Horizontal[Index].Type != EHorizontalElementType::Arc)
	{
		return {};
	}
	const double Radius = 1 / std::abs(Horizontal[Index].K0);
	if (!std::isfinite(Radius)) return {};
	return {Radius, ETrackStatus::Ok};
}

TTrackResult<FTrackVec2> FTrackAlignment::GetArcCentre(std::int32_t Index) const
{
	const auto Radius = GetArcRadius(Index);
	if (!Radius.IsOk()) return {};
	const auto& E = Horizontal[Index];
	const FTrackVec2 Right{-std::sin(E.StartHeading), std::cos(E.StartHeading)};
	const auto Centre = E.StartPos + Right * std::copysign(Radius.Value, E.K0);
	if (!std::isfinite(Centre.X) || !std::isfinite(Centre.Y)) return {};
	return {Centre, ETrackStatus::Ok};
}
}

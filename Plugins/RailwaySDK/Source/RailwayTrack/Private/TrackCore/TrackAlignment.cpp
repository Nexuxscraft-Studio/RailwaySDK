#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include "TrackHorizontalBuilder.h"
#include "RailwayMath.h"
#include "TrackProfileMath.h"
#include <algorithm>
#include <cmath>

namespace Railway::Track
{
ETrackStatus FTrackAlignment::EvaluateTrackFrames(std::span<const FStation> Stations,
	std::span<const ETrackSide> Sides, std::span<FTrackFrame> OutFrames,
	std::span<ETrackStatus> OutStatus, EOutOfRangePolicy Policy) const
{
	if (Stations.size() != OutFrames.size() || Stations.size() != OutStatus.size()
		|| (!Sides.empty() && Sides.size() != Stations.size())
		|| (Policy != EOutOfRangePolicy::Reject && Policy != EOutOfRangePolicy::Clamp))
		return ETrackStatus::InvalidInput;

	FTrackCursor Cursor;
	for (std::size_t I = 0; I < Stations.size(); ++I)
	{
		const auto Frame = EvaluateTrackFrame(Stations[I], Sides.empty() ? ETrackSide::After : Sides[I], Policy, &Cursor);
		OutFrames[I] = Frame.Value;
		OutStatus[I] = Frame.Status;
	}
	return ETrackStatus::Ok;
}

ETrackStatus FTrackAlignment::SampleStations(FStation S0, FStation S1, double MaxChordError,
	double MaxSpacing, std::vector<FStation>& OutStations) const
{
	OutStations.clear();
	if (!std::isfinite(MaxChordError) || !std::isfinite(MaxSpacing) || MaxSpacing <= 0
		|| MaxChordError <= 0 || !std::isfinite(S0.Value) || !std::isfinite(S1.Value) || S1 < S0)
		return ETrackStatus::InvalidInput;
	FTrackCursor Cursor;
	for (auto* S : {&S1, &S0})
	{
		const auto Status = LocateCant(*S, ETrackSide::After, EOutOfRangePolicy::Reject, &Cursor);
		if (!Status.IsOk()) return Status.Status;
	}
	FindElementAtStation(S0, ETrackSide::After, EOutOfRangePolicy::Reject, &Cursor);
	LocateProfile(S0, ETrackSide::After, EOutOfRangePolicy::Reject, &Cursor);
	OutStations.push_back(S0);
	while (S0 < S1)
	{
		// Merge the three prefix tables, retaining each exact stored boundary.
		auto Next = [&](const auto& Table, std::size_t I)
		{
			return I + 1 < Table.size() ? Table[I + 1].StartStation : S1;
		};
		const auto H = Next(Horizontal, Cursor.Horizontal);
		const auto P = Next(Profile, Cursor.Profile);
		const auto C = Next(Cant, Cursor.Cant);
		const auto End = std::min({H, P, C, S1});
		const auto& E = Horizontal[Cursor.Horizontal];
		const auto& Ramp = Cant[Cursor.Cant];
		// Bound |P''(s)| with respect to horizontal station, including elevation.
		const double K = std::hypot(std::max(std::abs(E.K0), std::abs(E.K1)), Profile[Cursor.Profile].GradeRate);
		double Step = MaxSpacing;
		if (K > 0) Step = std::min(Step, std::sqrt(8 * MaxChordError / K));
		if (Ramp.Gradient != 0)
		{
			const double Ratio = std::max(std::abs(Ramp.StartHeight), std::abs(Ramp.EndHeight))
				/ GaugeParams.CantReferenceWidth;
			Step = std::min(Step, MaxChordError * std::sqrt(1 - Ratio * Ratio) / std::abs(Ramp.Gradient));
		}
		const double Count = std::ceil((End - S0) / Step);
		if (!(Count < static_cast<double>(OutStations.max_size() - OutStations.size()))
			|| (Count > 1 && S0 + ((End - S0) / Count) == S0))
		{
			OutStations.clear();
			return ETrackStatus::InvalidInput;
		}
		for (std::size_t I = 1; I < static_cast<std::size_t>(Count); ++I)
		{
			const auto S = S0 + (End - S0) * (I / Count);
			if (S <= OutStations.back() || S >= End)
			{
				OutStations.clear();
				return ETrackStatus::InvalidInput;
			}
			OutStations.push_back(S);
		}
		OutStations.push_back(End);
		if (End == H) ++Cursor.Horizontal;
		if (End == P) ++Cursor.Profile;
		if (End == C) ++Cursor.Cant;
		S0 = End;
	}
	return ETrackStatus::Ok;
}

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

// Same range contract and one-sided ownership for both axes and both station tables.
// The prefix member fixes the scalar type, so distance cannot index a station table.
template<typename Element, typename Scalar>
static TTrackResult<std::int32_t> Locate(const std::vector<Element>& Elements, Scalar Element::*Prefix,
	Scalar& S, double Length, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor,
	std::uint64_t Serial, std::int32_t FTrackCursor::*Slot)
{
	if (!std::isfinite(S.Value) || (Side != ETrackSide::Before && Side != ETrackSide::After)
		|| (Policy != EOutOfRangePolicy::Reject && Policy != EOutOfRangePolicy::Clamp))
	{
		return {};
	}
	const double Epsilon = K_StationAbsoluteTolerance + K_StationRelativeTolerance * Length;
	ETrackStatus Status = ETrackStatus::Ok;
	if (S.Value < -Epsilon || S.Value > Length + Epsilon)
	{
		if (Policy == EOutOfRangePolicy::Reject)
		{
			return {{}, ETrackStatus::OutOfRange};
		}
		Status = ETrackStatus::Clamped;
	}
	S.Value = std::clamp(S.Value, 0.0, Length);

	// Compare against the stored compensated prefixes, never a reconstructed joint.
	const auto Last = static_cast<std::int32_t>(Elements.size()) - 1;
	auto StartsBefore = [&](const Element& E)
	{
		return E.*Prefix < S || (Side == ETrackSide::After && E.*Prefix == S);
	};
	auto Owns = [&](std::int32_t I)
	{
		return I >= 0 && I <= Last && (I == 0 || StartsBefore(Elements[I]))
			&& (I == Last || !StartsBefore(Elements[I + 1]));
	};
	std::int32_t Index = -1;
	if (Cursor && Cursor->AlignmentSerial == Serial && Cursor->*Slot >= 0 && Cursor->*Slot <= Last)
	{
		const auto Hint = Cursor->*Slot;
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
		const auto It = std::partition_point(Elements.begin() + 1, Elements.end(), StartsBefore);
		Index = static_cast<std::int32_t>(It - Elements.begin()) - 1;
	}
	if (Cursor)
	{
		if (Cursor->AlignmentSerial != Serial)
		{
			*Cursor = FTrackCursor{Serial};
		}
		Cursor->*Slot = Index;
	}

	return {Index, Status};
}

TTrackResult<FTrackElementLocation> FTrackAlignment::FindElementAtStation(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Found = Locate(Horizontal, &FHorizontalElement::StartStation, S, HorizontalLength,
		Side, Policy, Cursor, Serial, &FTrackCursor::Horizontal);
	if (!Found.IsOk() && Found.Status != ETrackStatus::Clamped) return {{}, Found.Status};
	const auto Index = Found.Value;
	const auto Last = GetElementCount() - 1;
	auto Location = GetElement(Index).Value;
	const double End = Index == Last ? HorizontalLength : Horizontal[Index + 1].StartStation.Value;
	Location.LocalStation = S.Value == End ? Location.Length
		: std::clamp(S - Location.StartStation, 0.0, Location.Length);
	return {Location, Found.Status};
}

FTrackDistance FTrackAlignment::GetLength3D() const
{
	return Length3D;
}

TTrackResult<std::int32_t> FTrackAlignment::LocateCant(FStation& S, ETrackSide Side,
	EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	if (Cant.empty()) return {};
	return Locate(Cant, &FCantInterval::StartStation, S, HorizontalLength, Side, Policy, Cursor, Serial,
		&FTrackCursor::Cant);
}

TTrackResult<FTrackAlignment::FProfileLocation> FTrackAlignment::LocateProfile(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Found = Locate(Profile, &FProfileElement::StartStation, S, HorizontalLength,
		Side, Policy, Cursor, Serial, &FTrackCursor::Profile);
	if (!Found.IsOk() && Found.Status != ETrackStatus::Clamped) return {{}, Found.Status};
	const auto I = Found.Value;
	const auto& E = Profile[I];
	const double End = I + 1 == static_cast<std::int32_t>(Profile.size())
		? HorizontalLength : Profile[I + 1].StartStation.Value;
	const double U = S.Value == End ? E.Length : std::clamp(S - E.StartStation, 0.0, E.Length);
	return {{I, U}, Found.Status};
}

TTrackResult<double> FTrackAlignment::EvaluateElevation(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto P = LocateProfile(S, ETrackSide::After, Policy, Cursor);
	if (!P.IsOk() && P.Status != ETrackStatus::Clamped) return {{}, P.Status};
	return {ProfileMath::Elevation(Profile[P.Value.Index], P.Value.LocalStation), P.Status};
}

TTrackResult<double> FTrackAlignment::EvaluateGradient(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto P = LocateProfile(S, Side, Policy, Cursor);
	if (!P.IsOk() && P.Status != ETrackStatus::Clamped) return {{}, P.Status};
	return {ProfileMath::Grade(Profile[P.Value.Index], P.Value.LocalStation), P.Status};
}

TTrackResult<double> FTrackAlignment::EvaluatePitch(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto P = LocateProfile(S, Side, Policy, Cursor);
	if (!P.IsOk() && P.Status != ETrackStatus::Clamped) return {{}, P.Status};
	return {ProfileMath::Pitch(Profile[P.Value.Index], P.Value.LocalStation), P.Status};
}

TTrackResult<FTrackDistance> FTrackAlignment::StationToDistance(
	FStation S, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto P = LocateProfile(S, ETrackSide::After, Policy, Cursor);
	if (!P.IsOk() && P.Status != ETrackStatus::Clamped) return {{}, P.Status};
	if (S.Value >= HorizontalLength) return {Length3D, P.Status};
	const auto I = P.Value.Index;
	const auto& E = Profile[I];
	const auto End = I + 1 == static_cast<std::int32_t>(Profile.size())
		? Length3D : Profile[I + 1].CumulativeDistance3D;
	// Local addition may round above the compensated prefix at the next joint.
	return {std::min(End, E.CumulativeDistance3D + ProfileMath::Distance(E, P.Value.LocalStation)), P.Status};
}

TTrackResult<FStation> FTrackAlignment::DistanceToStation(
	FTrackDistance D, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Found = Locate(Profile, &FProfileElement::CumulativeDistance3D, D, Length3D.Value,
		ETrackSide::After, Policy, Cursor, Serial, &FTrackCursor::Profile);
	if (!Found.IsOk() && Found.Status != ETrackStatus::Clamped) return {{}, Found.Status};
	if (D == Length3D) return {FStation(HorizontalLength), Found.Status};
	const auto I = Found.Value;
	const auto& E = Profile[I];
	const auto U = ProfileMath::Inverse(E, D - E.CumulativeDistance3D);
	const auto End = I + 1 == static_cast<std::int32_t>(Profile.size())
		? FStation(HorizontalLength) : Profile[I + 1].StartStation;
	return {std::min(End, E.StartStation + U.Value), U.IsOk() ? Found.Status : U.Status};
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

TTrackResult<FTrackElementLocation> FTrackAlignment::FindElementById(const FTrackElementId& Id) const
{
	const auto It = std::lower_bound(IdIndex.begin(), IdIndex.end(), Id,
		[this](std::int32_t I, const FTrackElementId& Key) { return Horizontal[I].Id < Key; });
	if (It == IdIndex.end() || Horizontal[*It].Id != Id) return {};
	return GetElement(*It);
}

double PlanHeading(const FHorizontalElement& E, double U)
{
	return WrapAngle(E.StartHeading + Turn(E.K0, E.Rate, U));
}

FTrackVec2 PlanPosition(const FHorizontalElement& E, double U)
{
	if (!std::isfinite(E.Length) || E.Length <= 0 || !std::isfinite(U) || U < 0 || U > E.Length
		|| (E.Type == EHorizontalElementType::Clothoid && E.Knots.size() < 2))
	{
		const double Invalid = std::numeric_limits<double>::quiet_NaN();
		return {Invalid, Invalid};
	}
	if (E.Type == EHorizontalElementType::Clothoid)
	{
		const auto N = E.Knots.size() - 1;
		const double H = E.Length / N;
		if (!(H > 0)) return {NAN, NAN};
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
	return {PlanHeading(E, Result.Value.LocalStation), Result.Status};
}

TTrackResult<FTrackVec3> FTrackAlignment::EvaluateTangent(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Heading = EvaluateHeading(S, Side, Policy, Cursor);
	if (!Heading.IsOk() && Heading.Status != ETrackStatus::Clamped) return {{}, Heading.Status};
	const auto Pitch = EvaluatePitch(S, Side, Policy, Cursor);
	return {MakeTrackBasis(Heading.Value, Pitch.Value, 0).T, Heading.Status};
}

TTrackResult<FTrackCurvature> FTrackAlignment::EvaluateCurvature(
	FStation S, ETrackSide Side, EOutOfRangePolicy Policy, FTrackCursor* Cursor) const
{
	const auto Result = FindElementAtStation(S, Side, Policy, Cursor);
	if (!Result.IsOk() && Result.Status != ETrackStatus::Clamped) return {{}, Result.Status};
	const auto& E = Horizontal[Result.Value.Index];
	const double U = Result.Value.LocalStation;
	const auto P = LocateProfile(S, Side, Policy, Cursor).Value;
	const double Vertical = ProfileMath::Curvature(Profile[P.Index], P.LocalStation);
	return {{U == E.Length ? E.K1 : E.K0 + E.Rate * U, E.Rate, Vertical}, Result.Status};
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

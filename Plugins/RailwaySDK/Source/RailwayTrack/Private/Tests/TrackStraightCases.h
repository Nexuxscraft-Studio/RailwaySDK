#pragma once

#include "TrackCore/TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <bit>
#include <cmath>

namespace Railway::Track::Tests
{
inline std::vector<FHorizontalElementDesc> StraightInputs(std::size_t Count, double LengthM)
{
	std::vector<FHorizontalElementDesc> Input(Count);
	for (std::size_t I = 0; I < Count; ++I)
	{
		Input[I].Id = {1, I + 1};
		Input[I].Length = LengthM;
		Input[I].StartPosition = {static_cast<double>(I) * LengthM, 0};
	}
	return Input;
}

template<class Report>
void StraightReference(Report Near)
{
	// H1 and T-H-STRAIGHT-OFFSET
	auto Input = StraightInputs(1, 100);
	auto A = FTrackAlignmentBuilder::BuildHorizontal(Input);
	Near("H1 build", bool(A), 1, 0);
	if (!A) return;
	for (double S : {0., 25., 100.})
	{
		const auto P = A->EvaluatePlanPosition(FStation(S));
		Near("H1 status", P.IsOk(), 1, 0);
		Near("H1 position", Length(P.Value - FTrackVec2{S, 0}), 0, 1e-11);
		Near("H1 heading", A->EvaluateHeading(FStation(S)).Value, 0, 1e-13);
	}
	Input[0].StartPosition = {90000, -90000};
	Input[0].StartHeading = 0.7;
	A = FTrackAlignmentBuilder::BuildHorizontal(Input);
	Near("Offset build", bool(A), 1, 0);
	if (!A) return;
	const auto End = A->EvaluatePlanPosition(FStation(100));
	Near("Offset", Length(End.Value - FTrackVec2{90076.48421872845, -89935.57823127623}), 0, 1e-10);
	Near("Constant heading", A->EvaluateHeading(FStation(37)).Value, 0.7, 1e-13);
}

template<class Report>
void StraightBoundaries(Report Near)
{
	// T-R-3, including the immediately adjacent representable stations.
	auto Input = StraightInputs(3, 10);
	Input[1].Length = 15;
	Input[2].StartPosition.X = 25;
	const auto A = FTrackAlignmentBuilder::BuildHorizontal(Input);
	Near("Boundary build", bool(A), 1, 0);
	if (!A) return;
	FTrackCursor Cursor;
	for (double S : {0., 10., 25., 35.})
	{
		const auto Before = A->FindElementAtStation(FStation(S), ETrackSide::Before, EOutOfRangePolicy::Reject, &Cursor);
		const auto After = A->FindElementAtStation(FStation(S), ETrackSide::After, EOutOfRangePolicy::Reject, &Cursor);
		Near("Both sides", Before.IsOk() && After.IsOk(), 1, 0);
		Near("Before index", Before.Value.Index, S <= 10 ? 0 : S <= 25 ? 1 : 2, 0);
		Near("After index", After.Value.Index, S < 10 ? 0 : S < 25 ? 1 : 2, 0);
		Near("Before local", Before.Value.LocalStation, S == 0 ? 0 : S == 25 ? 15 : 10, 0);
		Near("After local", After.Value.LocalStation, S == 35 ? 10 : 0, 0);
		if (S > 0 && S < 35)
		{
			Near("Left neighbour", A->FindElementAtStation(FStation(std::nextafter(S, 0.))).Value.Index,
				Before.Value.Index, 0);
			Near("Right neighbour", A->FindElementAtStation(FStation(std::nextafter(S, 35.)), ETrackSide::Before).Value.Index,
				After.Value.Index, 0);
		}
	}
	Near("Bad index", A->GetElement(-1).Status == ETrackStatus::InvalidInput
		&& A->GetElement(3).Status == ETrackStatus::InvalidInput, 1, 0);

	const double Eps = K_StationAbsoluteTolerance + 35 * K_StationRelativeTolerance;
	for (double S : {-1e-12, -Eps, 35 + 1e-12, 35 + Eps, -1., 36., std::nextafter(-Eps, -1.), std::nextafter(35 + Eps, 36.)})
	{
		const bool Outside = S < -Eps || S > 35 + Eps;
		const auto R = A->FindElementAtStation(FStation(S));
		Near("Reject status", R.Status == (Outside ? ETrackStatus::OutOfRange : ETrackStatus::Ok), 1, 0);
		Near("Reject index", R.Value.Index, Outside ? -1 : S < 0 ? 0 : 2, 0);
		const auto C = A->FindElementAtStation(FStation(S), ETrackSide::Before, EOutOfRangePolicy::Clamp);
		const auto Status = Outside ? ETrackStatus::Clamped : ETrackStatus::Ok;
		Near("Clamp status", C.Status == Status, 1, 0);
		Near("Clamp local", C.Value.LocalStation, S < 0 ? 0 : 10, 0);
		const auto P = A->EvaluatePlanPosition(FStation(S), EOutOfRangePolicy::Clamp);
		Near("Clamp position status", P.Status == Status, 1, 0);
		Near("Clamp position", P.Value.X, S < 0 ? 0 : 35, 0);
		Near("Clamp heading", A->EvaluateHeading(FStation(S), ETrackSide::After, EOutOfRangePolicy::Clamp).Status == Status, 1, 0);
	}
}

template<class Report>
void StraightInvalid(Report Near)
{
	auto Input = StraightInputs(1, 10);
	const auto A = FTrackAlignmentBuilder::BuildHorizontal(Input);
	Near("Valid baseline", bool(A), 1, 0);
	if (!A) return;
	using Limits = std::numeric_limits<double>;
	for (double X : {Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity()})
	{
		for (auto Policy : {EOutOfRangePolicy::Reject, EOutOfRangePolicy::Clamp})
		{
			const auto R = A->FindElementAtStation(FStation(X), ETrackSide::After, Policy);
			const auto P = A->EvaluatePlanPosition(FStation(X), Policy);
			const auto H = A->EvaluateHeading(FStation(X), ETrackSide::Before, Policy);
			Near("Invalid station", R.Status == ETrackStatus::InvalidInput && !R.Value.Id.IsValid()
				&& P.Status == ETrackStatus::InvalidInput && Length(P.Value) == 0
				&& H.Status == ETrackStatus::InvalidInput && H.Value == 0, 1, 0);
		}
		auto& D = Input.front();
		for (double* Field : {&D.Length, &D.StartHeading, &D.StartPosition.X, &D.StartPosition.Y,
			&D.StartCurvature, &D.EndCurvature})
		{
			const double Saved = *Field;
			*Field = X;
			Near("Invalid descriptor", bool(FTrackAlignmentBuilder::BuildHorizontal(Input)), 0, 0);
			*Field = Saved;
		}
	}
	Near("Empty", bool(FTrackAlignmentBuilder::BuildHorizontal({})), 0, 0);
	for (double L : {0., -1.})
	{
		Input.front().Length = L;
		Near("Invalid length", bool(FTrackAlignmentBuilder::BuildHorizontal(Input)), 0, 0);
	}
}

template<class Report>
void StraightLookup(Report Near)
{
	// T-LONG-2 and T-API-6. Compare every field, excluding object padding.
	const auto A = FTrackAlignmentBuilder::BuildHorizontal(StraightInputs(10000, 10));
	const auto B = FTrackAlignmentBuilder::BuildHorizontal(StraightInputs(10000, 0.1));
	Near("Long builds", bool(A && B), 1, 0);
	if (!A || !B) return;
	Near("Count", A->GetElementCount(), 10000, 0);
	Near("Total", A->GetHorizontalLength(), 100000, 1e-9);
	Near("Compensated total", B->GetHorizontalLength(), 1000, 1e-13);
	Near("Compensated prefix", B->GetElement(9000).Value.StartStation.Value, 900, 1e-13);
	FTrackCursor Cursor;
	B->FindElementAtStation(FStation(999), ETrackSide::After, EOutOfRangePolicy::Reject, &Cursor);
	const auto ForeignSerial = Cursor.AlignmentSerial;
	Cursor.Profile = 42;
	auto Bits = [](double X) { return std::bit_cast<std::uint64_t>(X); };
	auto Compare = [&](double S, ETrackSide Side)
	{
		const auto Plain = A->FindElementAtStation(FStation(S), Side);
		const auto Hint = A->FindElementAtStation(FStation(S), Side, EOutOfRangePolicy::Reject, &Cursor);
		const auto& X = Plain.Value;
		const auto& Y = Hint.Value;
		Near("Cursor identity", Plain.IsOk() && Plain.Status == Hint.Status && X.Index == Y.Index
			&& X.Id == Y.Id && X.Type == Y.Type && Bits(X.StartStation.Value) == Bits(Y.StartStation.Value)
			&& Bits(X.Length) == Bits(Y.Length) && Bits(X.LocalStation) == Bits(Y.LocalStation), 1, 0);
		return X;
	};
	for (int I = 0; I < 10000; ++I)
	{
		const auto E = Compare(I * 10., ETrackSide::After);
		Near("Start station", E.StartStation.Value, I * 10., 1e-9);
		Near("Index", E.Index, I, 0);
		Near("Id", E.Id == FTrackElementId{1, static_cast<std::uint64_t>(I + 1)}, 1, 0);
	}
	Near("Foreign cursor", Cursor.AlignmentSerial != ForeignSerial && Cursor.Profile == -1, 1, 0);
	Cursor.Horizontal = (std::numeric_limits<std::int32_t>::max)();
	std::uint32_t Seed = 32;
	for (int I = 0; I < 10000; ++I)
	{
		Seed = 1664525u * Seed + 1013904223u;
		Compare((Seed % 1000001) / 10., I % 2 ? ETrackSide::Before : ETrackSide::After);
	}
}
}

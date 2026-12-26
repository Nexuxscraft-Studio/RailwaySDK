#include "TrackHorizontalBuilder.h"
#include "TrackCore/TrackConstants.h"
#include "TrackProfileMath.h"
#include "TrackProfileValidation.h"
#include <map>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace Railway::Track
{
static void BuildPlanBox(FHorizontalElement& E, FTrackVec2 End)
{
	E.BoxMin = E.BoxMax = E.StartPos;
	auto Include = [&](FTrackVec2 P)
	{
		E.BoxMin.X = std::min(E.BoxMin.X, P.X);
		E.BoxMin.Y = std::min(E.BoxMin.Y, P.Y);
		E.BoxMax.X = std::max(E.BoxMax.X, P.X);
		E.BoxMax.Y = std::max(E.BoxMax.Y, P.Y);
	};
	Include(End);
	double Pad = K_StationRelativeTolerance * E.Length;
	if (E.Type == EHorizontalElementType::Arc)
	{
		// First passage of each axis tangent also covers all subsequent turns.
		for (int I = 0; I < 4; ++I)
		{
			double A = std::remainder(I * K_Pi / 2 - E.StartHeading, 2 * K_Pi);
			if (A * E.K0 < 0) A += std::copysign(2 * K_Pi, E.K0);
			const double U = A / E.K0;
			if (U <= E.Length) Include(PlanPosition(E, U));
		}
	}
	else if (!E.Knots.empty())
	{
		const double H = E.Length / static_cast<double>(E.Knots.size() - 1);
		for (std::size_t I = 1; I + 1 < E.Knots.size(); ++I)
			Include(PlanPosition(E, H * static_cast<double>(I)));
		Pad += std::max(std::abs(E.K0), std::abs(E.K1)) * H * H / 8;
	}
	Pad += K_StationRelativeTolerance * std::max(std::abs(E.StartPos.X), std::abs(E.StartPos.Y));
	E.BoxMin.X -= Pad;
	E.BoxMin.Y -= Pad;
	E.BoxMax.X += Pad;
	E.BoxMax.Y += Pad;
}


static std::atomic<std::uint64_t> NextAlignmentSerial{1};

FTrackAlignment::~FTrackAlignment() = default;

FTrackAlignment::FTrackAlignment(FPassKey)
	: Serial(NextAlignmentSerial.fetch_add(1, std::memory_order_relaxed))
{
}

std::shared_ptr<const FTrackAlignment> FTrackConstruction::BuildHorizontal(
	std::span<const FHorizontalElementDesc> Elements, EHorizontalError* OutError)
{
	auto Alignment = BuildPlan(Elements, OutError);
	if (Alignment)
	{
		Alignment->Profile.push_back({FStation{}, Alignment->HorizontalLength, 0, 0, 0, {}});
		Alignment->Length3D = FTrackDistance(Alignment->HorizontalLength);
	}
	return Alignment;
}

std::shared_ptr<const FTrackAlignment> FTrackConstruction::BuildWithProfile(
	std::span<const FHorizontalElementDesc> Elements, std::span<const FProfilePointDesc> Points,
	double MaxGradeBreak, EProfileError* OutError, EHorizontalError* HorizontalError)
{
	return BuildProfiledPlan(Elements, Points, MaxGradeBreak, OutError, HorizontalError);
}

std::shared_ptr<const FTrackAlignment> FTrackConstruction::BuildWithCant(
	std::span<const FHorizontalElementDesc> Elements, std::span<const FProfilePointDesc> Points,
	std::span<const FCantPointDesc> CantPoints, FTrackGaugeDesc Gauge, ECantPivot Pivot,
	ECantError* Error, double MaxGradeBreak, bool* OutCantSignMismatch)
{
	if (Error) *Error = ECantError::None;
	if (OutCantSignMismatch) *OutCantSignMismatch = false;
	auto A = BuildProfiledPlan(Elements, Points, MaxGradeBreak, nullptr, nullptr);
	if (!A) return nullptr;

	const auto Result = BuildCant(CantPoints, FStation(A->HorizontalLength), Gauge, Pivot, A->Cant);
	if (Error) *Error = Result;
	if (Result != ECantError::None) return nullptr;
	A->GaugeParams = Gauge;
	A->CantPivot = Pivot;

	if (OutCantSignMismatch)
	{
		*OutCantSignMismatch = CheckCantSign(A->Horizontal, A->Cant, A->HorizontalLength, nullptr);
	}
	return A;
}

std::shared_ptr<FTrackAlignment> FTrackConstruction::BuildProfiledPlan(
	std::span<const FHorizontalElementDesc> Elements, std::span<const FProfilePointDesc> Points,
	double MaxGradeBreak, EProfileError* OutError, EHorizontalError* HorizontalError)
{
	if (OutError) *OutError = EProfileError::None;
	auto Alignment = BuildPlan(Elements, HorizontalError);
	if (!Alignment) return nullptr;

	if (!FillProfile(*Alignment, Points, MaxGradeBreak, OutError)) return nullptr;
	return Alignment;
}

bool FTrackConstruction::FillProfile(FTrackAlignment& A, std::span<const FProfilePointDesc> Points,
	double MaxGradeBreak, EProfileError* OutError)
{
	const auto Error = BuildProfile(Points, FStation(A.HorizontalLength), MaxGradeBreak, A.Profile);
	if (Error != EProfileError::None)
	{
		if (OutError) *OutError = Error;
		return false;
	}

	return FillDistances(A, OutError);
}

bool FTrackConstruction::FillDistances(FTrackAlignment& A, EProfileError* OutError, FTrackBuildReport* Report)
{
	// Neumaier prefixes in reference-line metres, independent of plan segmentation.
	double Sum = 0, Correction = 0;
	for (auto& E : A.Profile)
	{
		E.CumulativeDistance3D = FTrackDistance(Sum + Correction);
		const double Length = ProfileMath::Distance(E, E.Length);
		const double Next = Sum + Length;
		Correction += Sum >= Length ? (Sum - Next) + Length : (Length - Next) + Sum;
		Sum = Next;
		const double End = Sum + Correction;
		if (!std::isfinite(End) || End <= E.CumulativeDistance3D.Value)
		{
			if (Report)
			{
				const auto Rule = std::isfinite(End) ? ETrackIssueCode::NonMonotonicStations : ETrackIssueCode::NonFinite;
				Report->Issues.push_back({ETrackIssueSeverity::Error, Rule, {}, E.StartStation.Value,
					End, E.CumulativeDistance3D.Value, "Profile.Distance"});
			}
			if (OutError) *OutError = std::isfinite(End) ? EProfileError::NonMonotonicStations : EProfileError::NonFinite;
			return false;
		}
	}
	A.Length3D = FTrackDistance(Sum + Correction);
	return true;
}

FTrackPlanPose EvaluateElementEnd(const FHorizontalElementDesc& D)
{
	constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
	const double Turn = (std::max)(std::abs(D.StartCurvature), std::abs(D.EndCurvature)) * D.Length;
	if (!std::isfinite(D.Length) || D.Length <= 0 || !std::isfinite(Turn) || Turn > K_ClothoidHeadingLimit * 1000) return {{NaN, NaN}, NaN};
	FHorizontalElement E{D.Id, D.Type, FStation(), D.Length, D.StartPosition, D.StartHeading, D.StartCurvature, D.EndCurvature, 0, {}, {}, {}};
	if (D.Type == EHorizontalElementType::Clothoid)
	{
		if (Turn > K_ClothoidHeadingLimit) return {{NaN, NaN}, NaN};
		E.Rate = (E.K1 - E.K0) / E.Length;
		BuildClothoidKnots(E);
	}
	return {PlanPosition(E, E.Length), PlanHeading(E, E.Length)};
}

std::shared_ptr<FTrackAlignment> FTrackConstruction::BuildPlan(
	std::span<const FHorizontalElementDesc> Elements, EHorizontalError* OutError,
	const FTrackAlignmentDesc* Desc, const FTrackValidationPolicy* Policy, FTrackBuildReport* Report)
{
	using Code = ETrackIssueCode;
	using Error = EHorizontalError;
	if (OutError) *OutError = Error::None;
	if (Elements.empty() || Elements.size() > (std::numeric_limits<std::int32_t>::max)())
	{
		if (OutError) *OutError = Error::MissingData;
		if (Report) Report->Issues.push_back({ETrackIssueSeverity::Error, Code::MissingData, {}, 0, 0, 1, "Horizontal"});
		return nullptr;
	}
	auto A = std::make_shared<FTrackAlignment>(FTrackAlignment::FPassKey{});
	A->Horizontal.reserve(Elements.size());
	std::map<FTrackElementId, std::int32_t> Ids;
	double Sum = 0, Correction = 0;
	bool KnownLength = true, HaveEnd = false;
	FTrackVec2 EndPosition{};
	double EndHeading = 0;
	for (std::size_t I = 0; I < Elements.size(); ++I)
	{
		const auto& D = Elements[I];
		const double Start = Sum + Correction;
		bool Valid = true;
		auto Fail = [&](Error Legacy, Code Rule, const char* Field, double Value = 0, double Limit = 0)
		{
			Valid = false;
			if (OutError && *OutError == Error::None) *OutError = Legacy;
			if (Report) Report->Issues.push_back({ETrackIssueSeverity::Error, Rule, D.Id, Start, Value, Limit, Field});
		};
		auto Warn = [&](Code Rule, const char* Field, double Value, double Limit)
		{
			Report->Issues.push_back({ETrackIssueSeverity::Warning, Rule, D.Id, Start, Value, Limit, Field});
		};
		auto Finite = [&](double Value, const char* Field)
		{
			if (!std::isfinite(Value)) Fail(Error::NonFinite, Code::NonFinite, Field, Value);
			return std::isfinite(Value);
		};
		if (!D.Id.IsValid() || (Report && !Ids.emplace(D.Id, static_cast<std::int32_t>(I)).second))
		{
			Fail(Error::ElementId, Code::ElementId, "Id");
			// Identity defects do not prevent checking subsequent geometry.
			if (Report) Valid = true;
		}

		Finite(D.StartPosition.X, "StartPosition.X");
		Finite(D.StartPosition.Y, "StartPosition.Y");
		Finite(D.StartHeading, "StartHeading");
		if (!Finite(D.Length, "Length") || D.Length <= 0)
		{
			if (D.Length <= 0 && std::isfinite(D.Length))
				Fail(Error::NonPositiveLength, Code::NonPositiveLength, "Length", D.Length);
			KnownLength = false;
		}
		else
		{
			// Neumaier: retain the rounding residual separately for every prefix.
			const double Next = Sum + D.Length;
			const double Residual = Sum >= D.Length ? (Sum - Next) + D.Length : (D.Length - Next) + Sum;
			const double End = Next + (Correction + Residual);
			if (!std::isfinite(End) || End <= Start)
			{
				Fail(Error::NonMonotonicStations, Code::NonMonotonicStations, "Length", D.Length);
				KnownLength = false;
			}
			else
			{
				Sum = Next;
				Correction += Residual;
			}
		}

		const bool Spiral = D.Type == EHorizontalElementType::Clothoid;
		const bool Straight = D.Type == EHorizontalElementType::Straight;
		const bool Supported = Spiral || Straight || D.Type == EHorizontalElementType::Arc;
		if (!Supported) Fail(Error::UnsupportedType, Code::UnsupportedType, "Type", static_cast<int>(D.Type));
		const bool K0Valid = Finite(D.StartCurvature, "StartCurvature");
		const bool K1Valid = Finite(D.EndCurvature, "EndCurvature");
		if (K0Valid && K1Valid)
		{
			if (Supported && !Spiral && (D.StartCurvature != D.EndCurvature || Straight != (D.StartCurvature == 0)))
				Fail(Error::TypeCurvatureMismatch, Code::TypeCurvatureMismatch, "Curvature", D.StartCurvature, D.EndCurvature);
			const double K = std::max(std::abs(D.StartCurvature), std::abs(D.EndCurvature));
			if (K > 1) Fail(Error::CurvatureSanity, Code::CurvatureSanity, "Curvature", K, 1);
			if (Spiral && std::isfinite(D.Length) && K * D.Length > K_ClothoidHeadingLimit)
				Fail(Error::ClothoidTooLong, Code::ClothoidTooLong, "Length", K * D.Length, K_ClothoidHeadingLimit);
			if (Report && Spiral && D.StartCurvature == D.EndCurvature)
				Warn(Code::EqualCurvatureClothoid, "Curvature", D.StartCurvature, D.EndCurvature);
			if (Policy && K > 0 && 1 / K < Policy->MinRadius)
				Warn(Code::RadiusBelowRule, "Radius", 1 / K, Policy->MinRadius);
		}

		const bool Derive = Desc && Desc->bDeriveStartPoses;
		const auto P = Derive ? (I ? EndPosition : Desc->StartPosition) : D.StartPosition;
		const double H = Derive ? (I ? EndHeading : Desc->StartHeading) : D.StartHeading;
		const bool CanChain = HaveEnd;
		HaveEnd = false;
		if (!Report && !Valid) return nullptr;
		if ((Derive && I && !CanChain) || !std::isfinite(P.X) || !std::isfinite(P.Y) || !std::isfinite(H)) continue;
		if (Report)
		{
			const double Magnitude = std::hypot(P.X, P.Y);
			if (Magnitude > 1e7) Fail(Error::NonFinite, Code::PoseSanity, "StartPosition", Magnitude, 1e7);
			if (std::abs(H) > 4 * K_Pi) Fail(Error::NonFinite, Code::PoseSanity, "StartHeading", H, 4 * K_Pi);
		}
		const double Heading = WrapAngle(H);
		if (CanChain && Report)
		{
			const double Gap = std::hypot(P.X - EndPosition.X, P.Y - EndPosition.Y);
			const double Kink = std::abs(WrapAngle(Heading - EndHeading));
			if (Gap > Policy->MaxPositionGap)
				Report->Issues.push_back({ETrackIssueSeverity::Error, Code::PositionGap, D.Id, Start, Gap, Policy->MaxPositionGap, "StartPosition"});
			if (Kink > Policy->MaxHeadingKink)
				Report->Issues.push_back({ETrackIssueSeverity::Error, Code::HeadingKink, D.Id, Start, Kink, Policy->MaxHeadingKink, "StartHeading"});
			const double Delta = D.StartCurvature - A->Horizontal.back().K1;
			if (Delta != 0 && K0Valid) A->CurvatureJumps.push_back({FStation(Start), Delta});
			if (K0Valid && Policy->bRequireCurvatureContinuity && std::abs(Delta) > Policy->MaxCurvatureJump)
				Warn(Code::CurvatureJump, "StartCurvature", Delta, Policy->MaxCurvatureJump);
		}
		if (!Valid) continue;
		FHorizontalElement E{D.Id, D.Type, FStation(Start), D.Length, P, Heading, D.StartCurvature, D.EndCurvature, 0, {}, {}, {}};
		if (Spiral)
		{
			E.Rate = (E.K1 - E.K0) / E.Length;
			if (!std::isfinite(E.Rate))
			{
				Fail(Error::NonFinite, Code::NonFinite, "Rate", E.Rate);
				if (!Report) return nullptr;
				continue;
			}
			BuildClothoidKnots(E);
		}
		EndPosition = PlanPosition(E, E.Length);
		EndHeading = PlanHeading(E, E.Length);
		if (!std::isfinite(EndPosition.X) || !std::isfinite(EndPosition.Y) || !std::isfinite(EndHeading))
		{
			Fail(Error::NonFinite, Code::NonFinite, "EndPose");
			if (!Report) return nullptr;
			continue;
		}
		BuildPlanBox(E, EndPosition);
		HaveEnd = true;
		A->Horizontal.push_back(std::move(E));
	}
	for (const auto& Entry : Ids) A->IdIndex.push_back(Entry.second);
	A->HorizontalLength = KnownLength ? Sum + Correction : std::numeric_limits<double>::quiet_NaN();
	return A;
}
}

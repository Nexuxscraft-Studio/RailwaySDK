#include "TurnoutCore/TurnoutPaths.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Turnouts
{
using EKind = ETurnoutIssueKind;
using ECode = ETurnoutIssueCode;
using Track::FTrackAlignmentDesc;
using Track::FTrackElementId;
using Track::FHorizontalElementDesc;
using Track::EHorizontalElementType;
using Track::ECantPivot;
using Track::FTrackBuildReport;
using Track::FTrackAlignmentBuilder;
using Track::FProfilePointDesc;
using Track::FCantPointDesc;
using Track::FStation;
using Track::EOutOfRangePolicy;
using Track::ETrackSide;
using Track::WrapAngle;
using Track::K_PositionGap;
using Track::K_StationAbsoluteTolerance;

int RequiredSpans(double ArcAngle, double Radius, double LargestHeading, const FInclinedPlane& Plane, double Tolerance)
{
	const double Grade = std::abs(Plane.Grade);
	if (!(ArcAngle > 0) || !(Radius > 0) || !(Tolerance > 0) || !std::isfinite(Grade) || Grade == 0) return 1;
	// Bounds of section 8.3. The height bound leaves out the shortened curves (about 1e-8 m); the error itself is a third of it.
	const double ForHeight = ArcAngle * std::cbrt(Grade * Radius / (96 * Tolerance));
	const double ForCant = ArcAngle * std::sqrt(Plane.CantReferenceWidth * Grade * std::abs(std::sin(LargestHeading)) / (8 * Tolerance));
	const double Count = std::ceil((std::max)({1.0, ForHeight, ForCant}));
	return Count < std::numeric_limits<int>::max() ? static_cast<int>(Count) : std::numeric_limits<int>::max();
}

namespace
{
void FillElements(FTrackAlignmentDesc& Desc, const FPlanPath& Path, const std::function<FTrackElementId()>& NewId)
{
	for (const FPlanSegment& E : Path.GetSegments())
	{
		FHorizontalElementDesc Element;
		Element.Id = NewId();
		Element.Type = E.Curvature == 0 ? EHorizontalElementType::Straight : EHorizontalElementType::Arc;
		Element.Length = E.Length;
		Element.StartCurvature = Element.EndCurvature = E.Curvature;
		Desc.Horizontal.push_back(Element);
	}
}

bool FillHeights(FTrackAlignmentDesc& Desc, const FPlanPath& Path, const FInclinedPlane& Plane, int FixedSpans)
{
	const auto Height = [&](double S) { return Plane.HeightAt(Path.Evaluate(S).Position.X); };
	const auto Grade = [&](double S) { return Plane.GradeAt(Path.Evaluate(S).Heading); };
	const auto AddCant = [&](double S)
	{
		if (Desc.Cant.empty() || S > Desc.Cant.back().Station) Desc.Cant.push_back({S, Plane.CantHeightAt(Path.Evaluate(S).Heading)});
	};
	const double Length = Path.GetLength();
	Desc.Profile.push_back({0, Height(0), 0});
	AddCant(0);
	if (Plane.Grade != 0)
	{
		for (const FPlanSegment& E : Path.GetSegments())
		{
			if (E.Curvature == 0) continue;
			const double End = &E == &Path.GetSegments().back() ? Length : (&E + 1)->Station;
			const double Largest = (std::max)(std::abs(E.Heading), std::abs(Path.Evaluate(End).Heading));
			const double Fits = std::floor(E.Length / K_ShortestSpan);
			if (Fits < 1) return false;
			const int Wanted = FixedSpans > 0 ? FixedSpans : RequiredSpans(std::abs(E.Curvature) * E.Length, 1 / std::abs(E.Curvature), Largest, Plane);
			if (Wanted > Fits || Wanted > K_MostSpans) return false;
			const double Width = E.Length / Wanted;
			for (int I = 0; I < Wanted; ++I)
			{
				// Vertices on the tangents of both ends. The curves end 1 mm before the span: RailwayTrack and the meshes need
				// places that are equal or clearly apart. Height and grade at the span ends stay exact.
				const double P = E.Station + Width * I;
				const double Q = I + 1 == Wanted ? End : E.Station + Width * (I + 1);
				Desc.Profile.push_back({P + Width / 4, Height(P) + Grade(P) * Width / 4, Width / 2 - K_VerticalCurveGap});
				Desc.Profile.push_back({Q - Width / 4, Height(Q) - Grade(Q) * Width / 4, Width / 2 - K_VerticalCurveGap});
				AddCant(P);
				AddCant(Q);
			}
		}
	}
	Desc.Profile.push_back({Length, Height(Length), 0});
	AddCant(Length);
	return true;
}
}

std::optional<FTurnoutAlignments> MakeAlignments(const FTurnoutPlan& Plan, const FTurnoutPlacement& Placement,
	const std::function<FTrackElementId()>& NewId, FTurnoutReport& Report)
{
	const auto Fail = [&](ECode Code, const char* Field, double Value = 0, double Limit = 0)
	{
		Report.Add(EKind::Invalid, Code, Field, Value, Limit);
		return std::nullopt;
	};
	if (!NewId) return Fail(ECode::PathsInvalid, "NewId");
	if (Plan.Through.GetSegments().empty()) return Fail(ECode::PathsInvalid, "Through");
	if (Plan.Diverging.GetSegments().empty()) return Fail(ECode::PathsInvalid, "Diverging");
	const std::pair<const char*, double> Values[] = {{"Gauge", Plan.Gauge}, {"Plane.CantReferenceWidth", Plan.Plane.CantReferenceWidth},
		{"Plane.Grade", Plan.Plane.Grade}, {"Plane.Elevation", Plan.Plane.Elevation}, {"GaugeMeasurementDepth", Plan.GaugeMeasurementDepth},
		{"Position.X", Placement.Position.X}, {"Position.Y", Placement.Position.Y}, {"Heading", Placement.Heading}};
	for (const auto& [Field, Value] : Values)
		if (!std::isfinite(Value)) return Fail(ECode::NonFinite, Field, Value);
	if (Plan.Gauge <= 0) return Fail(ECode::GaugeInvalid, "Gauge", Plan.Gauge);
	if (Plan.Plane.CantReferenceWidth <= Plan.Gauge)
		return Fail(ECode::GaugeInvalid, "Plane.CantReferenceWidth", Plan.Plane.CantReferenceWidth, Plan.Gauge);
	if (Plan.GaugeMeasurementDepth < 0) return Fail(ECode::GaugeInvalid, "GaugeMeasurementDepth", Plan.GaugeMeasurementDepth);
	if (Placement.SpansPerArc < 0) return Fail(ECode::PathsInvalid, "SpansPerArc", Placement.SpansPerArc);
	FTurnoutAlignments Result;
	const std::pair<FTrackAlignmentDesc*, const FPlanPath*> Both[] = {{&Result.Through, &Plan.Through}, {&Result.Diverging, &Plan.Diverging}};
	for (const auto& [Desc, Path] : Both)
	{
		Desc->GaugeParams = {Plan.Gauge, Plan.Plane.CantReferenceWidth, Plan.GaugeMeasurementDepth};
		Desc->CantPivot = ECantPivot::Centerline;
		Desc->StartPosition = Placement.Position;
		Desc->StartHeading = Placement.Heading;
		FillElements(*Desc, *Path, NewId);
		if (!FillHeights(*Desc, *Path, Plan.Plane, Placement.SpansPerArc))
			return Fail(ECode::ElementTooShort, "SpansPerArc", Placement.SpansPerArc, K_ShortestSpan);
	}
	return Result;
}

std::optional<FTurnoutPlan> ReadAlignments(const FTurnoutAlignments& Stored, FTurnoutReport& Report,
	FTurnoutPathReports* PathReports)
{
	const FTrackAlignmentDesc& T = Stored.Through;
	const FTrackAlignmentDesc& D = Stored.Diverging;
	bool bOk = true;
	const auto Fail = [&](EKind Kind, ECode Code, const char* Field, double Value = 0, double Limit = 0)
	{
		Report.Add(Kind, Code, Field, Value, Limit);
		bOk = false;
	};

	// Limits of this build come first: such paths are correct track, only not a turnout that can be calculated now.
	for (const FHorizontalElementDesc& E : T.Horizontal)
		if (E.Type != EHorizontalElementType::Straight)
		{
			Fail(EKind::Unsupported, ECode::ThroughNotStraight, "Through", E.StartCurvature);
			break;
		}
	for (const FHorizontalElementDesc& E : D.Horizontal)
		if (E.Type != EHorizontalElementType::Straight && E.Type != EHorizontalElementType::Arc)
		{
			Fail(EKind::Unsupported, ECode::ElementNotSupported, "Diverging", E.EndCurvature);
			break;
		}
	for (const FProfilePointDesc& P : T.Profile)
		if (P.VerticalCurveLength != 0)
		{
			Fail(EKind::Unsupported, ECode::ThroughVerticalCurve, "Through", P.Station);
			break;
		}
	const auto LargestCant = [](const FTrackAlignmentDesc& Desc)
	{
		double Largest = 0;
		for (const FCantPointDesc& P : Desc.Cant) Largest = (std::max)(Largest, std::abs(P.Cant));
		return Largest;
	};
	if (LargestCant(T) > K_PlaneTolerance) Fail(EKind::Unsupported, ECode::ThroughCanted, "Through", LargestCant(T), K_PlaneTolerance);
	// Without cant the pivot has no effect. With cant the profile would mean another height.
	if (T.CantPivot != ECantPivot::Centerline && LargestCant(T) > 0) Fail(EKind::Unsupported, ECode::PivotUnsupported, "Through", LargestCant(T));
	if (D.CantPivot != ECantPivot::Centerline && LargestCant(D) > 0) Fail(EKind::Unsupported, ECode::PivotUnsupported, "Diverging", LargestCant(D));
	if (!bOk) return std::nullopt;

	FTrackBuildReport BuildT, BuildD;
	const auto BuiltT = FTrackAlignmentBuilder::Build(T, {}, BuildT);
	const auto BuiltD = FTrackAlignmentBuilder::Build(D, {}, BuildD);
	if (PathReports) *PathReports = {BuildT, BuildD};
	if (!BuiltT || !BuiltD || !T.bDeriveStartPoses || !D.bDeriveStartPoses)
	{
		Fail(EKind::Invalid, ECode::PathsInvalid, BuiltT && T.bDeriveStartPoses ? "Diverging" : "Through");
		return std::nullopt;
	}
	const auto Same = [&](const char* Field, double Difference, double Limit)
	{
		if (!(std::abs(Difference) <= Limit)) Fail(EKind::Invalid, ECode::PathsInvalid, Field, Difference, Limit);
	};
	Same("Gauge", T.GaugeParams.Gauge - D.GaugeParams.Gauge, 1e-6);
	Same("CantReferenceWidth", T.GaugeParams.CantReferenceWidth - D.GaugeParams.CantReferenceWidth, 1e-6);
	Same("GaugeMeasurementDepth", T.GaugeParams.GaugeMeasurementDepth - D.GaugeParams.GaugeMeasurementDepth, 1e-6);
	Same("StartPosition", Length(T.StartPosition - D.StartPosition), K_PositionGap);
	Same("StartHeading", WrapAngle(T.StartHeading - D.StartHeading), 1e-8);
	Same("StartElevation", T.Profile.front().Elevation - D.Profile.front().Elevation, K_PositionGap);
	if (!bOk) return std::nullopt;

	const auto ReadPath = [](const FTrackAlignmentDesc& Desc)
	{
		std::vector<FPlanElement> Elements;
		for (const FHorizontalElementDesc& E : Desc.Horizontal) Elements.push_back({E.StartCurvature, E.Length});
		return FPlanPath::Make(Elements);
	};
	const auto PathT = ReadPath(T);
	const auto PathD = ReadPath(D);
	if (!PathT || !PathD)
	{
		Fail(EKind::Invalid, ECode::PathsInvalid, "Elements");
		return std::nullopt;
	}
	FTurnoutPlan Plan;
	Plan.Gauge = T.GaugeParams.Gauge;
	Plan.GaugeMeasurementDepth = T.GaugeParams.GaugeMeasurementDepth;
	Plan.Through = *PathT;
	Plan.Diverging = *PathD;
	const double Start = T.Profile.front().Elevation;
	Plan.Plane = {Start, (T.Profile.back().Elevation - Start) / PathT->GetLength(), T.GaugeParams.CantReferenceWidth};
	for (const FPlanSegment& E : PathD->GetSegments())
		if (E.Curvature != 0)
		{
			Plan.Hand = E.Curvature > 0 ? ETurnoutHand::Right : ETurnoutHand::Left;
			break;
		}

	// Heights and cant of the branch against the plane: every stored place, and points between them because of the curves.
	std::vector<double> Places;
	for (const FProfilePointDesc& P : D.Profile)
		for (double Side : {-0.5, 0.0, 0.5}) Places.push_back(P.Station + Side * P.VerticalCurveLength);
	for (const FCantPointDesc& P : D.Cant) Places.push_back(P.Station);
	for (const FPlanSegment& E : PathD->GetSegments()) Places.push_back(E.Station);
	std::sort(Places.begin(), Places.end());
	const std::size_t Stored0 = Places.size();
	for (std::size_t I = 0; I + 1 < Stored0; ++I)
		for (int Part = 1; Part < 8; ++Part) Places.push_back(Places[I] + (Places[I + 1] - Places[I]) * Part / 8);
	double WorstHeight = 0, WorstCant = 0;
	for (double S : Places)
	{
		const FStation Station(std::clamp(S, 0.0, PathD->GetLength()));
		const FPlanPose Pose = PathD->Evaluate(Station.Value);
		WorstHeight = (std::max)(WorstHeight, std::abs(BuiltD->EvaluateElevation(Station, EOutOfRangePolicy::Clamp).Value - Plan.Plane.HeightAt(Pose.Position.X)));
		WorstCant = (std::max)(WorstCant, std::abs(BuiltD->EvaluateCant(Station, ETrackSide::After, EOutOfRangePolicy::Clamp).Value.Height - Plan.Plane.CantHeightAt(Pose.Heading)));
	}
	const double Limit = K_PlaneTolerance + K_StationAbsoluteTolerance; // the second part for rounding of the evaluation
	if (WorstHeight > Limit) Fail(EKind::Invalid, ECode::PlaneMismatch, "Height", WorstHeight, Limit);
	if (WorstCant > Limit) Fail(EKind::Invalid, ECode::PlaneMismatch, "Cant", WorstCant, Limit);
	if (!bOk) return std::nullopt;
	return Plan;
}
}

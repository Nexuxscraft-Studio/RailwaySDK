#include "TurnoutCore/PlanPath.h"
#include "TurnoutCore/TurnoutConstants.h"
#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>

namespace Railway::Turnouts
{
using Track::FTrackVec2;

namespace
{
double StationTolerance(double Length)
{
	return Track::K_StationAbsoluteTolerance + Track::K_StationRelativeTolerance * Length;
}
}

FPlanPose EvaluateSegment(const FPlanSegment& Segment, double LocalStation)
{
	const double K = Segment.Curvature;
	if (K == 0 || LocalStation <= 0)
	{
		// In front of an arc only the margin of a search is used, about 1e-9 m. Its curvature is not visible there.
		const FTrackVec2 Direction{std::cos(Segment.Heading), std::sin(Segment.Heading)};
		return {Segment.Start + Direction * LocalStation, Track::WrapAngle(Segment.Heading + K * LocalStation), K};
	}
	Track::FHorizontalElementDesc Element;
	Element.Type = Track::EHorizontalElementType::Arc;
	Element.Length = LocalStation;
	Element.StartCurvature = Element.EndCurvature = K;
	Element.StartPosition = Segment.Start;
	Element.StartHeading = Segment.Heading;
	const Track::FTrackPlanPose End = Track::EvaluateElementEnd(Element);
	return {End.Position, Track::WrapAngle(End.Heading), K};
}

FPlanProjection ProjectOnSegment(const FPlanSegment& Segment, FTrackVec2 Point)
{
	const FTrackVec2 Direction{std::cos(Segment.Heading), std::sin(Segment.Heading)};
	const FTrackVec2 Delta = Point - Segment.Start;
	const double Along = Dot(Direction, Delta);
	const double Lateral = Cross(Direction, Delta);
	const double K = Segment.Curvature;
	if (K == 0) return {Along, Lateral};

	// With c = 1 - K * offset = distance from the centre * |K|, offset = (1 - c) / K. Written without the difference of two
	// nearly equal radii.
	const double Radial = 1 - K * Lateral;
	double Station = std::atan2(K * Along, Radial) / K;
	const double Turn = 2 * Track::K_Pi / std::abs(K);
	const double Margin = StationTolerance(Segment.Length);
	if (Station < -Margin) Station += Turn;
	if (Station > Segment.Length + Margin && Station - Turn >= -Margin) Station -= Turn;
	return {Station, (2 * Lateral - K * Dot(Delta, Delta)) / (1 + std::hypot(K * Along, Radial))};
}

std::optional<FPlanPath> FPlanPath::Make(std::span<const FPlanElement> Elements, FTrackVec2 Start, double Heading)
{
	if (!std::isfinite(Start.X) || !std::isfinite(Start.Y) || !std::isfinite(Heading)) return std::nullopt;
	FPlanPath Path;
	Path.Segments.reserve(Elements.size() + 1);
	FPlanPose Pose{Start, Track::WrapAngle(Heading), 0};
	double Sum = 0, Correction = 0;
	for (const FPlanElement& E : Elements)
	{
		if (!std::isfinite(E.Curvature) || !std::isfinite(E.Length) || E.Length <= 0
			|| std::abs(E.Curvature) * E.Length >= 2 * Track::K_Pi) return std::nullopt;
		Path.Segments.push_back({Sum + Correction, E.Length, E.Curvature, Pose.Position, Pose.Heading});
		Pose = EvaluateSegment(Path.Segments.back(), E.Length);
		if (!std::isfinite(Pose.Position.X) || !std::isfinite(Pose.Position.Y)) return std::nullopt;

		// The sum of RailwayTrack, so that element borders of a stored path have bitwise the same stations.
		const double Next = Sum + E.Length;
		Correction += Sum >= E.Length ? (Sum - Next) + E.Length : (E.Length - Next) + Sum;
		Sum = Next;
	}
	Path.Length = Sum + Correction;
	return Path;
}

FPlanPose FPlanPath::Evaluate(double Station) const
{
	const double Margin = StationTolerance(Length);
	if (Segments.empty() || !(Station >= -Margin && Station <= Length + Margin)) return {{K_NaN, K_NaN}, K_NaN, K_NaN};
	const auto Behind = std::upper_bound(Segments.begin(), Segments.end(), Station,
		[](double S, const FPlanSegment& E) { return S < E.Station; });
	const FPlanSegment& E = Behind == Segments.begin() ? Segments.front() : *(Behind - 1);
	return EvaluateSegment(E, Station - E.Station);
}

FTrackVec2 FPlanPath::OffsetPoint(double Station, double Offset) const
{
	const FPlanPose Pose = Evaluate(Station);
	return Pose.Position + FTrackVec2{-std::sin(Pose.Heading), std::cos(Pose.Heading)} * Offset;
}

std::optional<FPlanProjection> FPlanPath::Project(FTrackVec2 Point) const
{
	std::optional<FPlanProjection> Best;
	for (const FPlanSegment& E : Segments)
	{
		const FPlanProjection Hit = ProjectOnSegment(E, Point);
		const double Margin = StationTolerance(Length);
		if (!(Hit.Station >= -Margin && Hit.Station <= E.Length + Margin)) continue;
		if (!Best || std::abs(Hit.Offset) < std::abs(Best->Offset))
			Best = FPlanProjection{std::clamp(E.Station + Hit.Station, 0.0, Length), Hit.Offset};
	}
	return Best;
}

FPlanPath FPlanPath::Extended(double ByLength) const
{
	if (Segments.empty() || !(ByLength > 0)) return *this;
	FPlanPath Path = *this;
	const FPlanPose End = Evaluate(Length);
	Path.Segments.push_back({Length, ByLength, 0, End.Position, End.Heading});
	Path.Length = Length + ByLength;
	return Path;
}
}

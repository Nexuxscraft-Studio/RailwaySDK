#include "TrackCore/TrackEnds.h"
#include "TrackCore/TrackConstants.h"
#include <cmath>

namespace Railway::Track
{
FEnd Reverse(const FEnd& End)
{
	return {End.Position, WrapAngle(End.Heading + K_Pi), -End.Curvature, End.Elevation, -End.Grade, -End.Cant};
}

FEnd EndOf(const FTrackAlignment& Track, bool bAtStart)
{
	const auto Frame = Track.EvaluateTrackFrame(FStation(bAtStart ? 0 : Track.GetHorizontalLength()), bAtStart ? ETrackSide::After : ETrackSide::Before).Value;
	return {{Frame.ReferencePoint.X, Frame.ReferencePoint.Y}, Frame.Heading, Frame.Curvature.Horizontal, Frame.ReferencePoint.Z, Frame.Grade, Frame.Cant.Height};
}

bool FFit::IsContinuous() const
{
	return Distance <= K_PositionGap && Height <= K_PositionGap && Heading <= K_HeadingKink * 10 && Grade <= 1e-8 && Cant <= 1e-6;
}

bool FFit::HasCurvatureStep() const { return Curvature > 1e-9; }

FFit Compare(const FEnd& A, const FEnd& B)
{
	const FEnd Back = Reverse(B);
	return {Length(A.Position - B.Position), std::abs(A.Elevation - B.Elevation), std::abs(WrapAngle(A.Heading - Back.Heading)),
		std::abs(A.Grade - Back.Grade), std::abs(A.Curvature - Back.Curvature), std::abs(A.Cant - Back.Cant)};
}
}

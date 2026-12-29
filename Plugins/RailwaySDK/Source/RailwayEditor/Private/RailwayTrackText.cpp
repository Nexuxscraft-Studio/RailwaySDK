#include "RailwayTrackText.h"
#include <algorithm>

#define LOCTEXT_NAMESPACE "RailwayEditor"

FText RailwayTrackText::Number(double Value, int32 Digits)
{
	if (!FMath::IsFinite(Value)) return FText::FromString(FString::Printf(TEXT("%f"), Value));
	// With the decimal separator of the number fields
	FNumberFormattingOptions Options;
	Options.SetUseGrouping(false).SetMinimumFractionalDigits(Digits).SetMaximumFractionalDigits(Digits);
	return FText::AsNumber(FMath::Abs(Value) < 0.5 * FMath::Pow(10., -Digits) ? 0. : Value, &Options);
}

FText RailwayTrackText::Explain(const Railway::Edit::FChangeIssue& I)
{
	using enum Railway::Edit::EChange;
	const FText At = Number(I.Station, 2);
	switch (I.Code)
	{
	case NotFinite: return LOCTEXT("ChangeNotFinite2", "A value is not a number. Enter a number.");
	case TooShort: return FText::Format(LOCTEXT("ChangeTooShort2", "The segment would be {0} m long. The shortest possible length is {1} mm. Enter a longer length."), Number(I.Value, 3), Number(I.Limit * 1000, 0));
	case Radius: return FText::Format(LOCTEXT("ChangeRadius2", "A radius of {0} m is not possible. The smallest is {1} m. Enter a larger radius."), Number(I.Value, 3), Number(I.Limit, 0));
	case FullCircle: return FText::Format(LOCTEXT("ChangeCircle", "The curve would turn by a full circle or more. With this radius it must be shorter than {0} m."), Number(I.Limit, 2));
	case Kind: return LOCTEXT("ChangeKind2", "A curve needs a radius, and a straight has none. The kind of a segment cannot be changed. To get another kind, delete it at the end of the track and lay it again.");
	case SameCurvature: return LOCTEXT("ChangeSameCurvature2", "A transition would have the same curvature at both ends. Give the segments beside it different radii.");
	case OutOfTrack: return LOCTEXT("ChangeOutOfTrack2", "This place is not on the track. Choose a place between its start and its end.");
	case AtTrackEnd: return LOCTEXT("ChangeAtTrackEnd", "This place is the end of the track. Choose a place inside of it.");
	case NextToBorder: return FText::Format(LOCTEXT("ChangeNextToBorder", "This place is less than 1 mm beside the segment border at {0} m. Use the border itself or keep more distance."), Number(I.Value, 3));
	case NextToPoint: return FText::Format(LOCTEXT("ChangeNextToPoint", "There is already a point or the end of a vertical curve at {0} m. Keep more distance or use exactly that place."), Number(I.Value, 3));
	case FixedStraight: return LOCTEXT("ChangeFixedStraight", "With both ends fixed only a curve or transition can be changed. The straights beside it follow. Choose which side may move instead.");
	case FixedNeighbours: return LOCTEXT("ChangeFixedNeighbours", "With both ends fixed the curve needs a straight on both sides that can take up the change. Choose which side may move instead.");
	case FixedParallel: return LOCTEXT("ChangeFixedParallel2", "The straights before and behind the curve are parallel. Their lengths cannot take up the change, so both ends cannot stay. Choose which side may move instead.");
	case FixedTransition: return LOCTEXT("ChangeFixedTransition", "The transitions alone would turn further than the whole curve. Use a smaller radius or shorter transitions.");
	case FixedNoSpace: return FText::Format(LOCTEXT("ChangeFixedNoSpace2", "There is not enough space between the fixed ends. A straight beside the curve would be {0} m long. Use a smaller radius or shorter transitions, or choose which side may move instead."), Number(I.Value, 2));
	case FixedSide: return LOCTEXT("ChangeFixedSide2", "With this length the curve would have to turn to the other side. Use a shorter length, or choose which side may move instead.");
	case FixedGrade: return LOCTEXT("ChangeFixedGrade", "The track would get another length, and with one gradient from end to end the gradient at the fixed ends would change. Change the height at a place in between first, or choose which side may move.");
	case InsideCurve: return FText::Format(LOCTEXT("ChangeInsideCurve", "The place at {0} m lies inside of a vertical curve. Move or shorten that curve first."), At);
	case NoRoom: return FText::Format(LOCTEXT("ChangeNoRoom2", "There is no room for a vertical curve at {0} m. Shorten the vertical curves beside it, or keep more distance between the points."), At);
	case CurveOverlap: return FText::Format(LOCTEXT("ChangeCurveOverlap", "Vertical curves would overlap by {0} m before {1} m. Shorten one of them or keep more distance."), Number(I.Value, 2), At);
	case GradeLimit: return FText::Format(LOCTEXT("ChangeGradeLimit2", "The gradient at {0} m would be {1} per mille. The limit of the geometry is {2} per mille. Lower the higher point, raise the lower one, or keep more distance between them."), At, Number(I.Value * 1000, 1), Number(I.Limit * 1000, 0));
	case PointOrder: return FText::Format(LOCTEXT("ChangePointOrder2", "A point cannot pass its neighbour or the end of the track at {0} m. Keep it between them, or delete the neighbour first."), At);
	case EndPoint: return LOCTEXT("ChangeEndPoint", "The points at the ends of the track stay there. They can be raised and lowered but not moved along the track or deleted.");
	case NoGradeChange: return FText::Format(LOCTEXT("ChangeNoGradeChange2", "The gradient does not change at {0} m, so there is no vertical curve with a radius. Change the gradient before or after it first."), At);
	case JoinPlace: return FText::Format(LOCTEXT("ChangeJoinPlace2", "The ends are {0} m apart. Only ends in the same place can be joined. Lay track between them first."), Number(I.Value, 4));
	case JoinHeading: return FText::Format(LOCTEXT("ChangeJoinHeading2", "The directions differ by {0} degrees. Change the last segment of one track until both directions are equal."), Number(FMath::RadiansToDegrees(I.Value), 4));
	case JoinHeight: return FText::Format(LOCTEXT("ChangeJoinHeight2", "The heights differ by {0} m. Give both ends the same height in Height Profile."), Number(I.Value, 4));
	case JoinGrade: return FText::Format(LOCTEXT("ChangeJoinGrade", "The gradients differ by {0} per mille. Make them equal first."), Number(I.Value * 1000, 4));
	case JoinCant: return FText::Format(LOCTEXT("ChangeJoinCant2", "The cant differs by {0} mm. Give both ends the same cant in Height Profile."), Number(I.Value * 1000, 2));
	case JoinGauge: return FText::Format(LOCTEXT("ChangeJoinGauge2", "The gauges differ: {0} mm and {1} mm. Only tracks of one gauge can be joined."), Number(I.Value * 1000, 0), Number(I.Limit * 1000, 0));
	case JoinWidth: return FText::Format(LOCTEXT("ChangeJoinWidth2", "The reference widths of the cant differ: {0} mm and {1} mm. They can be connected instead of joined."), Number(I.Value * 1000, 1), Number(I.Limit * 1000, 1));
	case JoinPivot: return LOCTEXT("ChangeJoinPivot2", "The tracks turn around different axes when they have cant. They can be connected instead of joined.");
	case JoinShift: return FText::Format(LOCTEXT("ChangeJoinShift2", "The end of the added track would move by {0} mm. Not more than {1} mm is accepted. Connect the tracks instead of joining them."), Number(I.Value * 1000, 4), Number(I.Limit * 1000, 2));
	case GroundLimits: return LOCTEXT("GroundLimits", "Enter the largest gradient and the vertical radius first. The gradient must be above 0 and below 500 per mille.");
	case GroundGap: return FText::Format(LOCTEXT("GroundGap", "There are no elevation data at {0} m. Select height points on both sides of a part with data."), At);
	case GroundGrade: return FText::Format(LOCTEXT("GroundGrade2", "The fixed heights need a gradient of {0} per mille from {1} m on. The limit entered is {2} per mille. Enter a larger gradient, or change the heights of the selected points."), Number(I.Value * 1000, 2), At, Number(I.Limit * 1000, 2));
	case GroundNoWay: return FText::Format(LOCTEXT("GroundNoWay", "No profile was found with a vertical radius of {0} m and at most {1} per mille. Use a smaller radius, a larger gradient or a longer part."), Number(I.Value, 0), Number(I.Limit * 1000, 2));
	case CurvatureStep: return I.Value != 0 ? FText::Format(LOCTEXT("ChangeStep", "The curvature changes suddenly at {0} m. A transition avoids this."), At) : FText();
	case CurveShortened: return FText::Format(LOCTEXT("ChangeShortened", "The vertical curve at {0} m was shortened from {1} m to {2} m because there is no more room."), At, Number(I.Value, 3), Number(I.Limit, 3));
	case TransitionFollows: return LOCTEXT("ChangeFollows", "Transitions beside the curve take over its new curvature.");
	}
	return {};
}

FText RailwayTrackText::Errors(const std::vector<Railway::Edit::FChangeIssue>& Issues)
{
	TArray<FText> Lines;
	for (const auto& I : Issues)
		if (I.bError) Lines.Add(Explain(I));
	return FText::Join(INVTEXT(" "), Lines);
}

FText RailwayTrackText::Explain(const Railway::Track::FTrackIssue& I)
{
	using enum Railway::Track::ETrackIssueCode;
	const FText At = Number(I.Station, 2);
	if (I.Code == CantRampTransitionMismatch) return FText::Format(LOCTEXT("RampMismatch", "The cant ramp at {0} m does not lie on a transition of the curvature."), At);
	if (I.Code == CantSignMismatch) return FText::Format(LOCTEXT("CantSign", "The cant at {0} m raises the inner rail of the curve."), At);
	return {};
}

FText RailwayTrackText::WhyNotBuilt(const Railway::Track::FTrackBuildReport& Report)
{
	using enum Railway::Track::ETrackIssueCode;
	const auto Found = std::find_if(Report.Issues.begin(), Report.Issues.end(), [](const auto& I) { return I.Severity == Railway::Track::ETrackIssueSeverity::Error; });
	if (Found == Report.Issues.end()) return LOCTEXT("BuildUnknown", "This geometry cannot be calculated. Undo the last input or enter other values.");
	FText Why;
	switch (Found->Code)
	{
	case NonFinite: Why = LOCTEXT("BuildNumber", "A value is not a number or too large. Enter another value."); break;
	case NonPositiveLength: Why = LOCTEXT("BuildLength", "A segment has no length. Enter a length above 0."); break;
	case CurvatureSanity: Why = LOCTEXT("BuildRadius", "The radius is smaller than 1 m. Enter a larger one."); break;
	case ClothoidTooLong: Why = LOCTEXT("BuildClothoid", "The transition would turn too far. Use a shorter transition or a larger radius."); break;
	case TypeCurvatureMismatch: Why = LOCTEXT("BuildCurvature", "A transition needs different radii at its ends, and a curve one radius. Enter other radii."); break;
	case PositionGap: Why = LOCTEXT("BuildGap", "Two segments do not meet. Choose which side may move instead of keeping both ends."); break;
	case HeadingKink: Why = LOCTEXT("BuildKink", "The track would have a bend between two segments. Choose which side may move instead of keeping both ends."); break;
	case PoseSanity: Why = LOCTEXT("BuildFar", "The track is too far away from the origin of the route. Lay it nearer to the origin."); break;
	case GradeSanity: Why = LOCTEXT("BuildGrade", "The gradient would be 500 per mille or more. Lower the higher point, raise the lower one, or keep more distance between them."); break;
	case GradeBreak: Why = LOCTEXT("BuildBreak", "The gradient changes suddenly. Enter a longer vertical curve."); break;
	case VerticalCurveOverlap: Why = LOCTEXT("BuildOverlap", "Two vertical curves overlap. Shorten one of them or keep more distance between the points."); break;
	case InvalidCurveLength: Why = LOCTEXT("BuildCurve", "The length of a vertical curve is not possible here. Enter a shorter one, or 0."); break;
	case ProfileCoverage: Why = LOCTEXT("BuildProfile", "The height points do not reach from the start to the end of the track. Undo the last change."); break;
	case CantCoverage: Why = LOCTEXT("BuildCantEnds", "The cant points do not reach from the start to the end of the track. Undo the last change."); break;
	case NonMonotonicStations: Why = LOCTEXT("BuildOrder", "Two points are in the same place or in the wrong order. Move one of them."); break;
	case CantExceedsWidth: Why = LOCTEXT("BuildCant", "The cant is larger than the distance of the rails allows. Enter a smaller one."); break;
	case GaugeParameters: case GaugeMismatchRule: Why = LOCTEXT("BuildGauge", "The gauge does not fit the distance of the rails. Check the gauge and the construction."); break;
	default: Why = LOCTEXT("BuildData", "The data of this track are not complete. Undo the last change, or read the reason in Route Validation."); break;
	}
	return FText::Format(LOCTEXT("BuildAt", "Not possible at {0} m: {1}"), Number(Found->Station, 2), Why);
}

#undef LOCTEXT_NAMESPACE

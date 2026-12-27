#include "RailwayTrackText.h"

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
	case NotFinite: return LOCTEXT("ChangeNotFinite", "A value is not a number.");
	case TooShort: return FText::Format(LOCTEXT("ChangeTooShort", "The segment would be {0} m long. The shortest possible length is {1} mm."), Number(I.Value, 3), Number(I.Limit * 1000, 0));
	case Radius: return FText::Format(LOCTEXT("ChangeRadius", "A radius of {0} m is not possible. The smallest is {1} m."), Number(I.Value, 3), Number(I.Limit, 0));
	case FullCircle: return FText::Format(LOCTEXT("ChangeCircle", "The curve would turn by a full circle or more. With this radius it must be shorter than {0} m."), Number(I.Limit, 2));
	case Kind: return LOCTEXT("ChangeKind", "A curve needs a radius, and a straight has none. The kind of a segment cannot be changed.");
	case SameCurvature: return LOCTEXT("ChangeSameCurvature", "A transition would have the same curvature at both ends.");
	case OutOfTrack: return LOCTEXT("ChangeOutOfTrack", "This place is not on the track.");
	case AtTrackEnd: return LOCTEXT("ChangeAtTrackEnd", "This place is the end of the track. Choose a place inside of it.");
	case NextToBorder: return FText::Format(LOCTEXT("ChangeNextToBorder", "This place is less than 1 mm beside the segment border at {0} m. Use the border itself or keep more distance."), Number(I.Value, 3));
	case NextToPoint: return FText::Format(LOCTEXT("ChangeNextToPoint", "There is already a point or the end of a vertical curve at {0} m. Keep more distance or use exactly that place."), Number(I.Value, 3));
	case FixedStraight: return LOCTEXT("ChangeFixedStraight", "With both ends fixed only a curve or transition can be changed. The straights beside it follow. Choose which side may move instead.");
	case FixedNeighbours: return LOCTEXT("ChangeFixedNeighbours", "With both ends fixed the curve needs a straight on both sides that can take up the change. Choose which side may move instead.");
	case FixedParallel: return LOCTEXT("ChangeFixedParallel", "The straights before and behind the curve are parallel. Their lengths cannot take up the change, so both ends cannot stay.");
	case FixedTransition: return LOCTEXT("ChangeFixedTransition", "The transitions alone would turn further than the whole curve. Use a smaller radius or shorter transitions.");
	case FixedNoSpace: return FText::Format(LOCTEXT("ChangeFixedNoSpace", "There is not enough space between the fixed ends. A straight beside the curve would be {0} m long."), Number(I.Value, 2));
	case FixedSide: return LOCTEXT("ChangeFixedSide", "With this length the curve would have to turn to the other side.");
	case FixedGrade: return LOCTEXT("ChangeFixedGrade", "The track would get another length, and with one gradient from end to end the gradient at the fixed ends would change. Change the height at a place in between first, or choose which side may move.");
	case InsideCurve: return FText::Format(LOCTEXT("ChangeInsideCurve", "The place at {0} m lies inside of a vertical curve. Move or shorten that curve first."), At);
	case NoRoom: return FText::Format(LOCTEXT("ChangeNoRoom", "There is no room for a vertical curve at {0} m."), At);
	case CurveOverlap: return FText::Format(LOCTEXT("ChangeCurveOverlap", "Vertical curves would overlap by {0} m before {1} m. Shorten one of them or keep more distance."), Number(I.Value, 2), At);
	case GradeLimit: return FText::Format(LOCTEXT("ChangeGradeLimit", "The gradient at {0} m would be {1} per mille. The limit of the geometry is {2} per mille."), At, Number(I.Value * 1000, 1), Number(I.Limit * 1000, 0));
	case PointOrder: return FText::Format(LOCTEXT("ChangePointOrder", "A point cannot pass its neighbour or the end of the track at {0} m."), At);
	case EndPoint: return LOCTEXT("ChangeEndPoint", "The points at the ends of the track stay there. They can be raised and lowered but not moved along the track or deleted.");
	case NoGradeChange: return FText::Format(LOCTEXT("ChangeNoGradeChange", "The gradient does not change at {0} m, so there is no vertical curve with a radius."), At);
	case JoinPlace: return FText::Format(LOCTEXT("ChangeJoinPlace", "The ends are {0} m apart."), Number(I.Value, 4));
	case JoinHeading: return FText::Format(LOCTEXT("ChangeJoinHeading", "The directions differ by {0} degrees."), Number(FMath::RadiansToDegrees(I.Value), 4));
	case JoinHeight: return FText::Format(LOCTEXT("ChangeJoinHeight", "The heights differ by {0} m."), Number(I.Value, 4));
	case JoinGrade: return FText::Format(LOCTEXT("ChangeJoinGrade", "The gradients differ by {0} per mille. Make them equal first."), Number(I.Value * 1000, 4));
	case JoinCant: return FText::Format(LOCTEXT("ChangeJoinCant", "The cant differs by {0} mm."), Number(I.Value * 1000, 2));
	case JoinGauge: return FText::Format(LOCTEXT("ChangeJoinGauge", "The gauges differ: {0} mm and {1} mm."), Number(I.Value * 1000, 0), Number(I.Limit * 1000, 0));
	case JoinWidth: return FText::Format(LOCTEXT("ChangeJoinWidth", "The reference widths of the cant differ: {0} mm and {1} mm."), Number(I.Value * 1000, 1), Number(I.Limit * 1000, 1));
	case JoinPivot: return LOCTEXT("ChangeJoinPivot", "The tracks turn around different axes when they have cant.");
	case JoinShift: return FText::Format(LOCTEXT("ChangeJoinShift", "The end of the added track would move by {0} mm. Not more than {1} mm is accepted."), Number(I.Value * 1000, 4), Number(I.Limit * 1000, 2));
	case GroundLimits: return LOCTEXT("GroundLimits", "Enter the largest gradient and the vertical radius first. The gradient must be above 0 and below 500 per mille.");
	case GroundGap: return FText::Format(LOCTEXT("GroundGap", "There are no elevation data at {0} m. Select height points on both sides of a part with data."), At);
	case GroundGrade: return FText::Format(LOCTEXT("GroundGrade", "The fixed heights need a gradient of {0} per mille from {1} m on. The limit entered is {2} per mille."), Number(I.Value * 1000, 2), At, Number(I.Limit * 1000, 2));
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

#undef LOCTEXT_NAMESPACE

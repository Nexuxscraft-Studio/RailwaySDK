#pragma once

#include "EditCore/TrackGeometryEdit.h"
#include "Internationalization/Text.h"

/** Words for the results of EditCore. */
namespace RailwayTrackText
{
	FText Number(double Value, int32 Digits);
	FText Explain(const Railway::Edit::FChangeIssue& Issue);
	/** All errors in one text, or empty. */
	FText Errors(const std::vector<Railway::Edit::FChangeIssue>& Issues);
	/** Reason why the builder refuses a geometry, its place and what to do. */
	FText WhyNotBuilt(const Railway::Track::FTrackBuildReport& Report);
	/** A warning of the builder. Empty if it has no meaning for the user. */
	FText Explain(const Railway::Track::FTrackIssue& Issue);
}

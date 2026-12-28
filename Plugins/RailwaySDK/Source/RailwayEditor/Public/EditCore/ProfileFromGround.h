#pragma once

// A proposal for the heights of a track from the heights of the terrain. Standard library and TrackCore only; metres, route-local.
// The limits come from the caller; there are none built in. Method and limits: Docs/RailwayEditor/TRACK_EDITING_MATHEMATICS.md.

#include "EditCore/TrackGeometryEdit.h"

namespace Railway::Edit
{
/** Terrain below the track, sorted by station. A height that is not a number is a place without data. */
struct FGroundPoint
{
	double Station = 0, Height = 0;
};

struct FGroundWish
{
	std::size_t First = 0, Last = 0; // points of the tidy profile; their stations and heights stay, everything outside stays
	double MaxGrade = 0; // of every new gradient, as a ratio
	double Radius = 0; // of every new vertical curve, m
	double Above = 0; // wanted height of the top of rail above the terrain, m; may be negative
	bool bKeepStartGrade = false, bKeepEndGrade = false; // at the ends of the track, where another track is connected
};

/**
 * Few gradients that stay close to the terrain. Refuses with a reason instead of leaving a limit: no data, the fixed heights need a
 * steeper gradient, or the curves have no room. The search is a heuristic on a grid, not a proof that there is no better profile.
 */
RAILWAYEDITOR_API FChanged ProfileFromGround(const FTrackAlignmentDesc& Track, std::span<const FGroundPoint> Ground, const FGroundWish& Wish);
}

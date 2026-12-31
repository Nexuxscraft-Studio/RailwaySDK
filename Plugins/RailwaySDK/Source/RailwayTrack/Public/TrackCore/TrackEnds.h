#pragma once

#include "TrackCore/TrackAlignment.h"

// Ends of tracks and paths, and whether two of them meet. Used by the editor, by turnouts and later by the network.
// Metres, radians, route-local axes.
namespace Railway::Track
{
/** State at the end of a track, seen in the direction of travel. */
struct FEnd
{
	FTrackVec2 Position;
	double Heading = 0, Curvature = 0;
	double Elevation = 0, Grade = 0, Cant = 0;
};
/** The same place seen in the opposite direction. */
RAILWAYTRACK_API FEnd Reverse(const FEnd& End);
/** bAtStart: the state at station 0, still in the direction of the stations. */
RAILWAYTRACK_API FEnd EndOf(const FTrackAlignment& Track, bool bAtStart = false);

/** Differences between two ends that meet. Both are given in the direction that leaves their track. */
struct FFit
{
	double Distance = 0, Height = 0; // m
	double Heading = 0, Grade = 0; // rad, ratio
	double Curvature = 0, Cant = 0; // 1/m, m
	/** Position, height, direction, grade and cant agree. A step of the curvature is allowed. */
	RAILWAYTRACK_API bool IsContinuous() const;
	RAILWAYTRACK_API bool HasCurvatureStep() const;
};
RAILWAYTRACK_API FFit Compare(const FEnd& A, const FEnd& B);
}

#pragma once
#include "RenderGeometry/RenderTypes.h"

// What happens where two constructions or two connected tracks meet. Every track is drawn on its own, so everything here
// depends only on the tracks themselves and never on which of them is asked first.
namespace Railway::Rendering
{
struct FCompiledTrackVisual;

// Sleepers stand at GridOffset + K * Spacing, counted from the start of the track.
struct FSleeperGrid
{
	double Spacing = 0, GridOffset = 0; // m; Spacing 0: no sleepers
	double Width = 0;					// m, along the track
	double Distance(std::int64_t K) const { return GridOffset + static_cast<double>(K) * Spacing; }
	RAILWAYRENDERING_API std::int64_t FirstAtOrAfter(double Distance) const;
	bool operator==(const FSleeperGrid &) const = default;
};
// Differences between the grid and the sleepers that are drawn.
struct FSleeperFit
{
	std::vector<std::int64_t> Removed; // sorted
	std::vector<double> Added;		   // distance along the track, m, sorted
	bool operator==(const FSleeperFit &) const = default;
};
// A part of a track with one construction.
struct FTrackPart
{
	double D0 = 0, D1 = 0; // distance along the track, m
	FSleeperGrid Sleepers;
	// Equal values: equal cross-sections. 0: no trackbed, or rails that are never the same at a joint.
	std::uint64_t Rails = 0, RailsAtJoint = 0, Bed = 0, BedMirrored = 0;
	bool operator==(const FTrackPart &) const = default;
};
struct FJoinedTrack
{
	std::uint64_t Key = 0; // of the persistent ID; the same for whoever asks
	std::vector<FTrackPart> Parts;
	double PivotStart = 0, PivotEnd = 0; // height between the reference line and the centre of the track, m
	bool operator==(const FJoinedTrack &) const = default;
};
struct FTrackJoint
{
	std::int32_t First = -1, Second = -1; // index in Tracks; the first one is responsible for the joint
	bool bFirstAtEnd = false, bSecondAtEnd = false;
	bool operator==(const FTrackJoint &) const = default;
};
// A track, always the first one, and those of its neighbours that can influence it.
struct FTrackSurroundings
{
	std::vector<FJoinedTrack> Tracks;
	std::vector<FTrackJoint> Joints;
	const FTrackJoint *FindJoint(std::int32_t Track, bool bAtEnd) const;
	bool operator==(const FTrackSurroundings &) const = default;
};

RAILWAYRENDERING_API FTrackPart DescribePart(const FCompiledTrackVisual &, double D0, double D1);
// What happens at one end of this part does not reach the other one: enough sleepers, or a longer part without any.
RAILWAYRENDERING_API bool SeparatesJoints(const FTrackPart &, bool bLastPart);
// One entry for each part of the track.
RAILWAYRENDERING_API std::vector<FSleeperFit> FitSleepers(const FTrackSurroundings &, std::int32_t Track = 0);
// Everything that the surroundings change about a track. Index 0: its start, 1: its end.
struct FJointFit
{
	std::vector<FSleeperFit> Sleepers;
	bool bCloseRails[2] = {true, true}, bCloseBed[2] = {true, true};
	bool operator==(const FJointFit &) const = default;
};
RAILWAYRENDERING_API FJointFit FitJoints(const FTrackSurroundings &, std::int32_t Track = 0);
// Smallest and largest distance of two sleepers that follow each other.
RAILWAYRENDERING_API double MinSleeperDistance(const FSleeperGrid &, const FSleeperGrid &);
inline constexpr double K_MaxSleeperGap = 1.5;	 // of the largest spacing
inline constexpr double K_SleeperClearance = .05; // m, between two sleepers of different grids
} // namespace Railway::Rendering

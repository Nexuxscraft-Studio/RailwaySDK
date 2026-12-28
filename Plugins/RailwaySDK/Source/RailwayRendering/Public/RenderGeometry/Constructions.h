#pragma once
#include "RenderGeometry/Extrusion.h"
#include "RenderGeometry/TrackJoints.h"

// Several constructions along one continuous track. The geometry of the track is never divided.
namespace Railway::Rendering
{
// m; a shorter transition is a step for the eye and would only give extreme slopes, so it is drawn as a change in one place
inline constexpr double K_MinBlend = .1;
// From Station to the next one or to the end of the track.
struct FVisualSpan
{
	double Station = 0;		// m, 0 for the first one, increasing
	double BlendLength = 0; // m, change of the ballast from the one before, half before and half behind the station
	FCompiledTrackVisualPtr Visual;
};
struct FConstructionRange
{
	FStation S0, S1;
	FTrackDistance D0, D1;
	FCompiledTrackVisualPtr Visual;
	FSleeperFit Sleepers;
};
struct FConstructionPlan
{
	std::vector<FConstructionRange> Ranges;
	std::vector<FBedBlend> Blends;
	std::vector<FChunkRange> Chunks;
	// Per chunk: rails and trackbed, sleepers and fasteners.
	std::vector<std::uint64_t> MeshHashes, InstanceHashes;
	std::int32_t Rejected = -1; // construction that cannot be shown on this track, if the result is not Ok
};
// The parts of a track, for itself or for a neighbour. Empty if the constructions are not valid for this track.
RAILWAYRENDERING_API FJoinedTrack DescribeTrack(const Track::FTrackAlignment &, std::span<const FVisualSpan>, std::uint64_t Key);
// Does it fit the length of the track? Asked before a track is described, so that its neighbours get the same answer.
RAILWAYRENDERING_API bool FitsTrackLength(const Track::FTrackAlignment &, const FCompiledTrackVisual &, FRenderReport &);
// Surroundings: this track first; empty for a track with two free ends.
RAILWAYRENDERING_API ERenderStatus PlanConstructions(const Track::FTrackAlignment &, std::span<const FVisualSpan>,
	FTrackSurroundings Surroundings, FConstructionPlan &Out, FRenderReport &);
} // namespace Railway::Rendering

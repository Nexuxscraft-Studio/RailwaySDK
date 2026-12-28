#pragma once
#include "RenderGeometry/RenderTypes.h"

namespace Railway::Rendering
{
struct FChunkSettings
{
	double TargetLength = 200;
	double SnapDistance = 0.05;
	double OriginGrid = 1;
	std::uint32_t MaxVerticesPerChunk = 500000;
};
// What a chunk does at one of its two ends.
struct FChunkEnd
{
	bool bBorder = false; // end of a construction or of the track, not only a cut between two chunks
	bool bCloseRails = false, bCloseBed = false; // nothing equal continues there
};
struct FChunkRange
{
	std::int32_t Index = -1;
	FStation S0, S1;
	FTrackDistance D0, D1; // D = StationToDistance(S), cached once
	bool bFirst = false, bLast = false;
	FTrackVec3 Origin;				// route-local m, MATHEMATICS §7
	std::uint64_t GeometryHash = 0; // §3.7
	double AlignmentDistance = 0; // m, StretchToFit invalidation
	std::int32_t Construction = 0; // index of the construction along the track
	FChunkEnd Start, End;
};
RAILWAYRENDERING_API ERenderStatus PartitionAlignment(const Track::FTrackAlignment &, const FChunkSettings &,
													  std::vector<FChunkRange> &Out, FRenderReport &);
struct FCompiledTrackVisual;
RAILWAYRENDERING_API ERenderStatus PartitionVisualAlignment(const Track::FTrackAlignment &, const FCompiledTrackVisual &,
														   std::vector<FChunkRange> &Out, FRenderReport &);
RAILWAYRENDERING_API void FindChunks(std::span<const FChunkRange>, FStation S0, FStation S1,
									 std::vector<std::int32_t> &Out);
} // namespace Railway::Rendering

#pragma once

// Constructions along a track: which one is valid from which station, and where they go when the track changes. Only the look; nothing
// here reads or changes geometry. Standard library only; metres. A construction is a number chosen by the caller, equal numbers look the same.

#include "EditCore/TrackGeometryEdit.h"

namespace Railway::Edit
{
/** m; smallest distance of a change to the ends, to other changes and to transitions. Same as FRailwayStoredTrack::MinVisualDistance. */
inline constexpr double K_LookGap = 1e-3;

/** Valid from From to the next one. The first one of a track is at 0. */
struct FLook
{
	double From = 0;
	int Look = 0;
	double Blend = 0; // length of the transition centred on From; 0: a real change
	bool operator==(const FLook&) const = default;
};

/** A transition that was cut or has no room any more. Its change stays where it was, if the constructions still meet there. */
struct FLostBlend
{
	std::size_t Source = 0;
	double Station = 0; // before the operation, in its source
};
struct FLooks
{
	std::vector<FLook> Looks;
	std::vector<FLostBlend> Lost;
};

/** A track before the operation and where its stations are now. */
struct FLookSource
{
	std::span<const FLook> Looks;
	double Length = 0;
	std::span<const FStationPiece> Map;
};
/**
 * The constructions of a track of this length that was made from one or more tracks. Every piece of the maps brings the constructions it had,
 * also at its start and when it was turned. New track between two pieces continues the construction before it.
 * The result is tidy: changes closer than K_LookGap to an end or to each other are merged, equal neighbours are one, and transitions fit.
 */
RAILWAYEDITOR_API FLooks CarryLooks(std::span<const FLookSource> Sources, double Length);

/**
 * Look between two stations. From and To are put in order, kept inside of the track, and moved to an end or change closer than K_LookGap.
 * If less than K_LookGap remains between them, nothing changes. Transitions at From and To stay if they still fit.
 */
RAILWAYEDITOR_API FLooks PaintLook(std::span<const FLook> Looks, double Length, double& From, double& To, int Look);

/** Largest transition that fits at a change, 0 if there is no room. */
RAILWAYEDITOR_API double LargestBlend(std::span<const FLook> Looks, std::size_t Index, double Length);
}

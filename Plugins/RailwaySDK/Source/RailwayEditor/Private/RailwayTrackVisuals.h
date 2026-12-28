#pragma once

#include "EditCore/TrackVisualEdit.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"

/** Constructions of stored tracks as numbers for EditCore/TrackVisualEdit, and back. One table for all tracks of an operation. */
struct FRailwayLookTable
{
	TArray<TSoftObjectPtr<URailwayTrackVisualDefinition>> Visuals;

	int32 Add(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual) { return Visuals.AddUnique(Visual); }
	std::vector<Railway::Edit::FLook> Read(const FRailwayStoredTrack& Track);
	void Write(const std::vector<Railway::Edit::FLook>& Looks, FRailwayStoredTrack& Track) const;
};

/** A track before an operation, and where its stations went. */
struct FRailwayLookSource
{
	const FRailwayStoredTrack& Track;
	double Length = 0;
	std::span<const Railway::Edit::FStationPiece> Map;
};

namespace RailwayTrackVisuals
{
	/** Fills the constructions of New, which was made from Sources. Never fails; Notes names every transition that had to go. */
	void Carry(std::initializer_list<FRailwayLookSource> Sources, FRailwayStoredTrack& New, double NewLength, TArray<FText>& Notes);
	FText LostBlend(const FRailwayStoredTrack& Track, double Station);
	/** Why the ballast cannot change its shape gradually between these two; empty if it can. */
	FText WhyNoBlend(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Before, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Behind);
	FText NameOf(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual);
}

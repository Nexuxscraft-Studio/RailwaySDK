#pragma once

#include "RenderGeometry/Constructions.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"

/** One track as its actor and those of its neighbours see it. A changed track is a new object. */
struct FRailwayAssetTrack
{
	FRailwayAlignmentData Data;
	std::shared_ptr<const Railway::Track::FTrackAlignment> Alignment; // null with Error
	FString Error;
	TArray<FRailwayVisualRange> Ranges; // usable ones, at least one
	FString RangeProblem;
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual; // as in the asset
	TArray<FRailwayVisualChange> Changes;
};

/** A track and those behind its ends that can influence it. */
struct FRailwaySurroundings
{
	Railway::Rendering::FTrackSurroundings Values;
	TArray<std::shared_ptr<const Railway::Rendering::FJoinedTrack>> Tracks; // the same object while nothing changed
	TArray<TSoftObjectPtr<URailwayTrackVisualDefinition>> Visuals;
	/** Definitions that are loaded. */
	TArray<URailwayTrackVisualDefinition*> Definitions() const;
};

/**
 * The tracks of one asset, shared by its actors: every track is compared with the asset once for each revision, and the
 * constructions at a joint are the same for both sides. Game thread only.
 */
class FRailwayAssetTracks
{
public:
	static TSharedRef<FRailwayAssetTracks> Of(const URailwayTrackGeometryDefinition& Asset);

	/** Null if the asset has no such track. */
	std::shared_ptr<const FRailwayAssetTrack> Find(const URailwayTrackGeometryDefinition& Asset, FName Id);
	/**
	 * With Requested and Missing nothing is loaded: what has not been requested yet is added to Missing, and the way ends there.
	 */
	FRailwaySurroundings Surround(const URailwayTrackGeometryDefinition& Asset, FName Id, const TSet<FSoftObjectPath>* Requested = nullptr, TArray<FSoftObjectPath>* Missing = nullptr);

private:
	struct FEnd
	{
		FName Track;
		ERailwayTrackEnd End = ERailwayTrackEnd::Start;
		bool operator==(const FEnd&) const = default;
		friend uint32 GetTypeHash(const FEnd& E) { return HashCombineFast(GetTypeHash(E.Track), uint32(E.End)); }
	};
	struct FEntry
	{
		std::shared_ptr<const FRailwayAssetTrack> Track;
		std::shared_ptr<const Railway::Rendering::FJoinedTrack> Joined; // made for a definition epoch
		uint32 Revision = 0, Epoch = 0;
	};
	void Refresh(const URailwayTrackGeometryDefinition& Asset);
	std::shared_ptr<const Railway::Rendering::FJoinedTrack> Describe(FName Id, FEntry& Entry);

	uint32 Revision = 0;
	TMap<FName, int32> Indices; // in the asset
	TMap<FName, FEntry> Entries;
	TMap<FEnd, int32> Connections; // index in the asset, only valid ones
};

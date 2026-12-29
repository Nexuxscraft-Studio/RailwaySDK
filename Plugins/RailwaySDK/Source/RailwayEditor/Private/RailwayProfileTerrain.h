#pragma once

#include "Async/Future.h"
#include "EditCore/TrackPlacement.h"
#include "GeoCore/RasterGrid.h"
#include "UObject/WeakObjectPtr.h"

class URailwayGeoDefinition;
class URailwayTerrainCorridorAsset;
class FRailwayTileReader;

/**
 * Heights of the checked elevation data below a track and beside it. Another thread reads one tile after the other, so that the
 * editor does not wait. A tile that belongs to an earlier state of the data is thrown away and read again.
 * The data are only read. A place without data has no height; nothing is filled in.
 */
class FRailwayProfileTerrain
{
public:
	/** Route-local metres, NaN: no data. Side heights are on the left and right of the direction of travel. */
	struct FSample { double Station = 0, Centre = NAN, Left = NAN, Right = NAN; };

	/** Starts again if plan, route or side distance are different. Side 0: only the centre. */
	void Follow(FName Route, const URailwayTerrainCorridorAsset* Manifest, const URailwayGeoDefinition* Geo, const Railway::Track::FTrackAlignmentDesc& Desc, const std::shared_ptr<const Railway::Track::FTrackAlignment>& Track, double Side);
	void Reset();
	/** Takes over a tile that is ready and starts the next one. Never waits. True if there is more to do. */
	bool Step();
	/** For the end of the editor: waits until no other thread reads a tile any more. */
	static void WaitForAll();
	/** Longest call of Step, in seconds. For measurements. */
	double GetLongestStep() const { return LongestStep; }
	bool IsBusy() const { return Next < Jobs.Num(); }

	const TArray<FSample>& Samples() const { return Heights; }
	/** Height on the centre line between two neighbouring samples with data. */
	TOptional<double> At(double Station) const;
	/** Length without data, m. */
	double Missing() const;
	const FString& Problem() const { return Error; }
	uint32 GetVersion() const { return Version; }

private:
	struct FJob { int32 Tile; TArray<int32> Points; }; // points: 3 per sample
	struct FKept { FString Hash; TSharedPtr<Railway::Geo::FRasterGrid> Grid; }; // hash: of the place, the sources and the content
	struct FLoaded { FString Hash, Error; TSharedPtr<Railway::Geo::FRasterGrid> Grid; };
	void Start(int32 Tile, const FString& Hash);
	void Fill(const FJob& Job, const Railway::Geo::FRasterGrid& Grid);
	TSharedPtr<const FRailwayTileReader> Reader;
	TSharedFuture<FLoaded> Loading;
	TWeakObjectPtr<const URailwayTerrainCorridorAsset> Manifest;
	TWeakObjectPtr<const URailwayGeoDefinition> Geo;
	Railway::Track::FTrackAlignmentDesc Plan;
	FString Source, Folders;
	double Side = -1, StepLength = 1, LongestStep = 0;
	TArray<FSample> Heights;
	TArray<FVector2D> Places;
	TArray<FJob> Jobs;
	TArray<FKept> Grids; // last used last
	FString Error;
	int32 Next = 0;
	uint32 Version = 0;
};

#pragma once

#include "EditCore/TrackPlacement.h"
#include "GeoCore/RasterGrid.h"
#include "UObject/WeakObjectPtr.h"

class URailwayGeoDefinition;
class URailwayTerrainCorridorAsset;

/**
 * Heights of the checked elevation data below a track and beside it. Reads one tile per step, so that the editor stays usable.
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
	/** One tile. True if there is more to do. */
	bool Step();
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
	struct FKept { FString Hash; TSharedPtr<Railway::Geo::FRasterGrid> Grid; };
	TWeakObjectPtr<const URailwayTerrainCorridorAsset> Manifest;
	TWeakObjectPtr<const URailwayGeoDefinition> Geo;
	Railway::Track::FTrackAlignmentDesc Plan;
	FString Source;
	double Side = -1, StepLength = 1, LongestStep = 0;
	TArray<FSample> Heights;
	TArray<FVector2D> Places;
	TArray<FJob> Jobs;
	TArray<FKept> Grids; // last used last
	FString Error;
	int32 Next = 0;
	uint32 Version = 0;
};

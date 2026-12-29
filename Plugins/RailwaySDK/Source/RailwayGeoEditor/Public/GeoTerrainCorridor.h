#pragma once

#include "CoreMinimal.h"
#include "GeoLandscapeGenerator.h"
#include "RailwayTerrainCorridor.h"
#include "GeoTerrainCorridor.generated.h"

/** Landscape layout, budgets and streaming of a corridor run (Build 005.8). */
USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayCorridorLandscapeOptions
{
	GENERATED_BODY()

	/** 255 or 15: whole blocks must fit into one 1020 m data tile. */
	UPROPERTY(EditAnywhere, Category = "Landscape")
	int32 QuadsPerSection = 255;

	UPROPERTY(EditAnywhere, Category = "Landscape", meta = (ClampMin = "1", ClampMax = "2"))
	int32 SectionsPerComponent = 1;

	/** Components per block axis. The default makes one block of 4 x 4 components per data tile. */
	UPROPERTY(EditAnywhere, Category = "Landscape", meta = (ClampMin = "1", ClampMax = "16"))
	int32 ComponentsPerBlock = 4;

	/** Components per streaming proxy axis: the unit that World Partition loads. */
	UPROPERTY(EditAnywhere, Category = "Landscape", meta = (ClampMin = "1", ClampMax = "16"))
	int32 WorldPartitionGridSize = 2;

	/** Representable height above and below the route range, for artist layers and later extensions. */
	UPROPERTY(EditAnywhere, Category = "Landscape", meta = (ClampMin = "0", Units = "m"))
	double VerticalHeadroomMeters = 100;

	/** Tiles without complete heights. Filling is not available here: heights are never invented for a corridor. */
	UPROPERTY(EditAnywhere, Category = "Landscape", meta = (InvalidEnumValues = "FillFlagged"))
	ERailwayLandscapeNoData NoData = ERailwayLandscapeNoData::Refuse;

	/** Material of new blocks. Existing blocks keep theirs. */
	UPROPERTY(EditAnywhere, Category = "Landscape")
	TSoftObjectPtr<UMaterialInterface> Material;

	UPROPERTY(EditAnywhere, Category = "Conformance", meta = (FilePathFilter = "Trackbed footprint (*.json)|*.json"))
	FFilePath TrackbedFootprint;

	UPROPERTY(EditAnywhere, Category = "Conformance", meta = (ClampMin = "0", Units = "m"))
	double ClearanceMeters = 0.05;

	UPROPERTY(EditAnywhere, Category = "Conformance", meta = (ClampMin = "0", Units = "m"))
	double BlendWidthMeters = 5;

	/** Upper bound for Landscape data held in memory at once. Finished blocks are saved and unloaded per batch. */
	UPROPERTY(EditAnywhere, Category = "Budget", meta = (ClampMin = "256", Units = "MiB"))
	int32 LandscapeBudgetMiB = 4096;

	/** Upper bound for decoded elevation files held in memory at once. */
	UPROPERTY(EditAnywhere, Category = "Budget", meta = (ClampMin = "64", Units = "MiB"))
	int32 SourceBudgetMiB = 1024;

	/** Tiles generated per run; 0 generates all pending tiles. The next run continues. */
	UPROPERTY(EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 MaxTilesPerRun = 0;

	/** Resampling threads; 0 uses the available task threads. */
	UPROPERTY(EditAnywhere, Category = "Budget", meta = (ClampMin = "0", ClampMax = "64"))
	int32 Workers = 0;

	/** Keep generated proxies loaded in the editor instead of unloading each saved batch. */
	UPROPERTY(EditAnywhere, Category = "Budget")
	bool bKeepLoaded = false;

	/**
	 * Native World Partition runtime grid for the terrain proxies. None keeps the level's main grid.
	 * A name that does not exist yet is added to the level's runtime settings with the values below.
	 */
	UPROPERTY(EditAnywhere, Category = "Streaming")
	FName RuntimeGrid;

	/** Loading range of that grid; 0 leaves the existing value. */
	UPROPERTY(EditAnywhere, Category = "Streaming", meta = (ClampMin = "0", Units = "m"))
	double LoadingRangeMeters = 0;

	/** Replace blocks of another layout or seam-group Z. Applies to one run. */
	UPROPERTY(EditAnywhere, Category = "Regeneration")
	bool bConfirmLayoutChange = false;
};

USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayCorridorRequest
{
	GENERATED_BODY()

	/** Route anchor in the current World Partition level. */
	UPROPERTY(EditAnywhere, Category = "1 Route")
	TSoftObjectPtr<ARailwayRouteAnchor> Anchor;

	/** Corridor manifest: stores the settings below, the tile plan and the generation state. */
	UPROPERTY(EditAnywhere, Category = "1 Route")
	TSoftObjectPtr<URailwayTerrainCorridorAsset> Manifest;

	UPROPERTY(EditAnywhere, Category = "4 Generation", meta = (ShowOnlyInnerProperties))
	FRailwayCorridorLandscapeOptions Options;
};

/** Measured figures of the last steps; also printed in the reports. */
struct FRailwayCorridorStats
{
	double PlanSeconds = 0, IndexSeconds = 0, AssignSeconds = 0, AnalyzeSeconds = 0;
	double GenerateSeconds = 0, SaveSeconds = 0;
	int32 FilesDecoded = 0, FilesReused = 0;
	int32 TilesEvaluated = 0, TilesReused = 0;
	int32 TilesGenerated = 0, TilesUnchanged = 0, TilesSkipped = 0, Batches = 0;
	int32 MaxLoadedBlocks = 0;
	/** Pending tiles that the run did not get to: cancelled, failed or limited by MaxTilesPerRun. */
	int32 TilesRemaining = 0;
	int64 PeakSourceBytes = 0;
	uint64 StartPhysicalBytes = 0, MaxPhysicalBytes = 0, RetainedPhysicalBytes = 0;
};

struct FRailwayCorridorEstimate
{
	int32 TilesFull = 0, TilesPartial = 0, TilesMissing = 0, TilesUnknown = 0;
	int32 TilesToGenerate = 0, TilesUnchanged = 0;
	/** Tiles to generate that already have blocks, and blocks among them that must be replaced (Confirm Layout Change). */
	TArray<FString> UpdatedTiles;
	int32 BlocksReplaced = 0;
	int64 Vertices = 0;
	int32 TilesPerBatch = 0;
	uint64 PeakLandscapeBytes = 0;
	/** What the whole selection would need without batches. */
	uint64 UnboundedPeakBytes = 0;
	double Seconds = 0;
};

/** What one elevation file contains, for messages. File.Error is empty when it is usable with the settings of the set. */
struct FRailwayElevationProbe
{
	FRailwayTerrainSourceFile File;
	FString Format;
	/** "EPSG:n" as written in the file, or empty. */
	FString EmbeddedHorizontal, EmbeddedVertical;
	TOptional<double> NoData;
	bool bDecoded = false;
};

/** Called between units of work with a 0..1 fraction; return false to cancel. Finished work stays valid. */
using FRailwayCorridorProgress = TFunction<bool(double Fraction, const FString& What)>;

/**
 * Plan and coverage of a manifest in small steps, without level or anchor. The manifest may be a transient object, so a corridor
 * can be checked before any asset exists. Do not change manifest or geo reference while an analysis is running. Game thread.
 */
class RAILWAYGEOEDITOR_API FRailwayCorridorAnalysis
{
public:
	FRailwayCorridorAnalysis(URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo, FName RouteId,
		const FRailwayCorridorLandscapeOptions& Options = FRailwayCorridorLandscapeOptions());
	~FRailwayCorridorAnalysis();
	/** One unit of work: the plan, a few files, the assignment or one tile. False when nothing is left. */
	bool Step();
	/** Finished tiles stay valid. */
	void Cancel();
	bool IsFinished() const;
	bool Succeeded() const;
	bool WasCancelled() const;
	double Fraction() const;
	/** Next unit of work; empty for very short ones. */
	FString What() const;
	const FString& Report() const;
	const FRailwayCorridorStats& Stats() const;

private:
	struct FState;
	TUniquePtr<FState> State;
};

/**
 * Corridor terrain workflow on top of the 005.4 vector import, the 005.5 raster readers and the
 * 005.7 Landscape generator. Editor world, game thread; only resampling runs on worker threads.
 * Streaming is native World Partition throughout.
 */
class RAILWAYGEOEDITOR_API FRailwayTerrainCorridorService
{
public:
	/** Creates and saves a new manifest, empty or with the content of a template. Never replaces an asset; leaves nothing after a failure. */
	static URailwayTerrainCorridorAsset* CreateManifest(const FString& Folder, FName Name, FString& Error, const URailwayTerrainCorridorAsset* Template = nullptr);
	static bool SaveManifest(URailwayTerrainCorridorAsset& Manifest, FString& Error);

	/** Selects the data tiles that intersect the corridor. Keeps results of tiles that stay in the plan. */
	static bool Plan(const FRailwayCorridorRequest& Request, UWorld* World, FString& Report, FRailwayCorridorStats* Stats = nullptr);

	/** The same without a level. */
	static bool Plan(URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo, FName RouteId, FString& Report, FRailwayCorridorStats* Stats = nullptr);

	/** Indexes the elevation files, assigns them by georeferencing and measures the coverage of every changed tile. */
	static bool Analyze(const FRailwayCorridorRequest& Request, UWorld* World, const FRailwayCorridorProgress& Progress,
		FString& Report, FRailwayCorridorStats* Stats = nullptr);

	static bool Estimate(const FRailwayCorridorRequest& Request, UWorld* World, FRailwayCorridorEstimate& Out, FString& Report);

	/** Block layout and NoData strategy, without a level. */
	static bool CheckOptions(const FRailwayCorridorLandscapeOptions& Options, FString& Error);

	/** Memory and time for Out.TilesToGenerate, from the reference measurement of Build 005.8. */
	static void EstimateCost(const FRailwayCorridorLandscapeOptions& Options, FRailwayCorridorEstimate& Out);

	/** Reads and checks one file with the readers of the analysis. Known content is hashed, but not decoded again. Thread safe. */
	static FRailwayElevationProbe ProbeFile(const FRailwayTerrainSourceFile& Listed, const FRailwayTerrainSourceSet& Set, const TArray<FRailwayElevationProbe>& Known);
	/** Files that the source sets of a manifest select, not read yet. */
	static bool ListSourceFiles(const URailwayTerrainCorridorAsset& Manifest, TArray<FRailwayTerrainSourceFile>& Out, FString& Error);
	static bool IsDuplicate(const FRailwayTerrainSourceFile& File);
	/** False if origin, reference line, width or source sets changed since the last analysis. Changed files on disk are not noticed. */
	static bool IsCurrent(const URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo);
	/** Local cache of resampled heights. Can be deleted at any time. */
	static FString CacheFolder(FName RouteId);

	/** Generates or updates pending tiles in memory-bounded batches; each batch is saved and unloaded. Resumable. */
	static bool Generate(const FRailwayCorridorRequest& Request, UWorld* World, const FRailwayCorridorProgress& Progress,
		FString& Report, FRailwayCorridorStats* Stats = nullptr);

	/** Creates or updates the native runtime grid named in the options. */
	static bool ConfigureStreaming(UWorld* World, const FRailwayCorridorLandscapeOptions& Options, FString& Report);

	/** Draws tile outlines and corridor lines in the level; returns the number of tiles. */
	static int32 Draw(const FRailwayCorridorRequest& Request, UWorld* World, float DurationSeconds, FString& Report);

	/** Reference centrelines used for planning, route metres. */
	static bool CollectLines(const URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo,
		TArray<TArray<FVector2D>>& Out, FString& Error);

	/** Resampled heights of one analysed tile, from the local cache or recomputed from the sources. */
	static bool LoadTile(const URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo, int32 TileIndex,
		const FRailwayCorridorLandscapeOptions& Options, Railway::Geo::FRasterGrid& Out, FString& Error);

	static FString DescribeTile(const URailwayTerrainCorridorAsset& Manifest, const FRailwayCorridorTile& Tile);
};

/**
 * LoadTile for another thread. It works on its own copy of the manifest and the geo definition and on folders looked up before,
 * so that changes in the editor and garbage collection cannot disturb it. Make and the last release belong on the game thread.
 */
class RAILWAYGEOEDITOR_API FRailwayTileReader
{
public:
	static TSharedPtr<const FRailwayTileReader> Make(const URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo, FString& Error);
	/** Same result as LoadTile with the state at the time of Make. Thread safe. */
	bool Load(int32 TileIndex, const FRailwayCorridorLandscapeOptions& Options, Railway::Geo::FRasterGrid& Out, FString& Error) const;
	/** The copy contains this tile with this content. */
	bool Has(int32 TileIndex, const FString& ContentHash) const;
	~FRailwayTileReader();

private:
	FRailwayTileReader();
	struct FData;
	TUniquePtr<FData> Data;
};

/** Tools > Railway > Terrain Corridor. Optional initial values and report are used by the UI test. */
RAILWAYGEOEDITOR_API TSharedPtr<class SWindow> OpenRailwayCorridorWindow(const FRailwayCorridorRequest* Initial = nullptr, const FString& Message = FString());

#pragma once

#include "CoreMinimal.h"
#include "GeodataImport.h"
#include "GeoTerrainBuild.generated.h"

/**
 * What the user decides about the terrain of a route. The same for the wizard and for a later generation (Build 006.5).
 * Units: a source file, a data tile (1020 m), a Landscape block and a World Partition cell are four different things.
 */
USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayTerrainSettings
{
	GENERATED_BODY()

	/** What happens at places without heights, once the user has accepted them. Heights are never invented. */
	UPROPERTY() ERailwayLandscapeNoData Gaps = ERailwayLandscapeNoData::SkipIncompleteBlocks;
	/** FRailwayTerrainBuild::GapKey of the gaps that the user has seen and accepted. Other gaps need a new consent. */
	UPROPERTY() FString AcceptedGaps;
	/** Material of new blocks; empty is the default of the engine. Existing blocks keep theirs. */
	UPROPERTY() TSoftObjectPtr<UMaterialInterface> Material;

	// Advanced
	UPROPERTY() int32 QuadsPerSection = 255;
	UPROPERTY() int32 SectionsPerComponent = 1;
	UPROPERTY() int32 ComponentsPerBlock = 4;
	UPROPERTY() int32 WorldPartitionGridSize = 2;
	UPROPERTY() double VerticalHeadroomMeters = 100;
	UPROPERTY() FName RuntimeGrid;

	/** For one run, therefore not stored: replace blocks of another layout, delete streaming proxies without a Landscape. */
	bool bReplaceBlocks = false;
	bool bRemoveOrphans = false;

	FRailwayCorridorLandscapeOptions Options(bool bGaps) const;
};

/** What a run would do, found without changing anything. */
struct RAILWAYGEOEDITOR_API FRailwayTerrainPlan
{
	/** Errors prevent the run. Field names the setting that solves it, if there is one. */
	TArray<FRailwayGeodataProblem> Issues;
	FRailwayCorridorRequest Request;
	FRailwayCorridorEstimate Cost;
	/** Of the tiles to generate: they get no terrain, because the chosen strategy leaves incomplete blocks out. */
	int32 TilesLeftOut = 0;
	/** Of the unchanged tiles: an earlier run has left them out. */
	int32 TilesLeftOutBefore = 0;
	/** Nothing to generate, but the manifest does not know yet that the Landscapes are current. A run corrects it. */
	bool bRefresh = false;
	/** Upper bound; blocks at gaps may be left out or smaller. */
	int32 Landscapes = 0, Proxies = 0;
	int32 ExistingBlocks = 0;
	TArray<FString> PartialTiles, MissingTiles;
	FString GapKey;
	uint64 DiskNeeded = 0, DiskFree = 0, MemoryNeeded = 0, MemoryFree = 0;

	int32 TilesToGenerate() const { return FMath::Max(0, Cost.TilesToGenerate - TilesLeftOut); }
	bool HasGaps() const { return !PartialTiles.IsEmpty() || !MissingTiles.IsEmpty(); }
	bool HasErrors() const;
	bool Has(FName Code) const;
	/** Short lines for summary and report. */
	TArray<FText> Describe(const FRailwayTerrainSettings& Settings) const;
};

enum class ERailwayTerrainState : uint8 { NoGeodata, Geodata, Planned, Partial, Generated, OutOfDate, Error };

/** Terrain of a route as it really is. A terrain definition alone is never terrain. */
struct RAILWAYGEOEDITOR_API FRailwayTerrainStatus
{
	ERailwayTerrainState State = ERailwayTerrainState::NoGeodata;
	int32 Tiles = 0;        // needed by the corridor
	int32 TilesBuilt = 0;   // all recorded blocks are in the level
	int32 TilesNoData = 0;  // left out, because heights are missing
	int32 TilesOld = 0;     // the Landscapes do not have the present heights
	int32 TilesKept = 0;    // of these: older heights stay, because their data are missing or incomplete now
	int32 Blocks = 0;       // Landscapes of the route in the level
	FText Text;

	/** World may be another level than that of the route; then only the assets are looked at. */
	static FRailwayTerrainStatus Of(const URailwayRouteDefinition& Route, UWorld* World);
};

/** A file that a run has created, with its content at that time. */
struct FRailwayTerrainFile
{
	FString Package;
	FString Hash;
};

/**
 * Generates the terrain of a route tile by tile with FRailwayTerrainCorridorService. Each step saves one tile, so a stop never leaves
 * half a tile and a later run continues. Not undoable with Ctrl+Z; RollBack removes what this run has created. Game thread.
 */
class RAILWAYGEOEDITOR_API FRailwayTerrainBuild
{
public:
	/** Changes with every tile that is incomplete or empty and with the strategy. Empty if there are no gaps. */
	static FString GapKey(const URailwayTerrainCorridorAsset& Manifest, ERailwayLandscapeNoData Strategy);
	/** Settings that fit the blocks which the route already has; the standard values otherwise. */
	static FRailwayTerrainSettings SettingsFor(const URailwayRouteDefinition& Route, UWorld* World);
	/** Rules that need only the checked corridor: gaps, layout, material, resources. The manifest may be a copy in memory. */
	static FRailwayTerrainPlan CheckCorridor(const URailwayTerrainCorridorAsset& Manifest, const FRailwayTerrainSettings& Settings);
	/** Everything, including the level. */
	static FRailwayTerrainPlan Check(const URailwayRouteDefinition& Route, UWorld* World, const FRailwayTerrainSettings& Settings);

	/** Null with a reason if Check finds an error. OwnOrphans: left by an interrupted run of the caller, removed without asking. */
	static TUniquePtr<FRailwayTerrainBuild> Start(const URailwayRouteDefinition& Route, UWorld* World, const FRailwayTerrainSettings& Settings,
		FText& Error, const TSet<FString>& OwnOrphans = {});

	/** One unit of work, usually one tile. False when nothing is left. */
	bool Step();
	/** Between two steps. Finished tiles stay and are saved. */
	void Cancel();
	bool IsFinished() const { return Phase == EPhase::Done; }
	bool IsRollingBack() const { return Phase == EPhase::RollBack; }
	bool Succeeded() const { return bSucceeded; }
	bool WasCancelled() const { return bCancelled; }
	bool WasRolledBack() const { return bRolledBack; }
	const FText& GetError() const { return Failure; }

	/** Tiles that are done and tiles of this run. No time is predicted. */
	int32 TilesDone() const { return Done; }
	int32 TilesTotal() const { return Total; }
	double Fraction() const;
	FText What() const;
	double ElapsedSeconds() const;
	const FRailwayCorridorStats& Stats() const { return Figures; }
	const FRailwayTerrainPlan& Plan() const { return Before; }
	const FRailwayTerrainSettings& GetSettings() const { return Settings; }
	/** Files of new Landscapes, streaming proxies and Outliner folders. */
	const TArray<FRailwayTerrainFile>& Created() const { return Files; }
	/** Result with measured figures. */
	TArray<FText> Report() const;

	/** After the run: removes the blocks that this run has created. Not possible if older blocks were replaced. */
	bool CanRollBack(FText& Why) const;
	bool RollBack(FText& Why);

	static FString HashOf(const FString& Package);

	/** Test hook: return true to fail at a stage ("Tile" before, "Tiled" after a tile, "Memory", "Disk"). Tile counts from 0. */
	static TFunction<bool(FName Stage, int32 Tile)> Fault;

private:
	enum class EPhase : uint8 { Orphans, Tiles, Verify, Done, RollBack };
	FRailwayTerrainBuild() = default;
	bool Generate();
	bool Verify();
	void NoteFiles();
	void Finish(const FText& Why);
	/** Blocks that were not saved completely must not stay in the level. */
	void RemoveUnsaved();
	bool RemoveNext();
	void RestoreManifest();
	void FinishRollBack(const FText& Why);

	EPhase Phase = EPhase::Orphans;
	bool bSucceeded = false, bCancelled = false, bRolledBack = false, bReplaced = false;
	FText Failure;
	TStrongObjectPtr<const URailwayRouteDefinition> Route;
	TWeakObjectPtr<UWorld> World;
	FRailwayTerrainSettings Settings;
	FRailwayTerrainPlan Before;
	TArray<FGuid> Orphans;
	TSet<FString> OldPackages;              // blocks and folders that were there before
	TSet<TWeakObjectPtr<ALandscape>> OldBlocks;
	TStrongObjectPtr<URailwayTerrainCorridorAsset> OldManifest;
	TArray<FRailwayTerrainFile> Files;
	TArray<TWeakObjectPtr<ALandscape>> NewBlocks;
	TArray<FString> Kept;                   // could not be rolled back
	TSet<FIntPoint> Removed;                // blocks that the rollback has deleted
	FRailwayCorridorStats Figures;
	FString LastReport;
	int32 Done = 0, Total = 0;
	double Started = 0, Ended = 0;
	uint64 FreeBefore = 0, FreeAfter = 0;
};

#pragma once
#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "GeoCore/LandscapePlan.h"
#include "GeoLandscapeGenerator.generated.h"

class ALandscape;
class ARailwayRouteAnchor;
class UMaterialInterface;
class URailwayGeoDefinition;
class URailwayGeoSourceDefinition;
class URailwayRouteDefinition;
class URailwayTerrainDataAsset;
class UWorld;

UENUM()
enum class ERailwayLandscapeRegion : uint8
{
	/** Every grid vertex of the imported height field. */
	FullTerrain,
	/** Route-frame rectangle below. */
	RouteBounds,
	/** Envelope of an imported vector corridor; blocks without corridor vertices are not generated. */
	Corridor
};

UENUM()
enum class ERailwayLandscapeNoData : uint8
{
	/** Refuse generation when a used block lacks a height (default). */
	Refuse,
	/** Leave out every block that lacks a height. */
	SkipIncompleteBlocks,
	/** Explicitly fill missing heights from the nearest valid sample; filled vertices are counted and reported. */
	FillFlagged,
	/** Shrink each block to its largest rectangle of components with complete data; removed components and uncovered samples are previewed and reported. */
	ClipToValidData
};

/** Inputs of Tools > Railway > Generate Landscape from Terrain (Build 005.7). */
USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayLandscapeRequest
{
	GENERATED_BODY()

	/** Route anchor in the current editor level. Its RouteToWorld places the landscape. */
	UPROPERTY(EditAnywhere, Category = "1 Route")
	TSoftObjectPtr<ARailwayRouteAnchor> Anchor;

	/** Height field imported by Build 005.5 (RailwayTerrainDataAsset). */
	UPROPERTY(EditAnywhere, Category = "2 Height field")
	TSoftObjectPtr<URailwayTerrainDataAsset> TerrainData;

	UPROPERTY(EditAnywhere, Category = "3 Region")
	ERailwayLandscapeRegion Region = ERailwayLandscapeRegion::RouteBounds;

	/** Route frame metres (X forward, Y right). Snapped outward to whole components. */
	UPROPERTY(EditAnywhere, Category = "3 Region")
	FVector2D MinRouteMeters = FVector2D(-63, -63);

	UPROPERTY(EditAnywhere, Category = "3 Region")
	FVector2D MaxRouteMeters = FVector2D(63, 63);

	UPROPERTY(EditAnywhere, Category = "3 Region")
	TSoftObjectPtr<URailwayGeoSourceDefinition> Corridor;

	UPROPERTY(EditAnywhere, Category = "3 Region")
	FString FeatureId;

	UPROPERTY(EditAnywhere, Category = "3 Region", meta = (ClampMin = "1"))
	double CorridorHalfWidthMeters = 250;

	/** 7, 15, 31, 63, 127 or 255. 255 aligns components with the 1020 m L0 tiles. */
	UPROPERTY(EditAnywhere, Category = "4 Landscape")
	int32 QuadsPerSection = 63;

	UPROPERTY(EditAnywhere, Category = "4 Landscape", meta = (ClampMin = "1", ClampMax = "2"))
	int32 SectionsPerComponent = 1;

	/** Components per block axis. Each block is one ALandscape; at most 16 in World Partition worlds. */
	UPROPERTY(EditAnywhere, Category = "4 Landscape", meta = (ClampMin = "1", ClampMax = "32"))
	int32 ComponentsPerBlock = 16;

	/** Components per streaming proxy axis (World Partition only). */
	UPROPERTY(EditAnywhere, Category = "4 Landscape", meta = (ClampMin = "1", ClampMax = "16"))
	int32 WorldPartitionGridSize = 2;

	/** Extra representable height above and below the data range, for artist layers. */
	UPROPERTY(EditAnywhere, Category = "4 Landscape", meta = (ClampMin = "0"))
	double VerticalHeadroomMeters = 100;

	UPROPERTY(EditAnywhere, Category = "4 Landscape")
	ERailwayLandscapeNoData NoData = ERailwayLandscapeNoData::Refuse;

	UPROPERTY(EditAnywhere, Category = "4 Landscape")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** Optional versioned trackbed footprint JSON (EDITOR_INTEGRATION §9). Empty: neutral conformance layer. */
	UPROPERTY(EditAnywhere, Category = "5 Conformance", meta = (FilePathFilter = "Trackbed footprint (*.json)|*.json"))
	FFilePath TrackbedFootprint;

	UPROPERTY(EditAnywhere, Category = "5 Conformance", meta = (ClampMin = "0"))
	double ClearanceMeters = 0.05;

	UPROPERTY(EditAnywhere, Category = "5 Conformance", meta = (ClampMin = "0"))
	double BlendWidthMeters = 5;

	/** Required to replace blocks whose layout changed. Artist height layers are resampled; other content is reported as lost. */
	UPROPERTY(EditAnywhere, Category = "6 Regeneration")
	bool bConfirmLayoutChange = false;

	UPROPERTY(EditAnywhere, Category = "Query")
	FVector2D QueryRouteMeters = FVector2D::ZeroVector;
};

/**
 * Height field supplied by the corridor workflow (Build 005.8) instead of Request.TerrainData.
 * The region is always the whole grid; existing blocks are found by area, not only by key.
 */
struct FRailwayLandscapeSource
{
	Railway::Geo::FRasterGrid Grid;
	FString Name;
	/** Stored as ManifestHash in the block records. */
	FString ContentHash;
	/** Seam-group Z shared by the whole route. */
	Railway::Geo::FLandscapeZPolicy Z;
	/** World Partition runtime grid of the streaming proxies; None keeps the default grid. */
	FName RuntimeGrid;
	/** Restricts the run to these blocks; all others of the tile stay untouched. */
	TOptional<TSet<FIntPoint>> Keys;
};

enum class ERailwayLandscapeMode : uint8 { New, InPlace, LayoutChange };

/** Result of Analyze: validated inputs, plan and existing blocks. */
struct FRailwayLandscapeContext
{
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ARailwayRouteAnchor> Anchor;
	const URailwayRouteDefinition* Route = nullptr;
	const URailwayGeoDefinition* Geo = nullptr;
	/** Null when the heights come from an FRailwayLandscapeSource. */
	URailwayTerrainDataAsset* Terrain = nullptr;
	FString SourceName;
	FName RouteId;
	FTransform RouteToWorld;
	FIntPoint GridSize = FIntPoint::ZeroValue;
	Railway::Geo::FLandscapePlan Plan;
	TOptional<Railway::Geo::FTrackbedFootprint> Footprint;
	Railway::Geo::FConformanceSpec Conformance;
	FString ManifestHash, OriginGroupHash, FootprintHash;
	/** Blocks of this route whose key is part of the plan: regenerated in place or replaced. */
	TArray<TWeakObjectPtr<ALandscape>> Existing;
	/** Other blocks of this route outside the plan: never modified or deleted. */
	TArray<TWeakObjectPtr<ALandscape>> Untouched;
	TArray<FString> Notes;
	ERailwayLandscapeMode Mode = ERailwayLandscapeMode::New;
	TArray<FString> LayoutChanges;
};

struct FRailwayLandscapeResult
{
	TArray<TWeakObjectPtr<ALandscape>> Blocks;
	ERailwayLandscapeMode Mode = ERailwayLandscapeMode::New;
	int32 RestoredArtistLayers = 0;
	TArray<FString> Losses;
};

/** Editor-world service. Game thread only; the batch is not undoable (EDITOR_INTEGRATION §5 rule 6). */
class RAILWAYGEOEDITOR_API FRailwayLandscapeGenerator
{
public:
	static const FName GeneratedLayer;
	static const FName ConformanceLayer;
	static const FName ArtistLayer;

	static bool Analyze(const FRailwayLandscapeRequest& Request, UWorld* World, FRailwayLandscapeContext& Out, FString& Report,
		const FRailwayLandscapeSource* Source = nullptr);
	static bool Generate(const FRailwayLandscapeRequest& Request, UWorld* World, FRailwayLandscapeResult& Out, FString& Report,
		const FRailwayLandscapeSource* Source = nullptr);
	/** Saves the current editor level with its dirty external actor packages (World Partition). */
	static bool Save(UWorld* World, FString& Report);
	static TArray<ALandscape*> FindBlocks(UWorld* World, FName RouteId);
	/** Loads the World Partition region of each block so that its data can be read and written. */
	static void LoadBlocks(UWorld* World, const TArray<ALandscape*>& Blocks);
	/**
	 * Saves the packages of these blocks (landscape, streaming proxies, actor folders) without
	 * touching other dirty content of the level. Optionally releases their proxies from memory:
	 * unpins them and unloads the regions that LoadBlocks loaded. Regions loaded by the user stay.
	 */
	static bool SaveBlocks(UWorld* World, const TArray<ALandscape*>& Blocks, bool bUnload, FString& Error);
	/** External packages of a block: the Landscape and all its streaming proxies, loaded or not. */
	static TArray<FString> BlockPackages(UWorld* World, const ALandscape& Landscape);
	/** Streaming proxies without a Landscape, left by a save that was interrupted between the two. Name: actor package. */
	static TArray<TPair<FGuid, FString>> FindOrphans(UWorld* World);
	/** Deletes generated blocks with their files, for the rollback of a run. Not undoable. */
	static bool RemoveBlocks(UWorld* World, const TArray<ALandscape*>& Blocks, FString& Error);
	static bool RemoveOrphans(UWorld* World, const TArray<FGuid>& Proxies, FString& Error);
	/** Deletes an Outliner folder of the level if nothing is in it. */
	static bool RemoveEmptyFolder(UWorld* World, FName Path, FString& Error);
	/** Package of an Outliner folder, or empty. */
	static FString FolderPackage(UWorld* World, FName Path);
	/** Route-frame rectangle covered by a generated block, metres. */
	static FBox2D BlockRouteBox(const ALandscape& Landscape);
	/** Non-zero engine LOD group key of one seam group: equal for every block that may share a border. */
	static uint32 SeamGroupKey(FName RouteId, const FString& OriginGroupHash, const Railway::Geo::FLandscapeLayoutSpec& Layout,
		double CellMeters, const Railway::Geo::FLandscapeZPolicy& Z);
	static bool ParseFootprint(const FString& Json, Railway::Geo::FTrackbedFootprint& Out, FString& Error);

	/** Test hook (automation only): fail after this many written blocks; negative disables. */
	static int32 ForceFailureAfterBlocks;
	/** Test hook: SaveBlocks fails after the first step. */
	static bool ForceSaveFailure;
	/** Test hook: SaveBlocks stops after the proxies, like a crash between the two steps. */
	static bool ForceFailureAfterProxies;
};

RAILWAYGEOEDITOR_API void OpenRailwayLandscapeWindow();

/** New actors inside of this scope do not get the data layer or folder that is current in the editor. */
struct RAILWAYGEOEDITOR_API FRailwayPlainActorScope
{
	FRailwayPlainActorScope();
	~FRailwayPlainActorScope();
	FRailwayPlainActorScope(const FRailwayPlainActorScope&) = delete;
	FRailwayPlainActorScope& operator=(const FRailwayPlainActorScope&) = delete;
};

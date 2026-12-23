#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RailwayGeoDefinitionTypes.h"
#include "RailwayTerrainCorridor.generated.h"

class URailwayGeoSourceDefinition;

/**
 * Corridor terrain manifest (Build 005.8, TERRAIN_STREAMING §2, GEO-D26).
 * Editor-only bookkeeping: which L0 data tiles a reference corridor needs, which local
 * elevation files cover them and which Landscape blocks were generated from them.
 * It holds no heights and never enters a cooked build. Route-frame metres, SI units.
 * Data tiles, Landscape blocks and World Partition cells are three separate concepts.
 */

UENUM()
enum class ERailwayTileCoverage : uint8
{
	/** Not analysed yet, or inputs changed since the last analysis. */
	Unknown,
	/** Every sample has a source height. */
	Full,
	/** Some samples lack a source height. */
	Partial,
	/** No sample has a source height. */
	Missing
};

UENUM()
enum class ERailwayTileGeneration : uint8
{
	NotGenerated,
	/** Saved Landscape blocks match the tile content. */
	Generated,
	/** Blocks exist, but the tile content or its sources changed. */
	OutOfDate,
	/** Left out on purpose because heights are missing (see Diagnostics). */
	Skipped,
	Failed
};

/** What to cover: reference lines and corridor width. */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayCorridorSettings
{
	GENERATED_BODY()

	/** Imported vector reference (KML, GeoJSON, ...). Selects terrain tiles only; it never creates or changes track. */
	UPROPERTY(EditAnywhere, Category = "Corridor")
	TSoftObjectPtr<URailwayGeoSourceDefinition> Reference;

	/** Line features to follow; empty uses every line of the reference (main line, branches, sidings). */
	UPROPERTY(EditAnywhere, Category = "Corridor")
	TArray<FString> FeatureIds;

	/** Corridor on each side of the reference line. The corridor continues around the line ends with this radius. */
	UPROPERTY(EditAnywhere, Category = "Corridor", meta = (ClampMin = "1", ClampMax = "50000", Units = "m"))
	double HalfWidthMeters = 3000.0;
};

/** Local elevation files that share CRS, licence and import options. Order decides overlaps: first valid sample wins. */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayTerrainSourceSet
{
	GENERATED_BODY()

	/** Key of a per-user data root (Editor Preferences > Plugins > Railway Geo Data). */
	UPROPERTY(EditAnywhere, Category = "Source")
	FName DataRoot;

	/** Folder below the data root that is searched for .tif, .tiff, .asc and .xyz files. Ignored when Files is set. */
	UPROPERTY(EditAnywhere, Category = "Source")
	FString Directory;

	UPROPERTY(EditAnywhere, Category = "Source")
	bool bRecursive = true;

	/** Explicit files below the data root, in priority order. */
	UPROPERTY(EditAnywhere, Category = "Source")
	TArray<FString> Files;

	/** Empty: taken from the embedded georeferencing. Must agree with it when both exist. */
	UPROPERTY(EditAnywhere, Category = "Source")
	FRailwayCrsReference HorizontalCrs;

	UPROPERTY(EditAnywhere, Category = "Source")
	FRailwayCrsReference VerticalCrs;

	UPROPERTY(EditAnywhere, Category = "Source")
	FRailwayGeoDataProvenance Provenance;

	UPROPERTY(EditAnywhere, Category = "Source", AdvancedDisplay)
	FIntVector XYZColumns = FIntVector(0, 1, 2);

	UPROPERTY(EditAnywhere, Category = "Source", AdvancedDisplay)
	bool bAcceptWgs84Etrs89Approximation = false;

	UPROPERTY(EditAnywhere, Category = "Source", AdvancedDisplay)
	FName GeoidGridDataRoot;

	UPROPERTY(EditAnywhere, Category = "Source", AdvancedDisplay)
	FString GeoidGridRelativePath;

	UPROPERTY(EditAnywhere, Category = "Source", AdvancedDisplay)
	FString GeoidGridSha256;
};

/** One indexed elevation file. Position in the manifest array is its overlap priority. */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayTerrainSourceFile
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "File")
	int32 SourceSet = 0;

	/** DataRoot, relative path, SHA-256 and size; no absolute path is stored. */
	UPROPERTY(VisibleAnywhere, Category = "File")
	FName DataRoot;

	UPROPERTY(VisibleAnywhere, Category = "File")
	FRailwayGeoFileEntry Entry;

	/** Hash of the import options that produced the metadata below. */
	UPROPERTY(VisibleAnywhere, Category = "File")
	FString OptionsHash;

	UPROPERTY(VisibleAnywhere, Category = "File")
	FRailwayCrsReference HorizontalCrs;

	UPROPERTY(VisibleAnywhere, Category = "File")
	FRailwayCrsReference VerticalCrs;

	/** Sample positions, source CRS axes (easting/longitude, northing/latitude). */
	UPROPERTY(VisibleAnywhere, Category = "File")
	FVector2D BoundsMin = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "File")
	FVector2D BoundsMax = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "File")
	FIntPoint Samples = FIntPoint::ZeroValue;

	/** Largest sample spacing in source CRS units. */
	UPROPERTY(VisibleAnywhere, Category = "File")
	double CellSize = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "File")
	int64 ValidSamples = 0;

	UPROPERTY(VisibleAnywhere, Category = "File")
	double MinHeight = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "File")
	double MaxHeight = 0.0;

	/** Empty when the file is usable. Unusable files never contribute heights. */
	UPROPERTY(VisibleAnywhere, Category = "File")
	FString Error;
};

/** One planned L0 data tile (GEO-D22: 1020 m edge, 1021 samples, lattice anchored at the route origin). */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayCorridorTile
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FString TileId;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	int32 Level = 0;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FIntPoint Key = FIntPoint::ZeroValue;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FVector2D MinRouteMeters = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FVector2D MaxRouteMeters = FVector2D::ZeroVector;

	/** Samples per axis and their spacing. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	int32 Samples = 1021;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	double CellSizeMeters = 1.0;

	/** SHA-256 of the assigned files in priority order. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	TArray<FString> Sources;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	ERailwayTileCoverage Coverage = ERailwayTileCoverage::Unknown;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	int64 ValidSamples = 0;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	int64 MissingSamples = 0;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	bool bHasZRange = false;

	/** Route-local heights, metres above the route origin. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	double MinZ = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	double MaxZ = 0.0;

	/** Hash of everything that determines the heights. Unchanged hash: the tile is not processed again. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FString InputHash;

	/** SHA-256 of the resampled heights and their validity mask. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FString ContentHash;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	ERailwayTileGeneration Generation = ERailwayTileGeneration::NotGenerated;

	/** Keys of the generated Landscape blocks on the GEO-D25 block lattice. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	TArray<FIntPoint> Blocks;

	/** Heights and options for which no complete block was possible; such a tile is not tried again. */
	UPROPERTY(VisibleAnywhere, Category = "Tile")
	FString SkippedHash;

	UPROPERTY(VisibleAnywhere, Category = "Tile")
	TArray<FString> Diagnostics;
};

UCLASS()
class RAILWAYDEFINITIONS_API URailwayTerrainCorridorAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentFormatVersion = 1;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	int32 FormatVersion = CurrentFormatVersion;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	FName RouteDefinitionId;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	FString OriginGroupHash;

	UPROPERTY(EditAnywhere, Category = "Corridor", meta = (ShowOnlyInnerProperties))
	FRailwayCorridorSettings Corridor;

	UPROPERTY(EditAnywhere, Category = "Elevation data")
	TArray<FRailwayTerrainSourceSet> SourceSets;

	/** Hash of the corridor settings and the reference geometry that produced Tiles. */
	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	FString PlanHash;

	/** Hash of the ordered source sets that Files and Tiles were analysed with. */
	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	FString SourcesHash;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	double CentrelineLengthMeters = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	TArray<FRailwayTerrainSourceFile> Files;

	/** Sorted by level, Y, X. */
	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	TArray<FRailwayCorridorTile> Tiles;

	/** Tiles that have generated blocks but left the corridor. Their Landscape is never deleted automatically. */
	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	TArray<FRailwayCorridorTile> RetiredTiles;

	/** Shared Landscape Z of all generated blocks (seam group). */
	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	bool bHasSeamZ = false;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	double SeamLocationZMeters = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	double SeamScaleZ = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "Manifest")
	TArray<FString> Diagnostics;

	virtual bool IsEditorOnly() const override { return true; }
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};

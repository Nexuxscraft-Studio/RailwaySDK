#pragma once

#include "CoreMinimal.h"
#include "RailwayGeoDefinitionTypes.h"
#include "GeoVectorImport.h"
#include "GeoVectorImportService.generated.h"

class URailwayGeoDefinition;
class URailwayRouteDefinition;
class URailwayGeoSourceDefinition;
class UWorld;

/** Inputs of the minimal vector import workflow (Tools > Railway > Import Geo Vector Reference). */
USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayVectorImportRequest
{
	GENERATED_BODY()

	/** Route whose GeoDefinition defines the route frame. Alternatively set Geo directly. */
	UPROPERTY(EditAnywhere, Category = "Target")
	TSoftObjectPtr<URailwayRouteDefinition> Route;

	UPROPERTY(EditAnywhere, Category = "Target")
	TSoftObjectPtr<URailwayGeoDefinition> Geo;

	UPROPERTY(EditAnywhere, Category = "Source", meta = (FilePathFilter = "Vector data (*.kml;*.kmz;*.geojson;*.json;*.gpx;*.csv;*.txt)|*.kml;*.kmz;*.geojson;*.json;*.gpx;*.csv;*.txt"))
	FFilePath File;

	/** Key of a per-user data root (Editor Preferences > Plugins > Railway Geo Data); the file must lie below it. */
	UPROPERTY(EditAnywhere, Category = "Source")
	FName DataRoot;

	/** Content folder of the new GeoSource asset, e.g. /Game/Railway/Geo. */
	UPROPERTY(EditAnywhere, Category = "Asset")
	FString DestinationFolder = TEXT("/Game/Railway/Geo");

	UPROPERTY(EditAnywhere, Category = "Asset")
	FName DefinitionId;

	UPROPERTY(EditAnywhere, Category = "Asset")
	FText DisplayName;

	UPROPERTY(EditAnywhere, Category = "Provenance")
	FRailwayGeoDataProvenance Provenance;

	UPROPERTY(EditAnywhere, Category = "Settings")
	FRailwayVectorSettings Settings;

	/** Existing GeoSource for Reimport and Draw. */
	UPROPERTY(EditAnywhere, Category = "Existing")
	TSoftObjectPtr<URailwayGeoSourceDefinition> ExistingSource;
};

enum class ERailwayVectorReimport : uint8 { Unchanged, Updated, Failed };

/** Editor-side asset workflow on top of RailwayGeoImport. Game thread only. */
class RAILWAYGEOEDITOR_API FGeoVectorImportService
{
public:
	static const URailwayGeoDefinition* ResolveGeo(const FRailwayVectorImportRequest& Request, FText& OutError);
	/**
	 * Checks a file entry as typed, pasted or returned by a file dialog. Only files inside the data root pass.
	 * Outer spaces and one pair of quotation marks are ignored. A relative entry is read below the data root
	 * first and then below the process folder (relative results of the file dialog). Read OutAbsolute, not the
	 * entry. OutError names the cause and never contains a folder.
	 */
	static bool ResolveInputFile(FName DataRoot, const FString& Entry, FString& OutAbsolute, FString& OutRelative, FText& OutError);
	/** Relative path only; same rules as ResolveInputFile. */
	static bool MakeRelative(FName DataRoot, const FString& File, FString& OutRelative, FText& OutError)
	{
		FString Absolute;
		return ResolveInputFile(DataRoot, File, Absolute, OutRelative, OutError);
	}
	/** Entry without outer spaces and one pair of quotation marks. */
	static FString CleanEntry(const FString& Entry);
	/** Absolute path of the first manifest file of a source (never logged). */
	static FString ResolveSourceFile(const URailwayGeoSourceDefinition& Source, FText& OutError);
	static FString ResolveGeoidGrid(const FRailwayVectorSettings& Settings);

	static Railway::Geo::FVectorFileProbe Probe(const FRailwayVectorImportRequest& Request);
	/** The source as Import would create it, in memory only and without a check of the provenance. Null if the file cannot be used. */
	static URailwayGeoSourceDefinition* Read(const FRailwayVectorImportRequest& Request, TArray<FRailwayGeoDiagnostic>& OutDiagnostics, FText& OutError);
	/** Creates and saves a new GeoSource atomically; nothing is written on failure. */
	static URailwayGeoSourceDefinition* Import(const FRailwayVectorImportRequest& Request,
		TArray<FRailwayGeoDiagnostic>& OutDiagnostics, FText& OutError);
	/**
	 * Rereads the source file. Unchanged hash, importer version, settings and origin group means no
	 * work unless bForce. On failure the asset is left untouched. Updates are transactional and
	 * leave the package dirty; call SaveSource to persist.
	 */
	static ERailwayVectorReimport Reimport(URailwayGeoSourceDefinition& Source, const FRailwayVectorSettings* NewSettings,
		bool bForce, TArray<FRailwayGeoDiagnostic>& OutDiagnostics, FText& OutError);
	static bool SaveSource(URailwayGeoSourceDefinition& Source, FText& OutError);
	/** True if the data no longer match their GeoDefinition origin group or importer version. */
	static bool IsOutOfDate(const URailwayGeoSourceDefinition& Source, FText& OutReason);

	/** Debug-draws the reference geometry for every route anchor whose route uses the source's GeoDefinition. */
	static int32 Draw(UWorld* World, const URailwayGeoSourceDefinition& Source, float DurationSeconds, FText& OutError);
	static int32 DrawCorridor(UWorld* World, const URailwayGeoSourceDefinition& Source, const Railway::Geo::FVectorCorridorRegion& Corridor,
		float DurationSeconds, FText& OutError);
	static void ClearDrawing(UWorld* World);
	/** Route ids of anchors in World whose route references the source's GeoDefinition. */
	static TArray<FName> MatchingRoutes(UWorld* World, const URailwayGeoSourceDefinition& Source);

	/** Path of the import report below the Saved folder. */
	static FString ReportKey(const FString& PackageName);
	static FString FormatDiagnostics(const TArray<FRailwayGeoDiagnostic>& Diagnostics);
};

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "RailwayGeoDefinitionTypes.generated.h"

class URailwayGeoSourceDefinition;
class URailwayGeoDefinition;
class UMaterialInterface;

UENUM(BlueprintType)
enum class ERailwayCrsKind : uint8 { None, Geographic2D, Geographic3D, Geocentric, Projected, Vertical, Engineering };

UENUM(BlueprintType)
enum class ERailwayHeightKind : uint8 { None, Ellipsoidal, Orthometric, Normal, NormalOrthometric, LocalUnspecified };

UENUM(BlueprintType)
enum class ERailwayCrsResolution : uint8 { Unresolved, MigratedFromToken, AssignedByUser, Resolved };

UENUM(BlueprintType)
enum class ERailwayOriginHeightSource : uint8 { Unknown, OfficialSurvey, SampledFromSource, AssignedByUser };

UENUM(BlueprintType)
enum class ERailwayRouteProjectionScaleMode : uint8 { Ellipsoid, GroundAtOrigin };

UENUM(BlueprintType)
enum class ERailwayLicenseIdScheme : uint8 { SPDX, Official, Proprietary };

UENUM(BlueprintType)
enum class ERailwayGeoSourceKind : uint8 { TerrainRaster, SurfaceRaster, PointCloud, VectorReference, Orthophoto, GeoidGrid };

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayCrsReference
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Authority;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Code;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Wkt2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayCrsKind Kind = ERailwayCrsKind::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayHeightKind HeightKind = ERailwayHeightKind::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasCoordinateEpoch = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double CoordinateEpochYear = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayCrsResolution Resolution = ERailwayCrsResolution::Unresolved;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString CachedName;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayGeoDataProvenance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Provider;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString ProductName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString SourceUrl;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayLicenseIdScheme LicenseIdScheme = ERailwayLicenseIdScheme::SPDX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString LicenseId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString LicenseUrl;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Attribution;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bCommercialUseAllowed = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bRedistributionAllowed = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString LicenseReviewedBy;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString LicenseReviewDate;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString AcquisitionDate;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString DownloadDate;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Notes;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayGeoFileEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString RelativePath;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Sha256;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	int64 SizeBytes = 0;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTerrainSourceUse
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TSoftObjectPtr<URailwayGeoSourceDefinition> Source;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<int32> AllowedLevels;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FVector2D> ClipPolygon;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayCorridorSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FName CentrelineSource;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<double> HalfWidthsMeters;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTerrainLevel
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double CellSizeMeters = 1.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 TileSamples = 257;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasOuterDistance = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double OuterDistanceMeters = 0.0;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayLandscapeSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 QuadsPerSection = 63;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 SectionsPerComponent = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 ComponentsPerBlock = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FName ZPolicy;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TSoftObjectPtr<UMaterialInterface> Material;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTerrainTileRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 Level = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 Ix = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 Iy = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString ContentHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString RelativeFile;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasZRange = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	double MinZ = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	double MaxZ = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	double AccuracyRssM = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	uint8 Flags = 0;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayRasterSettings
{
	GENERATED_BODY()


    UPROPERTY(EditAnywhere, Category="Raster")
    FIntVector XYZColumns = FIntVector(0,1,2);
    UPROPERTY(EditAnywhere, Category="Raster")
    double StepMeters = 1;
    UPROPERTY(EditAnywhere, Category="Raster")
    FVector2D MinRouteMeters = FVector2D(-510,-510);
    UPROPERTY(EditAnywhere, Category="Raster")
    FVector2D MaxRouteMeters = FVector2D(510,510);
    UPROPERTY(EditAnywhere, Category="Raster")
    bool bClipGeographic = false;
    UPROPERTY(EditAnywhere, Category="Raster")
    FVector2D MinLonLat = FVector2D(-180,-90);
    UPROPERTY(EditAnywhere, Category="Raster")
    FVector2D MaxLonLat = FVector2D(180,90);
    UPROPERTY(EditAnywhere, Category="Raster")
    TSoftObjectPtr<URailwayGeoSourceDefinition> Corridor;
    UPROPERTY(EditAnywhere, Category="Raster")
    FString FeatureId;
    UPROPERTY(EditAnywhere, Category="Raster")
    double HalfWidthMeters = 500;
    UPROPERTY(EditAnywhere, Category="Raster")
    double MarginMeters = 2;
    UPROPERTY(EditAnywhere, Category="Raster")
    bool bAcceptWgs84Etrs89Approximation = false;
    UPROPERTY(EditAnywhere, Category="Raster")
    FName GeoidGridDataRoot;
    UPROPERTY(EditAnywhere, Category="Raster")
    FString GeoidGridRelativePath;
    UPROPERTY(EditAnywhere, Category="Raster")
    FString GeoidGridSha256;
    UPROPERTY(VisibleAnywhere, Category="Raster")
    TSoftObjectPtr<URailwayGeoDefinition> RouteGeo;
};

UENUM()
enum class ERailwayVectorFormat : uint8 { Auto, Kml, Kmz, GeoJson, Gpx, Csv };

/** Import options of one vector source (GEO_DATA_IMPORT §4). Stored for deterministic reimport. */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayVectorSettings
{
	GENERATED_BODY()

	/** Auto detects by content; an explicit value must agree with the content. */
	UPROPERTY(EditAnywhere, Category = "Vector")
	ERailwayVectorFormat Format = ERailwayVectorFormat::Auto;

	/** Required for CSV and for a confirmed legacy GeoJSON 'crs'. Formats with a fixed CRS reject a different value. */
	UPROPERTY(EditAnywhere, Category = "Vector")
	FRailwayCrsReference HorizontalCrs;

	/** Vertical CRS of CSV heights or GPX <ele>. Empty: such heights are kept in the source but not used. */
	UPROPERTY(EditAnywhere, Category = "Vector")
	FRailwayCrsReference VerticalCrs;

	/** Explicitly accept the ETRS89/WGS 84 null transformation (EPSG:1149) with the stated accuracy. */
	UPROPERTY(EditAnywhere, Category = "Vector")
	bool bAcceptWgs84Etrs89Approximation = false;

	UPROPERTY(EditAnywhere, Category = "Vector", meta = (ClampMin = "0.0"))
	double ApproximationAccuracyMeters = 1.0;

	/** Accept a legacy GeoJSON 2008 'crs' EPSG member (RFC 7946 forbids it). */
	UPROPERTY(EditAnywhere, Category = "Vector")
	bool bConfirmLegacyGeoJsonCrs = false;

	/** Drop invalid features or CSV rows with a warning instead of failing. Syntax errors always fail. */
	UPROPERTY(EditAnywhere, Category = "Vector")
	bool bSkipInvalidFeatures = false;

	/** Keep features whose folder path starts with this prefix. */
	UPROPERTY(EditAnywhere, Category = "Vector")
	FString PathFilter;

	/** Maximum route-frame segment length after reprojection; 0 disables densification. */
	UPROPERTY(EditAnywhere, Category = "Vector", meta = (ClampMin = "0.0"))
	double DensifyStepMeters = 10.0;

	/** Optional quasigeoid grid for ellipsoidal heights (GCG2016 converted by Scripts/Convert-GCG2016.py). */
	UPROPERTY(EditAnywhere, Category = "Vector|Heights")
	FName GeoidGridDataRoot;

	UPROPERTY(EditAnywhere, Category = "Vector|Heights")
	FString GeoidGridRelativePath;

	UPROPERTY(EditAnywhere, Category = "Vector|Heights")
	FString GeoidGridSha256;

	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvDelimiter = TEXT(",");

	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvDecimalSeparator = TEXT(".");

	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	bool bCsvHasHeader = true;

	/** Header name or #<1-based index>. Longitude or easting. */
	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvXColumn;

	/** Header name or #<1-based index>. Latitude or northing. */
	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvYColumn;

	/** Optional height column; empty cells are missing heights, not zero. */
	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvZColumn;

	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvIdColumn;

	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	FString CsvNameColumn;

	/** Rows sharing the id column form one LineString in row order. */
	UPROPERTY(EditAnywhere, Category = "Vector|CSV")
	bool bCsvLinesById = false;
};

UENUM()
enum class ERailwayVectorGeometryKind : uint8 { Point, MultiPoint, LineString, MultiLineString, Polygon, MultiPolygon, GeometryCollection };

UENUM()
enum class ERailwayVectorPartType : uint8 { Point, LineString, Polygon };

/** Source convention of the third coordinate (same order as Railway::Geo::EVectorHeightMode). */
UENUM()
enum class ERailwayVectorHeightMode : uint8 { None, Ignored, EllipsoidalWgs84, Egm96, LocalUnspecified, AssignedVerticalCrs };

UENUM()
enum class ERailwayGeoDiagnosticSeverity : uint8 { Info, Warning, Error };

/**
 * One ring of a part. SourceCoordinates use the source CRS axes (X longitude or easting,
 * Y latitude or northing, Z source height, 0 when absent: see VertexFlags). RouteMeters
 * are route-frame metres (X forward, Y right, Z = H - H0); Z is 0 unless the part has a route height.
 */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayVectorRing
{
	GENERATED_BODY()

	/** Bits of VertexFlags. */
	static constexpr uint8 HasSourceHeightFlag = 1;
	static constexpr uint8 DensifiedFlag = 2;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FVector> SourceCoordinates;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<uint8> VertexFlags;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FVector> RouteMeters;

	/** Empty or one ISO 8601 text per vertex (GPX, gx:Track); empty text = unknown. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FString> Times;
};

USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayVectorPart
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	ERailwayVectorPartType Type = ERailwayVectorPartType::Point;

	/** Point and LineString: one ring. Polygon: outer ring, then holes. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FRailwayVectorRing> Rings;

	/** RouteMeters.Z holds transformed physical heights in the route vertical CRS. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	bool bHasRouteHeight = false;
};

USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayVectorAttribute
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Key;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Value;
};

/** Format-independent reference feature. Never authoritative track geometry (GEO-D11). */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayVectorFeature
{
	GENERATED_BODY()

	/** Unique within the source; derived from SourceId or the document order. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString FeatureId;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString SourceId;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Name;

	/** Plain text as written in the file; never rendered as HTML. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Description;

	/** Document/folder path (KML), section (GPX) or empty. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Path;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	ERailwayVectorGeometryKind Kind = ERailwayVectorGeometryKind::Point;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	ERailwayVectorHeightMode HeightMode = ERailwayVectorHeightMode::None;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FRailwayVectorPart> Parts;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FRailwayVectorAttribute> Attributes;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FBox RouteBoundsMeters = FBox(ForceInit);

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString SourceLocation;
};

USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayGeoDiagnostic
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	ERailwayGeoDiagnosticSeverity Severity = ERailwayGeoDiagnosticSeverity::Info;

	/** Stable rule identifier, e.g. KML-NETWORKLINK. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Rule;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Message;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString Location;
};

/** Imported reference geometry of one vector source, already in the route frame of RouteGeo. */
USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayVectorData
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	ERailwayVectorFormat Format = ERailwayVectorFormat::Auto;

	/** GeoDefinition whose route frame RouteMeters refer to. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TSoftObjectPtr<URailwayGeoDefinition> RouteGeo;

	/** Origin group of RouteGeo at import; a mismatch marks the data out of date. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString OriginGroupHash;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString HorizontalTransform;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FString VerticalTransform;

	/** Horizontal operation accuracy in metres; negative = unknown. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	double HorizontalAccuracyMeters = -1.0;

	/** Approximate accuracy class (KML/GPX/GeoJSON or an accepted null datum shift). */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	bool bApproximate = false;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FRailwayVectorFeature> Features;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	FBox RouteBoundsMeters = FBox(ForceInit);

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FRailwayVectorAttribute> Metadata;

	/** KMZ entries that were listed but not imported. */
	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FString> EmbeddedResources;

	UPROPERTY(VisibleAnywhere, Category = "Vector")
	TArray<FRailwayGeoDiagnostic> Diagnostics;

	const FRailwayVectorFeature* FindFeature(const FString& Id) const
	{
		return Features.FindByPredicate([&Id](const FRailwayVectorFeature& F) { return F.FeatureId == Id; });
	}
	bool IsEmpty() const { return Features.IsEmpty(); }
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayPointCloudSettings
{
	GENERATED_BODY()


};

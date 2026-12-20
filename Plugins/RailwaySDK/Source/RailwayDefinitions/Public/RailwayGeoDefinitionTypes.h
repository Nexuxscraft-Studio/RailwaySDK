#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "RailwayGeoDefinitionTypes.generated.h"

class URailwayGeoSourceDefinition;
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


};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayVectorSettings
{
	GENERATED_BODY()


};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayPointCloudSettings
{
	GENERATED_BODY()


};

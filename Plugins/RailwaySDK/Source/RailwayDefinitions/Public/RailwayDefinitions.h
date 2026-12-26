#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RailwayGeoDefinitionTypes.h"
#include "RailwayDefinitions.generated.h"

class UWorld;
class UStaticMesh;
class URailwayTrackVisualDefinition;

/** Shared identity and schema for reusable railway assets. */
UCLASS(Abstract, BlueprintType)
class RAILWAYDEFINITIONS_API URailwayDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Unique within the definition type. Keep stable across asset moves and renames. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AssetRegistrySearchable, Category = "Identity")
	FName DefinitionId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identity")
	FText DisplayName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Identity")
	int32 SchemaVersion = 1;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
	virtual int32 GetCurrentSchemaVersion() const { return 1; }
	bool Validate(TArray<FText>& Errors) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayGeoDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double LatitudeDegrees = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double LongitudeDegrees = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double ElevationMeters = 0.0;

	/** Clockwise heading of route +X from true north. +Y points right, +Z up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double HeadingRadians = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasGeographicReference = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCrsReference GeographicCrs;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCrsReference VerticalCrs;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCrsReference ReferenceProjectedCrs;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString LegacyCrsText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString LegacyVerticalDatumText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayOriginHeightSource OriginHeightSource = ERailwayOriginHeightSource::Unknown;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString OriginHeightNote;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayRouteProjectionScaleMode RouteProjectionScaleMode = ERailwayRouteProjectionScaleMode::Ellipsoid;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double RouteProjectionScaleFactor = 1.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString ScaleFactorSource;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bOriginLocked = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString OriginGroupHash;

	UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage="Use ReferenceProjectedCrs"))
	FString CRS_DEPRECATED;

	UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage="Use VerticalCrs"))
	FString VerticalDatum_DEPRECATED;

	URailwayGeoDefinition();
	virtual int32 GetCurrentSchemaVersion() const override { return 2; }
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* Property) const override;
#endif
	bool LockOrigin();
	FString ComputeOriginGroupHash() const;
	bool ResolveCrs(const FRailwayCrsReference& Horizontal, const FRailwayCrsReference& Vertical);
	void MigrateSchemaOne();

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayGeoSourceDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	ERailwayGeoSourceKind Kind = ERailwayGeoSourceKind::TerrainRaster;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCrsReference HorizontalCrs;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCrsReference VerticalCrs;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayGeoDataProvenance Provenance;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FName DataRoot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FRailwayGeoFileEntry> Files;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FInstancedStruct Settings;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double NominalResolutionMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double StatedVerticalAccuracyMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	double StatedHorizontalAccuracyMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasNominalResolution = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasStatedVerticalAccuracy = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	bool bHasStatedHorizontalAccuracy = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FBox2D BoundsInSourceCrs = FBox2D(ForceInit);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString ImportReportKey;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString SettingsHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 ImporterVersion = 0;

	/** VectorReference only: imported reference geometry (Build 005.4). Written by RailwayGeoEditor. */
	UPROPERTY(VisibleAnywhere, Category = "Geo", AdvancedDisplay)
	FRailwayVectorData VectorData;

#endif

	virtual bool IsEditorOnly() const override { return true; }

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTerrainDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Format = TEXT("RailwayTerrainManifest");

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString HashAlgorithm = TEXT("SHA-256");

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString Units = TEXT("m");

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString OriginGroupHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 FormatVersion = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	int32 GeneratorVersion = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCrsReference VerticalCrs;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FVector2D TileOriginRouteMeters = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FRailwayTerrainLevel> Levels;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FString> SourceSettingsHashes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FRailwayTerrainTileRecord> Records;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<uint8> TileData;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTerrainDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TSoftObjectPtr<URailwayGeoDefinition> Geo;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FRailwayGeoDataProvenance> Attributions;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayCorridorSpec Corridor;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FRailwayTerrainLevel> Levels;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FVector2D TileOriginRouteMeters = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FRailwayLandscapeSettings LandscapeSettings;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	TSoftObjectPtr<URailwayTerrainDataAsset> RuntimeData;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString ManifestHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Geo")
	FString SettingsHash;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TArray<FRailwayTerrainSourceUse> Sources;

#endif

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayRouteDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	/** Limits for a gauge that is set. They catch millimetres entered as metres, not unusual railways. */
	static constexpr double MinGaugeMeters = 0.1;
	static constexpr double MaxGaugeMeters = 3.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FText Description;

	/**
	 * Level that contains the route. "Open Route" opens it. Empty in routes made before schema 3 until the user assigns it;
	 * the route itself works without it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TSoftObjectPtr<UWorld> Level;

	/** Place or region of the route. Optional. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FText Region;

	/** Who made the route. Optional. Everybody who gets the asset can read it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FString Author;

	/**
	 * Gauge that editor tools suggest for new tracks, in metres; 0: not set. Only a preset: every track has its own
	 * gauge, and a route may contain several. Changing it never changes existing tracks.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	double DefaultGaugeMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TSoftObjectPtr<URailwayGeoDefinition> Geo;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	TSoftObjectPtr<URailwayTerrainDefinition> Terrain;

	/** Schema 2 added Region, Author and DefaultGaugeMeters, schema 3 added Level. */
	URailwayRouteDefinition();
	virtual int32 GetCurrentSchemaVersion() const override { return 3; }
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTrackDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	FName TrackType;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	TSoftObjectPtr<URailwayTrackVisualDefinition> VisualDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	FName RailProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	FName SleeperType;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	FName Superstructure;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTrackRuleDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRule")
	double GaugeMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRule")
	double MinSpeedMetersPerSecond = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRule")
	double MaxSpeedMetersPerSecond = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRule")
	double MinRadiusMeters = 0.0;

	/** Maximum absolute rise divided by horizontal run. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRule")
	double MaxGradeRatio = 0.0;

	/** Maximum absolute rail height difference. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRule")
	double MaxCantMeters = 0.0;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTrackNetworkDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackNetwork")
	TSoftObjectPtr<URailwayRouteDefinition> Route;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackNetwork")
	TArray<FName> NodeIds;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackNetwork")
	TArray<FName> SegmentIds;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTurnoutDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turnout")
	FName TurnoutType;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turnout")
	double LengthMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turnout")
	double RadiusMeters = 0.0;

	/** Diverging angle magnitude. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turnout")
	double AngleRadians = 0.0;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayPlatformDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Platform")
	double LengthMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Platform")
	double WidthMeters = 0.0;

	/** Top surface above rail level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Platform")
	double HeightMeters = 0.0;

	/** Signed offset (+Y right) from track centerline to platform edge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Platform")
	double LateralOffsetMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Platform")
	TArray<TSoftObjectPtr<UStaticMesh>> Models;

	/** Snap points in model-local meters. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Platform")
	TArray<FVector> AnchorPointsMeters;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayStationDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	/** Route-local position relative to the geographic origin, in meters. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Station")
	FVector PositionMeters = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Station")
	TArray<TSoftObjectPtr<URailwayPlatformDefinition>> Platforms;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayVehicleDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	FName VehicleType;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	double MassKilograms = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	double LengthMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	double WidthMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	double HeightMeters = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	double GaugeMeters = 0.0;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

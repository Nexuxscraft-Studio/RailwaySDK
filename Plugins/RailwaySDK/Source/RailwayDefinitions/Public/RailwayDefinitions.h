#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RailwayDefinitions.generated.h"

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

	/** Projected coordinate reference system identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString CRS;

	/** Height reference for the geographic origin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geo")
	FString VerticalDatum;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayRouteDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TSoftObjectPtr<URailwayGeoDefinition> Geo;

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

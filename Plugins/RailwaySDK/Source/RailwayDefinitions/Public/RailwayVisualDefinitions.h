#pragma once

#include "RailwayDefinitions.h"
#include "RailwayVisualDefinitions.generated.h"

class UMaterialInterface;

UENUM(BlueprintType)
enum class ERailwayProfileEdge : uint8 { Hard, Soft };

UENUM(BlueprintType)
enum class ERailwayCrossSectionAnchor : uint8 { Track, Level };

UENUM(BlueprintType)
enum class ERailwayTrackbedDatum : uint8 { RunningSurface, SleeperBottom };

UENUM(BlueprintType)
enum class ERailwaySleeperCategory : uint8 { Timber, Concrete, Steel, Other };

UENUM(BlueprintType)
enum class ERailwayTrackCollisionMode : uint8 { None, Simple, Complex };

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayDataProvenance
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DataProvenance")
	bool bSynthetic = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DataProvenance")
	FString Source;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DataProvenance")
	FString License;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DataProvenance")
	FString ValidityRange;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "DataProvenance")
	FString Notes;

};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayProfileVertex
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ProfileVertex")
	FVector2D PositionMeters = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ProfileVertex")
	ERailwayProfileEdge Edge = ERailwayProfileEdge::Hard;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ProfileVertex")
	uint8 MaterialRegion = 0;

};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTrackbedVertex
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackbedVertex")
	FVector2D PositionMeters = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackbedVertex")
	ERailwayProfileEdge Edge = ERailwayProfileEdge::Hard;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackbedVertex")
	uint8 MaterialRegion = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackbedVertex")
	ERailwayCrossSectionAnchor Anchor = ERailwayCrossSectionAnchor::Track;

};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayRailProfileLod
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RailProfileLod")
	TArray<FRailwayProfileVertex> Outline;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RailProfileLod")
	double MaxDeviationMeters = 0;

};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayLodTolerance
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LodTolerance")
	double ChordErrorMeters = 0.001;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LodTolerance", meta=(Units="Degrees"))
	double FrameAngleDegrees = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LodTolerance")
	double MaxSpacingMeters = 8;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LodTolerance")
	double MinSpacingMeters = 0.05;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LodTolerance")
	int32 MaxDepth = 12;

};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTrackRenderSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	TArray<FRailwayLodTolerance> Lods;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	TArray<float> LodScreenSizes;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	double ChunkTargetLength = 200;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	double ChunkSnapDistance = 0.05;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	double ChunkOriginGrid = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	ERailwayTrackCollisionMode CollisionMode = ERailwayTrackCollisionMode::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	bool bCastShadows = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	bool bUseHierarchicalInstancing = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	int32 MaxStationsPerChunk = 20000;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackRenderSettings")
	int32 MaxVerticesPerChunk = 500000;

	FRailwayTrackRenderSettings();
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayRailProfileDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RailProfile")
	TArray<FRailwayRailProfileLod> Lods;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RailProfile")
	TArray<FName> MaterialRegionNames;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RailProfile")
	FRailwayDataProvenance Provenance;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwaySleeperDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	TArray<TSoftObjectPtr<UStaticMesh>> Meshes;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	FVector AnchorOffsetMeters = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	FRotator AssetToTrackRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	double NominalLengthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	double NominalWidthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	double NominalHeightMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	TSoftObjectPtr<UMaterialInterface> MaterialOverride;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	bool bIncludesFasteners = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	ERailwaySleeperCategory Category = ERailwaySleeperCategory::Other;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleeper")
	FRailwayDataProvenance Provenance;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayFastenerDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fastener")
	TSoftObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fastener")
	FVector AnchorOffsetMeters = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fastener")
	FRotator AssetToTrackRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fastener")
	TArray<FVector2D> SeatOffsetsMeters;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fastener")
	bool bMirrorForLeftRail = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fastener")
	FRailwayDataProvenance Provenance;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTrackbedDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	TArray<FRailwayTrackbedVertex> TopSurface;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	ERailwayTrackbedDatum Datum = ERailwayTrackbedDatum::RunningSurface;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	TArray<FName> MaterialRegionNames;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	TArray<TSoftObjectPtr<UMaterialInterface>> Materials;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	double TileLengthAlongMeters = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	double TileLengthAcrossMeters = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	FRailwayDataProvenance Provenance;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTrackVisualDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TSoftObjectPtr<URailwayRailProfileDefinition> RailProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> RailMaterials;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	double RailInclinationRadians = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	double SeatPadThicknessMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TSoftObjectPtr<URailwaySleeperDefinition> Sleeper;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	double SleeperSpacingMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	double SleeperGridOffsetMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TArray<TSoftObjectPtr<URailwayFastenerDefinition>> Fasteners;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TSoftObjectPtr<URailwayTrackbedDefinition> Trackbed;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	FRailwayTrackRenderSettings RenderSettings;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	double MaxRailWidthMismatchMeters = 0.002;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	double MaxRailWidthErrorMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	FRailwayDataProvenance Provenance;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

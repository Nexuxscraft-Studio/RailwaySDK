#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RailwayGeoTerrainBlockComponent.generated.h"

class URailwayTerrainDataAsset;
class URailwayGeoSubsystem;

/**
 * Generation record of one RailwayGeo Landscape block (EDITOR_INTEGRATION §5 rule 5).
 * Attached by RailwayGeoEditor to each generated ALandscape and saved with it. Holds the
 * route identity, the block layout and the hashes used to decide in-place or
 * layout-changing regeneration. Route metres; Scale values are Unreal actor scale.
 */
UCLASS(ClassGroup = Railway, meta = (BlueprintSpawnableComponent = "false"))
class RAILWAYGEO_API URailwayGeoTerrainBlockComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentGeneratorVersion = 508;
	/** 507 blocks hold the same heights and stay valid; they lack the shared LOD group (GEO-D27). */
	static constexpr int32 OldestSupportedGeneratorVersion = 507;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FName RouteDefinitionId;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FIntPoint BlockKey = FIntPoint::ZeroValue;

	/** Grid vertex of the block min corner in the source terrain grid. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FIntPoint MinVertex = FIntPoint::ZeroValue;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FIntPoint ComponentCount = FIntPoint::ZeroValue;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	int32 QuadsPerSection = 0;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	int32 SectionsPerComponent = 0;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	int32 WorldPartitionGridSize = 0;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	double CellSizeMeters = 0.0;

	/** Route-frame position of the min vertex, metres. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FVector2D MinRouteMeters = FVector2D::ZeroVector;

	/** Seam-group height relative to the route origin, metres (Landscape Location.Z minus anchor Z). */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	double SeamLocationZMeters = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	double ScaleZ = 0.0;

#if WITH_EDITORONLY_DATA
	/** Source height field. Editor-only so cooking does not pull the height field into packaged builds. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	TSoftObjectPtr<URailwayTerrainDataAsset> TerrainData;
#endif

	/** SHA-256 over the source tile content hashes. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FString ManifestHash;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FString OriginGroupHash;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FString FootprintHash;

	/** SHA-256 of the layout fields; equal hashes permit in-place regeneration. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FString LayoutHash;

	/** SHA-256 of the stored values written to the generated edit layer. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FString GeneratedHash;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FName NoDataPolicy;

	/** Conformance settings used with the footprint, metres. Zero without a footprint. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	double ConformanceClearanceMeters = 0.0;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	double ConformanceBlendMeters = 0.0;

	/** World Partition runtime grid assigned to the streaming proxies; None is the main grid. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	FName RuntimeGrid;

	/** Vertices whose height was explicitly filled (FillFlagged); zero otherwise. */
	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	int64 FilledVertices = 0;

	UPROPERTY(VisibleAnywhere, Category = "Railway|Terrain")
	int32 GeneratorVersion = 0;

	/** Expected actor transform without scale, relative to RouteToWorld (centimetres). */
	FTransform ExpectedRouteLocalCm() const;

	/** Compares the owning actor placement with the registered route anchor. */
	bool ValidatePlacement(const URailwayGeoSubsystem& Registry, FText& OutError) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};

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

/** How the cross-section of a trackbed is given. */
UENUM(BlueprintType)
enum class ERailwayTrackbedForm : uint8
{
	/** Every point of the upper surface is given. */
	Free,
	/** Loose ballast from a few values: flat or crowned top and a slope on each side. */
	Ballast,
	/** A solid slab from a few values, with sides and underside. */
	Slab
};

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

	/** Not used yet: track has no collision. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "TrackRenderSettings")
	ERailwayTrackCollisionMode CollisionMode = ERailwayTrackCollisionMode::None;

	/** Not used yet: all parts cast shadows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "TrackRenderSettings")
	bool bCastShadows = true;

	/** Not used: sleepers and fasteners are drawn as simple instances. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "TrackRenderSettings")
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

	// Empty references retain the static mesh material.
	UPROPERTY(EditAnywhere, Category = "Fastener")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> MaterialOverrides;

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
	URailwayTrackbedDefinition();

	/** Free: every point by hand. Ballast and Slab: from the few values below. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed")
	ERailwayTrackbedForm Form = ERailwayTrackbedForm::Free;

	/** Width of the top in metres, from the middle of the track to its left edge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(Units="m", ClampMin="0", EditCondition="Form != ERailwayTrackbedForm::Free", EditConditionHides))
	double TopWidthLeftMeters = 0;

	/** Width of the top in metres, from the middle of the track to its right edge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(Units="m", ClampMin="0", EditCondition="Form != ERailwayTrackbedForm::Free", EditConditionHides))
	double TopWidthRightMeters = 0;

	/** Height of the edges of the top above the datum in metres; negative: below it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(Units="m", EditCondition="Form != ERailwayTrackbedForm::Free", EditConditionHides))
	double TopHeightMeters = 0;

	/** How much the middle of the top is higher than its edges, in metres. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(Units="m", ClampMin="0", EditCondition="Form != ERailwayTrackbedForm::Free", EditConditionHides))
	double CrownMeters = 0;

	/** Slope of the left side: metres outwards for one metre down. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(ClampMin="0", EditCondition="Form == ERailwayTrackbedForm::Ballast", EditConditionHides))
	double SideSlopeLeft = 0;

	/** Slope of the right side: metres outwards for one metre down. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(ClampMin="0", EditCondition="Form == ERailwayTrackbedForm::Ballast", EditConditionHides))
	double SideSlopeRight = 0;

	/** Ballast: height of the slopes. Slab: its thickness. Free: height of vertical sides with an underside, 0 for none. In metres. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(Units="m", ClampMin="0"))
	double DepthMeters = 0;

	/** Upper surface from left to right, for the form Free. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trackbed", meta=(EditCondition="Form == ERailwayTrackbedForm::Free", EditConditionHides))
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

	/**
	 * Upper surface from left to right for every form. Region 0 is the top; the slopes of the form Ballast and the sides
	 * of the form Slab use region 1 if there is one. The number of points and their anchors depend only on the form, so two beds of one form can be blended.
	 */
	TArray<FRailwayTrackbedVertex> MakeTopSurface() const;
	/** Height of vertical sides below the outer points, closed by an underside; 0: an open surface. */
	double SideDepthMeters() const { return Form == ERailwayTrackbedForm::Ballast ? 0 : DepthMeters; }

	/** Schema 2 added Form with its values and DepthMeters. */
	virtual int32 GetCurrentSchemaVersion() const override { return 2; }
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};

UENUM()
enum class ERailwayRailGeometryMode : uint8 { ProceduralProfile, CustomStaticMesh };

UENUM()
enum class ERailwaySignedAxis : uint8 { PosX, NegX, PosY, NegY, PosZ, NegZ };

UENUM()
enum class ERailwayRailMeshGaugeAnchor : uint8 { DeriveFromMesh, Explicit };

UENUM()
enum class ERailwayRailMeshRepeat : uint8 { ExactClip, StretchToFit };

UENUM()
enum class ERailwayRailMeshUv : uint8 { Imported, TrackDistance };

UENUM()
enum class ERailwayRailMeshNormals : uint8 { Jacobian, FrameRotation };

USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayRailMeshLodSource
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Conversion")
	TSoftObjectPtr<UStaticMesh> SourceMesh;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	int32 SourceLodIndex = 0;
};

struct FRailwayRailMeshSection
{
	uint32 FirstIndex = 0, IndexCount = 0, SlotIndex = 0;
	friend FArchive& operator<<(FArchive& Ar, FRailwayRailMeshSection& S)
	{
		return Ar << S.FirstIndex << S.IndexCount << S.SlotIndex;
	}
};

struct FRailwayRailMeshLod
{
	TArray<FVector3f> Positions, Normals;
	TArray<FVector4f> TangentsAndSigns;
	TArray<FVector2f> UV0, UV1, UV2;
	TArray<FColor> Colors;
	TArray<uint8> SeamFlags;
	TArray<uint32> Indices;
	TArray<FRailwayRailMeshSection> Sections;
};

USTRUCT()
struct RAILWAYDEFINITIONS_API FRailwayCompiledRailMesh
{
	GENERATED_BODY()

	TArray<FRailwayRailMeshLod> Lods;
	TArray<FName> MaterialSlotNames;
	UPROPERTY()
	TArray<TSoftObjectPtr<UMaterialInterface>> MaterialSlotDefaults;

	double SegmentLength = 0;
	int32 UvSpanTiles = 1;
	TArray<float> SourceSlices;
	FVector3f BoundsMin = FVector3f::ZeroVector, BoundsMax = FVector3f::ZeroVector;

	bool Serialize(FArchive& Ar);
	// Native arrays have no reflected equality. Never elide them as default data.
	bool Identical(const FRailwayCompiledRailMesh* Other, uint32) const { return Other == this; }
};

template<>
struct TStructOpsTypeTraits<FRailwayCompiledRailMesh> : TStructOpsTypeTraitsBase2<FRailwayCompiledRailMesh>
{
	enum { WithSerializer = true, WithCopy = true, WithIdentical = true };
};

/** Converted, repeatable right rail for rendering only. */
UCLASS()
class RAILWAYDEFINITIONS_API URailwayRailMeshDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentFormatVersion = 1;
	static constexpr int32 CurrentConverterVersion = 1;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Conversion")
	TSoftObjectPtr<UStaticMesh> SourceMesh;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	TArray<FRailwayRailMeshLodSource> AdditionalSourceLods;
	UPROPERTY()
	FString SourceRevision;

	UPROPERTY(VisibleAnywhere, Category = "Summary")
	TArray<FString> ConversionReport;
#endif

	UPROPERTY(EditAnywhere, Category = "Conversion")
	int32 SourceLodIndex = 0;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	ERailwaySignedAxis LongitudinalAxis = ERailwaySignedAxis::PosX;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	ERailwaySignedAxis LateralFieldAxis = ERailwaySignedAxis::PosY;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	ERailwaySignedAxis VerticalAxis = ERailwaySignedAxis::PosZ;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	double SourceUnitsToMeters = 0.01;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	double UniformScale = 1;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	FVector2D ReferencePointMeters = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	double DetectReferenceDepthMeters = 0.014;

	UPROPERTY(EditAnywhere, Category = "Conversion", meta = (InlineEditConditionToggle))
	bool bOverrideSegmentStart = false;

	UPROPERTY(EditAnywhere, Category = "Conversion", meta = (EditCondition = "bOverrideSegmentStart"))
	double SegmentStartMeters = 0;

	UPROPERTY(EditAnywhere, Category = "Conversion", meta = (InlineEditConditionToggle))
	bool bOverrideSegmentLength = false;

	UPROPERTY(EditAnywhere, Category = "Conversion", meta = (EditCondition = "bOverrideSegmentLength"))
	double SegmentLengthMeters = 0;

	UPROPERTY(EditAnywhere, Category = "Conversion")
	double SeamToleranceMeters = 1e-5;

	UPROPERTY(EditAnywhere, Category = "Conversion", meta = (Units = "Radians"))
	double SeamNormalToleranceRadians = 0.01745;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	ERailwayRailMeshGaugeAnchor GaugeAnchorMode = ERailwayRailMeshGaugeAnchor::DeriveFromMesh;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double GaugeReferenceSliceFraction = 0.5;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double GaugeFaceLateralMeters = 0;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	ERailwayRailMeshRepeat RepeatMode = ERailwayRailMeshRepeat::ExactClip;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double SegmentPhaseOffsetMeters = 0;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double MaxSegmentStretchRatio = 0.05;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	ERailwayRailMeshUv UvMode = ERailwayRailMeshUv::Imported;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double TrackDistanceTileLengthMeters = 1;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	ERailwayRailMeshNormals NormalMode = ERailwayRailMeshNormals::Jacobian;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double MinLongitudinalStretchRatio = 0.5;

	UPROPERTY(EditAnywhere, Category = "Deformation")
	double MaxLongitudinalStretchRatio = 1.5;

	UPROPERTY(EditAnywhere, Category = "DataProvenance")
	FRailwayDataProvenance Provenance;

	UPROPERTY()
	FRailwayCompiledRailMesh Compiled;

	UPROPERTY(VisibleAnywhere, Category = "Summary")
	int32 CompiledFormatVersion = 0;

	UPROPERTY(VisibleAnywhere, Category = "Summary")
	int32 ConverterVersion = 0;

	UPROPERTY(VisibleAnywhere, Category = "Summary")
	FString SourceContentHash;

	UPROPERTY(VisibleAnywhere, Category = "Summary")
	FString CompiledDataHash;

	UPROPERTY(VisibleAnywhere, Category = "Summary")
	TArray<FString> ConversionSummary;

	void UpdateSummary();
#if WITH_EDITOR
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
#endif

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;
};
UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTrackVisualDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	URailwayTrackVisualDefinition();

	/** Gauge for which this construction is made, in metres. 0: not stated. It never changes a track. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AssetRegistrySearchable, Category = "TrackVisual", meta=(Units="m", ClampMin="0"))
	double NominalGaugeMeters = 0;

	/** Largest difference between the gauge above and the gauge of a track, in metres. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual", meta=(Units="m", ClampMin="0"))
	double GaugeToleranceMeters = 0.02;

	/** False only if a gauge is stated and does not match. */
	bool AcceptsGauge(double GaugeMeters) const { return NominalGaugeMeters == 0 || FMath::Abs(GaugeMeters - NominalGaugeMeters) <= GaugeToleranceMeters + 1e-9; }

	/** Schema 2 added the gauge. */
	virtual int32 GetCurrentSchemaVersion() const override { return 2; }
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;

	UPROPERTY(EditAnywhere, Category = "TrackVisual")
	ERailwayRailGeometryMode RailGeometryMode = ERailwayRailGeometryMode::ProceduralProfile;

	UPROPERTY(EditAnywhere, Category = "TrackVisual")
	TSoftObjectPtr<URailwayRailMeshDefinition> RailMesh;

	UPROPERTY(EditAnywhere, Category = "TrackVisual")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> RailMeshMaterials;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TSoftObjectPtr<URailwayRailProfileDefinition> RailProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TrackVisual")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> RailMaterials;

	UPROPERTY(EditAnywhere, Category = "TrackVisual", meta=(Units="m"))
	double RailTileAlongMeters = 1;

	UPROPERTY(EditAnywhere, Category = "TrackVisual", meta=(Units="m"))
	double RailTileAcrossMeters = 1;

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

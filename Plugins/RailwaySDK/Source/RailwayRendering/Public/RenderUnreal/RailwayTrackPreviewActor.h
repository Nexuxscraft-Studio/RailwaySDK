#pragma once

#include "GameFramework/Actor.h"
#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "TrackUnreal/RailwayTrackData.h"
#include "RailwayTrackPreviewActor.generated.h"

class URailwayTrackVisualDefinition;

UENUM()
enum class ERailwayPreviewSource : uint8 { Preset, Inline };

UENUM()
enum class ERailwayPreviewPreset : uint8 { Straight100m, Curve1km, SynthR60, GradeAndCant, GaugeVariants, Straight10km, Straight50km, Straight100km };

UENUM()
enum class ERailwaySyntheticGauge : uint8
{
	Narrow UMETA(DisplayName="750 mm"),
	Metre UMETA(DisplayName="1000 mm"),
	Standard UMETA(DisplayName="1435 mm"),
	Broad UMETA(DisplayName="1668 mm")
};

UENUM()
enum class ERailwaySurfaceDebug : uint8 { Off, UV, Regions };

UCLASS(ClassGroup=Railway, hidecategories=(Rendering, Physics, Collision, Input, LOD, Cooking))
class RAILWAYRENDERING_API ARailwayTrackPreviewActor : public AActor
{
	GENERATED_BODY()
public:
	ARailwayTrackPreviewActor();
	UPROPERTY(VisibleAnywhere, Category="Railway") TObjectPtr<URailwayTrackRenderComponent> Render;
	UPROPERTY(EditAnywhere, Category="Railway|Alignment") ERailwayPreviewSource Source = ERailwayPreviewSource::Preset;
	UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="Source == ERailwayPreviewSource::Preset"))
	ERailwayPreviewPreset Preset = ERailwayPreviewPreset::SynthR60;
	UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="Preset == ERailwayPreviewPreset::GaugeVariants && Source == ERailwayPreviewSource::Preset"))
	ERailwaySyntheticGauge GaugeVariant = ERailwaySyntheticGauge::Metre;
	UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="Source == ERailwayPreviewSource::Inline"))
	FRailwayAlignmentData Alignment;
	UPROPERTY(EditAnywhere, Category="Railway|Alignment") bool bOverrideGauge = false;
	UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="bOverrideGauge"))
	double GaugeMeters = 1.0;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") FRailwayPreviewSampling Sampling;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowRails = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowTrackbed = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowSleepers = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowFasteners = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bUseHISM = false;
	// Zero uses the spacing from the visual definition.
	UPROPERTY(EditAnywhere, Category="Railway|Visual", meta=(ClampMin="0")) double SleeperSpacingOverrideMeters = 0;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming") bool bAsyncGeneration = false;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming") bool bStreaming = false;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming", meta=(ClampMin="0")) double LoadDistanceMeters = 2000;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming", meta=(ClampMin="0")) double UnloadDistanceMeters = 2500;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming", meta=(ClampMin="0.1")) double GameThreadBudgetMs = 2;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming", meta=(ClampMin="1", ClampMax="64")) int32 MaxConcurrentJobs = 4;
	// Follow the player/editor viewport unless a fixed station is selected.
	UPROPERTY(EditAnywhere, Category="Railway|Streaming") bool bUseViewStation = false;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming", meta=(ClampMin="0")) double ViewStationMeters = 0;
	UPROPERTY(EditAnywhere, Category="Railway|Streaming") FVector2D UpdateRangeMeters = FVector2D(20, 40);
	UFUNCTION(CallInEditor, Category="Railway") void InvalidatePreviewRange();
	UPROPERTY(VisibleAnywhere, Transient, DuplicateTransient, NonTransactional, Category="Railway|Status") FString StreamingStatus;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawDebugGeometry = true;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDebugOnlyWhenSelected = true;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawRailMeshSegmentBoundaries = false;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawRailMeshCutPlanes = false;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawRailMeshSourceFrame = false;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawRailMeshStretchWarnings = false;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawGaugeAnchors = false;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawChunkBoundaries = false;
	UPROPERTY(EditAnywhere, Category="Railway|Debug", meta=(ClampMin="-1", ClampMax="7"))
	int32 DebugForcedLod = -1; // -1 selects screen-size switching
	UPROPERTY(EditAnywhere, Category="Railway|Debug")
	ERailwaySurfaceDebug SurfaceDebug = ERailwaySurfaceDebug::Off;
	UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bAutoRegenerate = true;
	UPROPERTY(VisibleAnywhere, Transient, DuplicateTransient, NonTransactional, Category="Railway|Status") FString Status;
	UFUNCTION(CallInEditor, Category="Railway") void Regenerate();
	UFUNCTION(CallInEditor, Category="Railway") void CopyPresetToInline();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
	virtual void PostEditUndo() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& Event) override;
#endif
private:
	FVector ViewLocation() const;
	TArray<TSharedPtr<struct FStreamableHandle>> Preloads;
	TSet<FSoftObjectPath> RequestedPaths;
	bool QueueVisualDependencies();
	void CancelPreloads();
	void BuildPreview();
#if !UE_BUILD_SHIPPING
	void ApplyDebugMaterials();
	uint64 DebugRevision = 0;
	bool bHasVisual = false;
#endif
	FRailwayAlignmentData Inputs() const;
	FRailwayAlignmentData LastInputs;
#if !UE_BUILD_SHIPPING
	Railway::Rendering::FRailMeshRepeatPlan DebugPlan;
	double DebugCrown = 0;
#endif
	bool bPending = true; // Also schedules initial build after load and duplication.
	bool bInteractive = false;
	bool bInvalidTransform = false;
	double LastBuildTime = 0;
};

#pragma once

#include "Components/SceneComponent.h"
#include "TrackUnreal/RailwayTrackData.h"
#include "RenderGeometry/Extrusion.h"
#include <memory>
#include <utility>
#include "RailwayTrackRenderComponent.generated.h"

UENUM()
enum class ERailwayRenderState : uint8 { Empty, Building, Ready, Error };

UENUM()
enum class ERailwayRebuildMode : uint8 { Immediate };

// Single preview LOD until the visual definitions land.
USTRUCT()
struct RAILWAYRENDERING_API FRailwayPreviewSampling
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Sampling", meta=(Units="Meters"))
	double ChordError = 0.001;
	UPROPERTY(EditAnywhere, Category="Sampling", meta=(Units="Degrees"))
	double FrameAngle = 1;
	UPROPERTY(EditAnywhere, Category="Sampling", meta=(Units="Meters"))
	double MaxSpacing = 8;
	UPROPERTY(EditAnywhere, Category="Sampling", meta=(Units="Meters"))
	double MinSpacing = 0.05;
	UPROPERTY(EditAnywhere, Category="Sampling")
	int32 MaxDepth = 20;

	bool operator==(const FRailwayPreviewSampling&) const = default;
};

UCLASS(ClassGroup=Railway, meta=(BlueprintSpawnableComponent))
class RAILWAYRENDERING_API URailwayTrackRenderComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	URailwayTrackRenderComponent();
	void SetAlignment(std::shared_ptr<const Railway::Track::FTrackAlignment> Alignment, const FRailwayAlignmentData* SourceData);
	void SetInputError(const FString& Message);
	void RequestRebuild(ERailwayRebuildMode Mode, const Railway::Rendering::FCompiledTrackVisual* Compiled = nullptr,
		const Railway::Rendering::FRenderReport* Diagnostics = nullptr,
		const struct FRailwayResolvedVisualAssets* Assets = nullptr);
	ERailwayRenderState GetState() const { return RenderState; }
	const Railway::Rendering::FRenderReport& GetLastReport() const { return Report; }
	const FString& GetLastError() const { return LastError; }
	uint64 GetGenerationId() const { return GenerationId; }
	std::shared_ptr<const Railway::Track::FTrackAlignment> GetAlignment() const { return Input; }
	TConstArrayView<Railway::Rendering::FChunkRange> GetChunks() const { return Chunks; }
#if !UE_BUILD_SHIPPING
	bool bCollectSamplerCuts = false;
	std::vector<Railway::Track::FStation> SamplerCuts;
#endif
	int32 FindChunkForComponent(const UPrimitiveComponent* Component) const;

	UPROPERTY(EditAnywhere, Category="Railway|Rendering")
	FRailwayPreviewSampling SettingsOverride;
	UPROPERTY(EditAnywhere, Category="Railway|Rendering")
	bool bUseSettingsOverride = false;
	UPROPERTY(EditAnywhere, Category="Railway|Rendering")
	bool bShowRails = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowTrackbed = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowSleepers = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bShowFasteners = true;
	UPROPERTY(EditAnywhere, Category="Railway|Visual") bool bUseHISM = false;
	// Zero uses the spacing from the visual definition.
	UPROPERTY(EditAnywhere, Category="Railway|Visual", meta=(ClampMin="0")) double SleeperSpacingOverrideMeters = 0;

#if WITH_EDITOR
	void WatchDefinitions(class URailwayTrackVisualDefinition* Definition);
	bool ConsumeDefinitionChange() { return std::exchange(bDefinitionChanged, false); }
#endif
private:
#if WITH_EDITOR
	TSet<TWeakObjectPtr<UObject>> Watched;
	bool bDefinitionChanged = false;
	FDelegateHandle PropertyHandle, TransactionHandle;
#endif
	void Reconcile(bool bClear);
	void Fail(const FString& Message);
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

	UPROPERTY(Transient, DuplicateTransient, NonTransactional, TextExportTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> ChunkMeshComponents;
	UPROPERTY(Transient, DuplicateTransient, NonTransactional, TextExportTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> InstanceComponents;
	TArray<int32> InstanceChunkIndices;
	std::shared_ptr<const Railway::Track::FTrackAlignment> Input;
	TOptional<FRailwayAlignmentData> Source;
	TArray<Railway::Rendering::FChunkRange> Chunks;
	Railway::Rendering::FRenderReport Report;
	FRailwayPreviewSampling BuiltSettings;
	FString LastError;
	bool bBuiltWithVisual = false;
	uint64 GenerationId = 0;
	ERailwayRenderState RenderState = ERailwayRenderState::Empty;
};

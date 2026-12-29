#pragma once

#include "Components/SceneComponent.h"
#include "TrackUnreal/RailwayTrackData.h"
#include "RenderGeometry/Constructions.h"
#include "RailwayVisualCompiler.h"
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

struct FRailwayStationRange
{
	double S0Meters = 0, S1Meters = 0;
};
enum class ERailwayStaleChunkPolicy : uint8 { KeepVisible, Hide };
struct FRailwayPreviewOptions
{
	FRailwayStationRange StationWindow;
	int32 Lod = 1;
	UMaterialInterface* MaterialOverride = nullptr;
	ERailwayStaleChunkPolicy StaleChunkPolicy = ERailwayStaleChunkPolicy::KeepVisible;
	int32 MaxChunksPerFrame = 2;
};

/** From StartMeters to the next one or to the end of the track. */
struct FRailwayTrackConstruction
{
	/** For messages. If a construction with a name cannot be shown, its part of the track gets simple rails. */
	FString Name;
	double StartMeters = 0;
	/** Length of the ballast transition from the construction before. */
	double BlendMeters = 0;
	/** Null: simple rails. */
	Railway::Rendering::FCompiledTrackVisualPtr Visual;
	FRailwayResolvedVisualAssets Assets;
};

UCLASS(ClassGroup=Railway, meta=(BlueprintSpawnableComponent))
class RAILWAYRENDERING_API URailwayTrackRenderComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	URailwayTrackRenderComponent();
	bool bAsyncGeneration = false, bStreaming = false;
	double LoadDistanceMeters = 2000, UnloadDistanceMeters = 2500, GameThreadBudgetMs = 2;
	int32 MaxConcurrentJobs = 4;
	FVector StreamingViewLocation = FVector::ZeroVector;
	uint64 MeshRevision = 0;
	void PumpStreaming(FVector WorldViewLocation);
#if WITH_EDITOR
	double PeakPumpMs = 0;
#endif
	int32 GetActiveChunkCount() const;
	int32 GetRunningJobCount() const;
	bool IsChunkActive(int32 Index) const;
	bool IsChunkPending(int32 Index) const;
	void InvalidateStationRange(double S0Meters, double S1Meters);
	void SetPreviewOverride(std::shared_ptr<const Railway::Track::FTrackAlignment> Temporary, const FRailwayPreviewOptions& Options);
	void CancelPreview();
	void CommitPreview();
	void SetHighlightRanges(TConstArrayView<FRailwayStationRange> Ranges);
	void SetAlignment(std::shared_ptr<const Railway::Track::FTrackAlignment> Alignment, const FRailwayAlignmentData* SourceData);
	void SetInputError(const FString& Message);
	void RequestRebuild(ERailwayRebuildMode Mode, const Railway::Rendering::FCompiledTrackVisual* Compiled = nullptr,
		const Railway::Rendering::FRenderReport* Diagnostics = nullptr,
		const struct FRailwayResolvedVisualAssets* Assets = nullptr);
	/** Several constructions along one track, the first one from 0. Around: this track first, then those connected to it. */
	void RequestRebuild(TArray<FRailwayTrackConstruction>&& Constructions, Railway::Rendering::FTrackSurroundings Around = {},
		const Railway::Rendering::FRenderReport* Diagnostics = nullptr);
	/** Names of the constructions that are replaced by simple rails, because they cannot be built on this track. */
	const TArray<FString>& GetRejected() const { return Rejected; }
	/** Chunks whose rails and trackbed, or only sleepers and fasteners, were built since the last request. */
	int32 GetRebuiltMeshCount() const;
	int32 GetRebuiltInstanceCount() const;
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
	void WatchDefinitions(TConstArrayView<class URailwayTrackVisualDefinition*> Definitions);
	void WatchDefinitions(class URailwayTrackVisualDefinition* Definition) { WatchDefinitions(MakeConstArrayView(&Definition, Definition ? 1 : 0)); }
	bool ConsumeDefinitionChange() { return std::exchange(bDefinitionChanged, false); }
#endif
private:
#if WITH_EDITOR
	TSet<TWeakObjectPtr<UObject>> Watched;
	bool bDefinitionChanged = false;
	FDelegateHandle PropertyHandle, TransactionHandle;
#endif
	std::shared_ptr<struct FRailwayStreamState> Stream;
	UPROPERTY(Transient, DuplicateTransient, NonTransactional)
	TArray<FRailwayResolvedVisualAssets> ResolvedAssets; // for each construction that is shown
	UPROPERTY(Transient, DuplicateTransient, NonTransactional)
	TArray<FRailwayResolvedVisualAssets> GivenAssets; // for each construction that was requested
	TArray<FString> Rejected;
	UPROPERTY(Transient, DuplicateTransient, NonTransactional)
	TObjectPtr<UMaterialInterface> PreviewMaterial;
	UPROPERTY(Transient, DuplicateTransient, NonTransactional, TextExportTransient)
	TObjectPtr<UMaterialInterface> HighlightMaterial;
	void ReleaseChunk(int32 Index);
	void ReleaseInstances(int32 Index);
	void FinalizeChunk(struct FRailwayChunkJob& Job, UStaticMesh* Prepared);
	void RefreshPreview();
	void Rebuild(const Railway::Rendering::FRenderReport* Diagnostics);
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	void Reconcile(bool bClear);
	void Fail(const FString& Message);
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

	UPROPERTY(Transient, DuplicateTransient, NonTransactional, TextExportTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> ChunkMeshComponents;
	UPROPERTY(Transient, DuplicateTransient, NonTransactional, TextExportTransient)
	TArray<TObjectPtr<UStaticMeshComponent>> InstanceComponents;
	TArray<int32> InstanceChunkIndices, InstancePolicies;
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

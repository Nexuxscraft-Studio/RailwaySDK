#pragma once

#include "GameFramework/Actor.h"
#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "RailwayTrackActor.generated.h"

class URailwayTrackGeometryDefinition;
class URailwayTrackVisualDefinition;

/**
 * Shows one track of a geometry asset. It stores no geometry: everything is made again from the asset, in the editor and in
 * the game. The editor attaches it to the anchor of the route.
 */
UCLASS(ClassGroup = Railway, NotPlaceable, hidecategories = (Rendering, Physics, Collision, Input, LOD, Cooking, HLOD))
class RAILWAYRENDERING_API ARailwayTrackActor : public AActor
{
	GENERATED_BODY()

public:
	ARailwayTrackActor();

	UPROPERTY(VisibleAnywhere, Category = "Railway")
	TObjectPtr<URailwayTrackRenderComponent> Render;

	UPROPERTY(VisibleAnywhere, Category = "Railway")
	TSoftObjectPtr<URailwayTrackGeometryDefinition> Geometry;

	/** Persistent ID of the track in the asset. */
	UPROPERTY(VisibleAnywhere, Category = "Railway")
	FName TrackId;

	/** Why nothing is shown; empty if all is well. */
	const FString& GetProblem() const { return Problem; }
	/** The next tick reads the asset again. */
	void Invalidate() { BuiltRevision = 0; Unavailable.Reset(); }
	/** Reads the asset now if it changed. */
	void Update();
	/** One step of showing the track, once per frame. The editor calls it too, because a level without real-time viewport does not tick. */
	void Advance();
	/** Viewport in which the user works; views from above do not report their place to the level. */
	TOptional<FVector> EditorView;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
	virtual bool CanChangeIsSpatiallyLoadedFlag() const override { return false; }
	virtual void PostEditUndo() override;
#endif

private:
	FVector ViewLocation() const;
	bool IsLoading();
	/** The next build compiles all constructions again. */
	void Forget();
	void Build(const URailwayTrackGeometryDefinition& Asset);

	/** A construction of this track, compiled for its gauge. */
	struct FLook
	{
		TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;
		Railway::Rendering::FCompiledTrackVisualPtr Compiled; // null: missing or not fitting
		Railway::Rendering::FRenderReport Report;
	};
	/** What the meshes were built from. */
	struct FShown
	{
		std::shared_ptr<const struct FRailwayAssetTrack> Track;
		TArray<std::shared_ptr<const Railway::Rendering::FJoinedTrack>> Around;
		Railway::Rendering::FJointFit Fit;
	};

	FString Problem;
	FShown Shown;
	TArray<FLook> Looks;
	UPROPERTY(Transient, DuplicateTransient, NonTransactional)
	TArray<FRailwayResolvedVisualAssets> LookAssets; // for each of Looks
	TSharedPtr<class FRailwayAssetTracks> Tracks; // shared by all actors of the asset
	uint32 BuiltRevision = 0;
	uint64 LastFrame = 0;
	FVector LastView = FVector(UE_MAX_FLT); // relative to the track
	FSoftObjectPath Unavailable; // could not be loaded; tried again after Invalidate, or when something else loads it
	bool bScaleValid = true;
	TWeakObjectPtr<const URailwayTrackGeometryDefinition> BuiltAsset;
	TArray<TSharedPtr<struct FStreamableHandle>> Loads;
	TSet<FSoftObjectPath> Requested;
};

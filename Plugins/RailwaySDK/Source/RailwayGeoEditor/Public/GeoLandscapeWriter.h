#pragma once
#include "CoreMinimal.h"

class ALandscape;
class UMaterialInterface;
class UWorld;

/**
 * Internal access to engine Landscape editing (EDITOR_INTEGRATION §5 rules 1-3).
 * The UE 5.9 implementation uses the experimental ULandscapeEditorSubsystem, whose script
 * errors are silent from C++. Every call therefore pre-validates the documented error
 * conditions and returns false with a reason; callers read written layers back.
 * Editor world, game thread only.
 */
class RAILWAYGEOEDITOR_API IRailwayLandscapeWriter
{
public:
	virtual ~IRailwayLandscapeWriter() = default;
	static IRailwayLandscapeWriter& Get();

	virtual ALandscape* Create(UWorld& World, const FVector& CentreCm, const FRotator& Rotation, const FVector& Scale,
		FIntPoint ComponentCount, int32 SectionsPerComponent, int32 QuadsPerSection, UMaterialInterface* Material,
		int32 WorldPartitionGridSize, FString& OutError) = 0;
	virtual bool Delete(ALandscape& Landscape, FString& OutError) = 0;
	virtual FIntPoint Resolution(ALandscape& Landscape) = 0;
	/** True when every component of the landscape is loaded (World Partition residency). */
	virtual bool IsFullyLoaded(ALandscape& Landscape) = 0;
	virtual TArray<FName> LayerNames(const ALandscape& Landscape) = 0;
	/** Renames layer 0 and appends missing layers so that the order equals Names. */
	virtual bool EnsureLayers(ALandscape& Landscape, const TArray<FName>& Names, FString& OutError) = 0;
	virtual bool SetLocked(ALandscape& Landscape, FName Layer, bool bLocked, FString& OutError) = 0;
	virtual bool IsLocked(const ALandscape& Landscape, FName Layer) = 0;
	/**
	 * Landscapes with the same non-zero key share LOD selection and border fixup, also across streaming
	 * proxies (engine LODGroupKey). All members need equal component resolution, scale and rotation.
	 */
	virtual bool SetSeamGroup(ALandscape& Landscape, uint32 Key, FString& OutError) = 0;
	virtual uint32 SeamGroup(ALandscape& Landscape) = 0;
	/** Merges all edit layers now, so that textures and collision are final before saving. */
	virtual void FinishLayers(ALandscape& Landscape) = 0;
	/** World-space centimetres, row-major, vertex 0,0 at the landscape min corner. */
	virtual bool Write(ALandscape& Landscape, FName Layer, const TArray<double>& HeightsCm, FString& OutError) = 0;
	/** Layer NAME_None reads the merged result, which needs a rendering editor. */
	virtual bool Read(ALandscape& Landscape, FName Layer, TArray<double>& OutHeightsCm, FString& OutError) = 0;
};

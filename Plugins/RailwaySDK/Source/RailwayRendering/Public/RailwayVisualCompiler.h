#pragma once

#include "RailwayVisualDefinitions.h"
#include "RenderGeometry/Extrusion.h"
#include "RailwayVisualCompiler.generated.h"

USTRUCT()
struct RAILWAYRENDERING_API FRailwayResolvedVisualAssets
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	// Rail regions, trackbed regions, then sleeper override. Null slots use the mesh default.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> Materials;

	UPROPERTY(Transient)
	int32 SleeperMaterialIndex = INDEX_NONE;

	UPROPERTY(Transient)
	TArray<float> LodScreenSizes;

	// Asset slot -> mesh material slot -> index into Materials.
	TMap<uint32, TMap<int32, int32>> FastenerOverrides;
};

RAILWAYRENDERING_API Railway::Rendering::FRailProfileDesc DescribeRailProfile(const URailwayRailProfileDefinition& Profile);
RAILWAYRENDERING_API Railway::Rendering::FTrackbedSectionDesc DescribeTrackbed(const URailwayTrackbedDefinition& Bed);

// Width errors retain the snapshot for diagnostics. Always check OutReport.HasErrors().
// Game thread only. Retain OutAssets in a reflected property while using the snapshot.
RAILWAYRENDERING_API Railway::Rendering::FCompiledTrackVisualPtr CompileTrackVisual(
	const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	Railway::Rendering::FRenderReport& OutReport, FRailwayResolvedVisualAssets& OutAssets);

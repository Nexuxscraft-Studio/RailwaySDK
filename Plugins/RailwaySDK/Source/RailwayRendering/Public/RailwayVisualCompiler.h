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

// Does a visual fit a gauge? OutRailCentres is the distance of its rail centres at this gauge, the reference width for cant.
// With 0 in Gauge.CantReferenceWidth only the gauge counts, as when laid track is shown. A width is compared with OutRailCentres as well, as in the preview actor.
RAILWAYRENDERING_API bool FitsTrackVisual(const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	double& OutRailCentres, Railway::Rendering::FRenderReport& OutReport);

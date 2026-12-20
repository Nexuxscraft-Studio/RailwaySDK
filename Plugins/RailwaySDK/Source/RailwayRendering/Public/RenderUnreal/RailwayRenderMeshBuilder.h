#pragma once

#include "CoreMinimal.h"

struct FMeshDescription;
struct FRailwayTrackRenderSettings;
class UMaterialInterface;

namespace Railway::Rendering
{
struct FRenderMeshBuffers;
namespace Unreal
{
// Request PositionScale=100 from the core so the local positions are already in cm (MATHEMATICS §7).
RAILWAYRENDERING_API bool ToMeshDescription(const FRenderMeshBuffers& In, FMeshDescription& Out, TArray<FText>& OutErrors);
RAILWAYRENDERING_API UStaticMesh* BuildTransientStaticMesh(UObject* Outer, TConstArrayView<const FMeshDescription*> Lods,
	TConstArrayView<UMaterialInterface*> Materials, const FRailwayTrackRenderSettings& Settings, TArray<FText>& OutErrors);
}
}

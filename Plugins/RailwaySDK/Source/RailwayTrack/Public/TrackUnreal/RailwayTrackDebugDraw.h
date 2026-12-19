#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING
class UWorld;

namespace Railway::Track
{
class FTrackAlignment;
struct FTrackVec3;

namespace Unreal
{
// Game thread only. Query is route-local in metres. Lifetime in seconds, zero for one frame.
// Returns the number of submitted debug lines. See Railway.Track.Debug.* for layer controls.
RAILWAYTRACK_API int32 DrawTrackDebug(UWorld* World, const FTrackAlignment& Alignment,
	const FTransform& RouteToWorld, const FTrackVec3* Query = nullptr, float Lifetime = 0.f);
}
}
#endif

#pragma once

#include "TrackUnreal/RailwayTrackData.h"
#include "TrackCore/TrackAlignmentBuilder.h"

namespace Railway::Track::Unreal
{
RAILWAYTRACK_API FTrackElementId ToElementId(const FGuid& Guid);
RAILWAYTRACK_API FGuid ToGuid(FTrackElementId Id);
// Replaces errors on each call. Out is unchanged on failure. No soft assets are loaded.
RAILWAYTRACK_API bool ToDesc(const FRailwayAlignmentData& In, FTrackAlignmentDesc& Out, TArray<FText>& OutErrors);
// The inverse: replaces geometry, gauge and pivot of InOut. ID, Track, Rule and SchemaVersion stay. Values are copied bit by bit.
RAILWAYTRACK_API void FromDesc(const FTrackAlignmentDesc& In, FRailwayAlignmentData& InOut);

// Validate a host transform before use. Inputs must be finite and the route transform rigid.
RAILWAYTRACK_API bool IsValidRouteToWorld(const FTransform& T);
RAILWAYTRACK_API FVector ToUnrealPosition(const FTrackVec3& P, const FTransform& RouteToWorld = FTransform::Identity);
RAILWAYTRACK_API FVector ToUnrealDirection(const FTrackVec3& V, const FTransform& RouteToWorld = FTransform::Identity);
RAILWAYTRACK_API FQuat ToUnrealRotation(const FTrackBasis& B, const FTransform& RouteToWorld = FTransform::Identity);
RAILWAYTRACK_API FTransform ToUnrealTransform(const FTrackFrame& F, const FTransform& RouteToWorld = FTransform::Identity);
RAILWAYTRACK_API FTrackVec3 FromUnrealPosition(const FVector& Pcm, const FTransform& RouteToWorld = FTransform::Identity);
}

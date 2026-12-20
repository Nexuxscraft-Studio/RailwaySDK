#pragma once

#include "Stats/Stats.h"

DECLARE_STATS_GROUP(TEXT("RailwayRendering"), STATGROUP_RailwayRendering, STATCAT_Advanced);
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Active"), STAT_RRActive, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Pending"), STAT_RRPending, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Running"), STAT_RRRunning, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Cancelled"), STAT_RRCancelled, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Stale"), STAT_RRStale, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Vertices"), STAT_RRVertices, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Triangles"), STAT_RRTriangles, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Instances"), STAT_RRInstances, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("EstimatedBytes"), STAT_RREstimatedBytes, STATGROUP_RailwayRendering, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Regenerated"), STAT_RRRegenerated, STATGROUP_RailwayRendering, );
DECLARE_FLOAT_COUNTER_STAT_EXTERN(TEXT("WorkerMs"), STAT_RRWorkerMs, STATGROUP_RailwayRendering, );
DECLARE_FLOAT_COUNTER_STAT_EXTERN(TEXT("QueueMs"), STAT_RRQueueMs, STATGROUP_RailwayRendering, );
DECLARE_FLOAT_COUNTER_STAT_EXTERN(TEXT("GameMs"), STAT_RRGameMs, STATGROUP_RailwayRendering, );
DECLARE_CYCLE_STAT_EXTERN(TEXT("Registration"), STAT_RRRegistration, STATGROUP_RailwayRendering, );
DECLARE_CYCLE_STAT_EXTERN(TEXT("MeshDescription"), STAT_RRMeshDescription, STATGROUP_RailwayRendering, );
DECLARE_CYCLE_STAT_EXTERN(TEXT("StaticMesh"), STAT_RRStaticMesh, STATGROUP_RailwayRendering, );


#include "RenderUnreal/RailwayRenderingModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogRailwayRendering);
IMPLEMENT_MODULE(FDefaultModuleImpl, RailwayRendering)
#include "RenderUnreal/RailwayStreamingStats.h"

DEFINE_STAT(STAT_RRActive);
DEFINE_STAT(STAT_RRPending);
DEFINE_STAT(STAT_RRRunning);
DEFINE_STAT(STAT_RRCancelled);
DEFINE_STAT(STAT_RRStale);
DEFINE_STAT(STAT_RRVertices);
DEFINE_STAT(STAT_RRTriangles);
DEFINE_STAT(STAT_RRInstances);
DEFINE_STAT(STAT_RREstimatedBytes);
DEFINE_STAT(STAT_RRRegenerated);
DEFINE_STAT(STAT_RRWorkerMs);
DEFINE_STAT(STAT_RRQueueMs);
DEFINE_STAT(STAT_RRGameMs);
DEFINE_STAT(STAT_RRRegistration);
DEFINE_STAT(STAT_RRMeshDescription);
DEFINE_STAT(STAT_RRStaticMesh);

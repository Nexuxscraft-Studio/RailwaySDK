#include "TrackUnreal/RailwayTrack.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogRailwayTrack);

class FRailwayTrackModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		UE_LOG(LogRailwayTrack, Log, TEXT("RailwayTrack runtime loaded"));
	}
};

IMPLEMENT_MODULE(FRailwayTrackModule, RailwayTrack)

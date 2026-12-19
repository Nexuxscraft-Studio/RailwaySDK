#include "RailwayLogging.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogRailwayCore);
DEFINE_LOG_CATEGORY(LogRailwaySimulation);

class FRailwayCoreModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOG(LogRailwayCore, Log, TEXT("RailwayCore runtime loaded"));
	}
};

IMPLEMENT_MODULE(FRailwayCoreModule, RailwayCore)

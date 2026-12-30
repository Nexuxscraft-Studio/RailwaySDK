#include "TurnoutUnreal/RailwayTurnouts.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogRailwayTurnouts);

class FRailwayTurnoutsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		UE_LOG(LogRailwayTurnouts, Log, TEXT("RailwayTurnouts runtime loaded"));
	}
};

IMPLEMENT_MODULE(FRailwayTurnoutsModule, RailwayTurnouts)

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"
#include "Misc/Paths.h"
class FOverlayProbeModule : public IModuleInterface
{
	virtual void StartupModule() override { AddShaderSourceDirectoryMapping(TEXT("/Probe"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Shaders"))); }
};
IMPLEMENT_PRIMARY_GAME_MODULE(FOverlayProbeModule, OverlayProbe, "OverlayProbe");

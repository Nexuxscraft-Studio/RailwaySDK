using UnrealBuildTool;

public class RailwayTrack : ModuleRules
{
	public RailwayTrack(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayCore", "RailwayDefinitions" });
	}
}

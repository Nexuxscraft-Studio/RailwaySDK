using UnrealBuildTool;

public class RailwayDefinitions : ModuleRules
{
	public RailwayDefinitions(ReadOnlyTargetRules Target) : base(Target)
	{
		FPSemantics = FPSemanticsMode.Precise;
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayCore" });
	}
}

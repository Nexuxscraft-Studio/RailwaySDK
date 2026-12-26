using UnrealBuildTool;

public class RailwayTrack : ModuleRules
{
	public RailwayTrack(ReadOnlyTargetRules Target) : base(Target)
	{
		// Preserve finite checks and projection tolerances in Shipping as well as Editor.
		FPSemantics = FPSemanticsMode.Precise;
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayDefinitions" });
		PrivateDependencyModuleNames.AddRange(new[] { "RailwayCore" });
	}
}

using UnrealBuildTool;

public class RailwayTurnouts : ModuleRules
{
	public RailwayTurnouts(ReadOnlyTargetRules Target) : base(Target)
	{
		// Same rule as RailwayTrack: finite checks and tolerances must hold in Shipping as well as in the Editor.
		FPSemantics = FPSemanticsMode.Precise;
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayDefinitions", "RailwayTrack" });
	}
}

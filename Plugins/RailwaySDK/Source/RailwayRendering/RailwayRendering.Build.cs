using UnrealBuildTool;

public class RailwayRendering : ModuleRules
{
	public RailwayRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		FPSemantics = FPSemanticsMode.Precise;
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayTrack", "RailwayDefinitions" });
		PrivateDependencyModuleNames.AddRange(new[] { "RailwayCore", "MeshDescription", "StaticMeshDescription", "RenderCore" });
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd"); // Editor automation only.
		}
	}
}

using UnrealBuildTool;

public class RailwayGeoImport : ModuleRules
{
    public RailwayGeoImport(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayDefinitions", "RailwayGeo" });
    }
}

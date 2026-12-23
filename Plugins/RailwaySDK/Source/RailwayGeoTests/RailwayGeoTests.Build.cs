using UnrealBuildTool;

public class RailwayGeoTests : ModuleRules
{
    public RailwayGeoTests(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayDefinitions", "RailwayCore", "RailwayGeo", "RailwayGeoEditor", "RailwayGeoImport", "Projects", "RailwayTrack", "RailwayRendering", "UnrealEd", "LevelEditor", "Landscape", "Json", "Slate", "SlateCore", "ImageCore" });
    }
}

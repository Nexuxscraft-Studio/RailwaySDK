using UnrealBuildTool;

public class RailwayGeoEditor : ModuleRules
{
    public RailwayGeoEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RailwayDefinitions", "RailwayGeo", "RailwayGeoImport", "UnrealEd", "DataValidation", "AssetRegistry",
            "DeveloperSettings", "Slate", "SlateCore", "PropertyEditor", "DesktopPlatform", "RenderCore", "RHI", "ToolMenus", "InputCore", "Landscape", "LandscapeEditor", "Json", "LevelEditor" });
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "RailwayDefinitions", "RailwayGeo", "RailwayGeoImport" });
    }
}

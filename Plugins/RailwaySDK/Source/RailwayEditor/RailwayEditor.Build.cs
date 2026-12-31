using UnrealBuildTool;

// Workspace for route development. No runtime module depends on it and it never depends on RailwayMap or Cesium.
public class RailwayEditor : ModuleRules
{
	public RailwayEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		FPSemantics = FPSemanticsMode.Precise; // same track mathematics as in RailwayTrack
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "EditorSubsystem", "Slate", "SlateCore", "RailwayTrack" });
		PrivateDependencyModuleNames.AddRange(new[] {
			"RailwayCore", "RailwayDefinitions", "RailwayRendering", "RailwayTurnouts", "RailwayGeo", "RailwayGeoImport", "RailwayGeoEditor", "Landscape", "UnrealEd", "EditorFramework", "InteractiveToolsFramework", "ToolMenus",
			"PropertyEditor", "AssetTools", "LevelEditor", "WorkspaceMenuStructure", "ContentBrowser", "AssetRegistry", "DeveloperSettings",
			"InputCore", "ImageCore", "RHI", "Json", "JsonUtilities", "DesktopPlatform", "MainFrame", "Projects"
		});
	}
}

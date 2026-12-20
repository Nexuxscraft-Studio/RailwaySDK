using UnrealBuildTool;

public class RailwayRenderingEditor : ModuleRules
{
	public RailwayRenderingEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		FPSemantics = FPSemanticsMode.Precise;
		PrivateDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "RailwayDefinitions", "RailwayRendering",
			"PropertyEditor", "MeshDescription", "StaticMeshDescription", "AssetTools", "AssetRegistry", "UnrealEd", "DataValidation", "DesktopPlatform", "ContentBrowser", "ToolMenus", "Slate", "SlateCore"
		});
	}
}

using System.IO;
using UnrealBuildTool;

public class RailwayGeoImport : ModuleRules
{
    public RailwayGeoImport(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "RailwayDefinitions", "RailwayGeo" });
        PrivateDependencyModuleNames.Add("Engine");
        // Use the installed archives directly. Enabling GeoReferencing stages proj.db into games.
        string Triplet = Target.Platform == UnrealTargetPlatform.Win64 && Target.Architecture == UnrealArch.X64 ?
            "overlay-x64-windows" :
            Target.Platform == UnrealTargetPlatform.Linux && Target.Architecture == UnrealArch.X64 ?
            "overlay-x64-linux" : "";
        PrivateDefinitions.Add("RAILWAY_WITH_PROJ=" + (Triplet.Length > 0 ? "1" : "0"));
        if (Triplet.Length > 0)
        {
            AddEngineThirdPartyPrivateStaticDependencies(Target, "LibTiff", "zlib", "LibJpegTurbo");
            if (Target.Platform == UnrealTargetPlatform.Linux)
                AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
            PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "ThirdParty/libgeotiff"));
            string Root = Path.Combine(EngineDirectory, "Plugins/Runtime/GeoReferencing/Source/ThirdParty/vcpkg-installed", Triplet);
            PublicSystemIncludePaths.Add(Path.Combine(Root, "include"));
            foreach (string Lib in new[] { "proj", "sqlite3" })
                PublicAdditionalLibraries.Add(Path.Combine(Root, "lib", Target.Platform == UnrealTargetPlatform.Win64 ? Lib + ".lib" : "lib" + Lib + ".a"));
            if (Target.Platform == UnrealTargetPlatform.Win64)
                PublicSystemLibraries.AddRange(new[] { "ole32.lib", "shell32.lib", "bcrypt.lib" });
        }
    }
}

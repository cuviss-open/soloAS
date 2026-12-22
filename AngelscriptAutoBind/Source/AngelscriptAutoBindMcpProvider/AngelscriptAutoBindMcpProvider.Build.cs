// SPDX-License-Identifier: MPL-2.0
using UnrealBuildTool;
using System.IO;
using System.Linq;
using EpicGames.Core;

namespace UnrealBuildTool.Rules
{
	public class AngelscriptAutoBindMcpProvider : ModuleRules
	{
		public AngelscriptAutoBindMcpProvider(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);

			PublicIncludePaths.Add(ModuleDirectory + "/Public");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private");

			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject"
			});

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"AngelscriptCode",
				"AngelscriptAutoBindRuntime",
				"AngelscriptManualBindCoreRegistry",
				"Engine",
				"Json",
				"Projects"
			});
        bool Enabled = !Target.DisablePlugins.Contains("SoloASDeveloperTools");
        if (Enabled && Target.ProjectFile != null)
        {
            JsonObject Project = JsonObject.Read(Target.ProjectFile);
            if (Project.TryGetObjectArrayField("Plugins", out JsonObject[] Plugins))
            {
                foreach (JsonObject Plugin in Plugins)
                {
                    if (Plugin.TryGetStringField("Name", out string Name) && Name == "SoloASDeveloperTools"
                        && Plugin.TryGetBoolField("Enabled", out bool Value))
                        Enabled = Value;
                }
            }
        }
        Enabled = Enabled && !Target.DisablePlugins.Contains("SoloASDeveloperTools");
        bool Available = false;
        if (Enabled)
        {
            // Rules lookup supports any installed plugin layout; absent tools
            // leave this Editor module without a provider implementation.
            try
            {
                Available = File.Exists(Path.Combine(GetModuleDirectory("SoloASDeveloperToolsProviders"),
                    "Public", "SoloASDeveloperToolsProviders.h"));
            }
            catch (BuildException) { }
        }
        PrivateDefinitions.Add("SOLOAS_WITH_TOOLS_PROVIDER=" + (Available ? "1" : "0"));
        if (Available)
            PrivateDependencyModuleNames.Add("SoloASDeveloperToolsProviders");
		}
	}
}

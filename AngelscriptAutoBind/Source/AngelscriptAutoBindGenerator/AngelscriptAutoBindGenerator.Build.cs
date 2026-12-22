// SPDX-License-Identifier: MPL-2.0
using UnrealBuildTool;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class AngelscriptAutoBindGenerator : ModuleRules
	{
		public AngelscriptAutoBindGenerator(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);

			PublicIncludePaths.Add(ModuleDirectory + "/Public");

			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject",
				"Json",
				"AngelscriptManualBindCoreRegistry"
			});
			if (!Target.bBuildEditor || Target.LinkType == TargetLinkType.Monolithic)
				throw new BuildException("AngelscriptAutoBindGenerator requires a modular Editor target.");
			PrivateDependencyModuleNames.AddRange(new string[] { "AngelscriptCode", "AngelscriptAutoBindRuntime", "AngelscriptManualBindCoreFoundation", "Engine", "Projects", "ToolMenus", "Slate", "SlateCore", "InputCore", "DesktopPlatform", "DeveloperSettings", "Settings", "PropertyEditor" });
			if (Target.Platform == UnrealTargetPlatform.Win64)
			{
				string FfiRoot = Path.Combine(PluginDirectory, "ThirdParty", "libffi");
				PrivateIncludePaths.Add(Path.Combine(FfiRoot, "include", "win64"));
				PrivateIncludePaths.Add(Path.Combine(FfiRoot, "src", "x86"));
				PrivateDefinitions.Add("FFI_STATIC_BUILD=1");
				PublicAdditionalLibraries.Add(Path.Combine(FfiRoot, "lib", "Win64", "ffi.lib"));
				PublicSystemLibraries.Add("bcrypt.lib");
			}
		}
	}
}

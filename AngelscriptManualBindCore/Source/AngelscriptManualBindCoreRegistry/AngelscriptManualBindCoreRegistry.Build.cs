// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class AngelscriptManualBindCoreRegistry : ModuleRules
	{
		public AngelscriptManualBindCoreRegistry(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);

			PublicIncludePaths.Add(ModuleDirectory + "/Public");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/ApiSurface");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Core");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/DynamicTags");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Targets");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/TypeMetadata");
			PrivateIncludePaths.Add(ModuleDirectory + "/Private/DynamicTags");

			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject",
				"AngelscriptManualBindCoreFoundation"
			});

            if (Target.bBuildEditor)
                PrivateDependencyModuleNames.Add("AngelscriptCode");

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"AngelscriptManualBindCoreAdapter",
				"Engine",
				"SoloASBridge",
				"Projects"
			});
		}
	}
}

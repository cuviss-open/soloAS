// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class AngelscriptManualBindCoreAdapter : ModuleRules
	{
		public AngelscriptManualBindCoreAdapter(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);

			PublicIncludePaths.Add(ModuleDirectory + "/Public");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/Core");
			PublicIncludePaths.Add(ModuleDirectory + "/Public/DynamicTags");

			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject",
				"AngelscriptManualBindCoreFoundation"
			});

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"AngelscriptCode",
				"Engine"
			});
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("UnrealEd");
			}
		}
	}
}

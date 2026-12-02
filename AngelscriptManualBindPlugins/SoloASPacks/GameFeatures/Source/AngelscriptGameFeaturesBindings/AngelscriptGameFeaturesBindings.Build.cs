// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;
using System.IO;
public class AngelscriptGameFeaturesBindings : ModuleRules
{
    public AngelscriptGameFeaturesBindings(ReadOnlyTargetRules Target) : base(Target)
    {
        ShortName = "ASGF";
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "AngelscriptManualBindCore", "GameFeatures" });
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("Projects");
        PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "GameFeatures"));
    }
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;
using System.IO;
public class AngelscriptPCGBindings : ModuleRules
{
    public AngelscriptPCGBindings(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "AngelscriptManualBindCore", "PCG" });
        PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "PCG"));
    }
}

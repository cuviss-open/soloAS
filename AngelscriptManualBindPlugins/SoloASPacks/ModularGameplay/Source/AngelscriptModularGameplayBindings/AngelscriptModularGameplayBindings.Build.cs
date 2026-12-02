// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;
using System.IO;
public class AngelscriptModularGameplayBindings : ModuleRules
{
    public AngelscriptModularGameplayBindings(ReadOnlyTargetRules Target) : base(Target)
    {
        ShortName = "ASMod";
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "AngelscriptManualBindCore", "ModularGameplay" });
        PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "ModularGameplay"));
    }
}

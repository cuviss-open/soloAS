// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;
using System.IO;

public class AngelscriptManualBindCore : ModuleRules
{
    public AngelscriptManualBindCore(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SoloASBridge", "AngelscriptCode", "AngelscriptManualBindCoreFoundation", "AngelscriptManualBindCoreAdapter", "AngelscriptManualBindCoreRegistry", "GameplayTags", "AssetRegistry", "GameplayTasks", "AIModule", "NavigationSystem", "UMG", "Slate", "SlateCore", "InputCore", "RenderCore", "AudioExtensions" });
        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.Add("UnrealEd");
        }
        PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Animation"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "AssetRegistry"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Delegates"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Engine"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "EngineTemplates"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "GameplayTags"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "GameplayTasks"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Shared"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Tasks"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "UI"));
        PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "UObject"));
    }
}

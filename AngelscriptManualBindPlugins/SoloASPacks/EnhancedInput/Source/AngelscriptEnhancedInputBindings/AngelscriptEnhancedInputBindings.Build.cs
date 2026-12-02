// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using System.IO;
using UnrealBuildTool;
public class AngelscriptEnhancedInputBindings : ModuleRules
{
 public AngelscriptEnhancedInputBindings(ReadOnlyTargetRules Target) : base(Target)
 {
  ShortName = "ASInput";
  PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
  bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
  bUseUnity = false;
  PrecompileForTargets = PrecompileTargetsType.Any;
  PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "SoloASBridge", "AngelscriptManualBindCoreFoundation", "AngelscriptManualBindCoreRegistry", "AngelscriptManualBindCoreAdapter", "AngelscriptManualBindCore", "AngelscriptEnhancedInput", "EnhancedInput", "InputCore", "Slate", "GameplayTags" });
  PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "EnhancedInput"));
 }
}

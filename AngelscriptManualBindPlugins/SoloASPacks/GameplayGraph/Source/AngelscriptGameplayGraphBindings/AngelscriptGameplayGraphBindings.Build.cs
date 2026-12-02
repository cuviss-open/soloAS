// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using System.IO;
using UnrealBuildTool;
public class AngelscriptGameplayGraphBindings : ModuleRules
{
 public AngelscriptGameplayGraphBindings(ReadOnlyTargetRules Target) : base(Target)
 {
  ShortName = "ASGraph";
  PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
  bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
  bUseUnity = false;
  PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "AngelscriptManualBindCore", "GameplayGraph" });
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "GameplayGraph"));
 }
}

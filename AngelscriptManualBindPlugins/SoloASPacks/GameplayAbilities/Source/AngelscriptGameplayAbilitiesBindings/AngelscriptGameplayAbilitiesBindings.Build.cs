// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using System.IO;
using UnrealBuildTool;
public class AngelscriptGameplayAbilitiesBindings : ModuleRules
{
 public AngelscriptGameplayAbilitiesBindings(ReadOnlyTargetRules Target) : base(Target)
 {
  ShortName = "ASGAS";
  PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
  bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
  bUseUnity = false;
  PrecompileForTargets = PrecompileTargetsType.Any;
  PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "SoloASBridge", "AngelscriptManualBindCoreFoundation", "AngelscriptManualBindCoreRegistry", "AngelscriptManualBindCoreAdapter", "AngelscriptManualBindCore", "AngelscriptGAS", "GameplayAbilities", "GameplayTags", "GameplayTasks", "PhysicsCore" });
  PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "AbilitySystem"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Abilities"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Attributes"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Targeting"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "Effects"));
  PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Public", "GameplayCues"));
 }
}

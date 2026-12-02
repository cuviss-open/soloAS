// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
using UnrealBuildTool;
public class AngelscriptPropertyBindingUtilsBindings : ModuleRules
{
    public AngelscriptPropertyBindingUtilsBindings(ReadOnlyTargetRules Target) : base(Target)
    {
        ShortName = "ASProp";
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
        bUseUnity = false;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "AngelscriptManualBindCore", "PropertyPath", "PropertyBindingUtils" });
    }
}

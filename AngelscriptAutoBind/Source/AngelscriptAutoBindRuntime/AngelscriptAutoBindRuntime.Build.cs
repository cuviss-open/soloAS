// SPDX-License-Identifier: MPL-2.0
using UnrealBuildTool;
namespace UnrealBuildTool.Rules
{
    public class AngelscriptAutoBindRuntime : ModuleRules
    {
        public AngelscriptAutoBindRuntime(ReadOnlyTargetRules Target) : base(Target)
        {
            PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
            bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
            PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject" });
            PrivateDependencyModuleNames.AddRange(new[] { "Engine", "AngelscriptCode", "AngelscriptManualBindCoreFoundation", "AngelscriptManualBindCoreRegistry", "AngelscriptManualBindCoreAdapter" });
        }
    }
}

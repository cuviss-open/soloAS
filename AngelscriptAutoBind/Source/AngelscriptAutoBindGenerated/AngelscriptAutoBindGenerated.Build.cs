// SPDX-License-Identifier: MPL-2.0
using UnrealBuildTool;
namespace UnrealBuildTool.Rules
{
    // Legacy source baseline only; not registered by AngelscriptAutoBind.uplugin.
    public class AngelscriptAutoBindGenerated : ModuleRules
    {
        public AngelscriptAutoBindGenerated(ReadOnlyTargetRules Target) : base(Target)
        {
            PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
            bUsePrecompiled = UnrealBuildTool.Rules.SoloASBridgeBuildPath.ShouldUsePrecompiled(this, Target, bUsePrecompiled);
            PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AngelscriptCode", "AngelscriptManualBindCoreRegistry", "AngelscriptManualBindCoreAdapter", "AngelscriptManualBindCoreFoundation" });
        }
    }
}

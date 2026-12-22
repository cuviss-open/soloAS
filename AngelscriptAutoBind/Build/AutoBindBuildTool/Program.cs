// SPDX-License-Identifier: MPL-2.0
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

const string ToolVersion = "asab-build-host-v2";
const string EngineIdentity = "unreal-engine-prebuild-descriptor-v1";
const string BridgeSourceMode = "fixed-template-uht-bootstrap";
const string BridgeClassName = "UEnhancedPlayerInput_Bridge";
const string BridgeClassPath = "/Script/AngelscriptAutoBindGenerated.UEnhancedPlayerInput_Bridge";
const string BridgeNativeBaseClass = "UEnhancedPlayerInput";
const string BridgeNativeBaseClassPath = "/Script/EnhancedInput.EnhancedPlayerInput";
const string BridgeMethod = "FlushPressedKeys";
const string BridgeScriptMethod = "FlushPressedKeys_Native";
const string BridgeCanonicalSignature = "void()";
const string BridgeCommentTag = "CS.AngelscriptAutoBind.Generated";
const string BridgeOwner = "UEnhancedPlayerInput";
const string BridgeModule = "EnhancedInput";
const string BridgeProvenance = "ASAB.P4a.Override.v1|source=generated-bridge|owner=UEnhancedPlayerInput";
const string BridgeFingerprint = "ASAB.P4a.OverrideFingerprint.v1|EnhancedInput.UEnhancedPlayerInput.FlushPressedKeys";
const string EnhancedInputBridgeOwner = "UEnhancedPlayerInput";
const string EnhancedInputUserSettingsBridgeClassName = "UEnhancedInputUserSettings_Bridge";
const string EnhancedInputUserSettingsBridgeClassPath = "/Script/AngelscriptAutoBindGenerated.UEnhancedInputUserSettings_Bridge";
const string EnhancedInputUserSettingsNativeBaseClass = "UEnhancedInputUserSettings";
const string EnhancedInputUserSettingsNativeBaseClassPath = "/Script/EnhancedInput.EnhancedInputUserSettings";
const string EnhancedInputUserSettingsBridgeMethod = "ApplySettings";
const string EnhancedInputUserSettingsBridgeScriptMethod = "ApplySettings_Native";
const string EnhancedInputUserSettingsBridgeOwner = "UEnhancedInputUserSettings";
const string EnhancedInputUserSettingsBridgeProvenance = "ASAB.P4a.Override.v1|source=generated-bridge|owner=UEnhancedInputUserSettings";
const string EnhancedInputUserSettingsBridgeFingerprint = "ASAB.P4a.OverrideFingerprint.v1|EnhancedInput.UEnhancedInputUserSettings.ApplySettings";
const string GameplayTagsBridgeOwner = "IGameplayTagAssetInterface";
const string BridgeVersion = "stable-uht-bootstrap-v1";
const string AnimInstanceHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/Animation/UAnimInstance_Bridge.h";
const string AnimInstanceCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/Animation/UAnimInstance_Bridge.cpp";
const string AnimInstanceHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/AnimInstanceBridge.h.in";
const string AnimInstanceCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/AnimInstanceBridge.cpp.in";
const string AbilityHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/GameplayAbilities/UGameplayAbility_Bridge.h";
const string AbilityCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/GameplayAbilities/UGameplayAbility_Bridge.cpp";
const string AbilityHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayAbilityBridge.h.in";
const string AbilityCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayAbilityBridge.cpp.in";
const string EnhancedInputBridgeHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/EnhancedInput/UEnhancedPlayerInput_Bridge.h";
const string EnhancedInputBridgeCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/EnhancedInput/UEnhancedPlayerInput_Bridge.cpp";
const string EnhancedInputUserSettingsBridgeHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/EnhancedInput/UEnhancedInputUserSettings_Bridge.h";
const string EnhancedInputUserSettingsBridgeCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/EnhancedInput/UEnhancedInputUserSettings_Bridge.cpp";
const string GameplayTagsBridgeHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/GameplayTags/UGameplayTagAssetInterface_Bridge.h";
const string GameplayTagsBridgeCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/GameplayTags/UGameplayTagAssetInterface_Bridge.cpp";
const string EnhancedInputBridgeHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/EnhancedPlayerInputBridge.h.in";
const string EnhancedInputBridgeCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/EnhancedPlayerInputBridge.cpp.in";
const string EnhancedInputUserSettingsBridgeHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/EnhancedInputUserSettingsBridge.h.in";
const string EnhancedInputUserSettingsBridgeCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/EnhancedInputUserSettingsBridge.cpp.in";
const string GameplayTagsBridgeHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayTagAssetInterfaceBridge.h.in";
const string GameplayTagsBridgeCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayTagAssetInterfaceBridge.cpp.in";
const string EngineTemplateOwner = "AngelscriptAutoBindBuildTool";
const string EngineTemplateVersion = "engine-template-v1";
const string EngineTemplateAsEntry = "world-context-hidden";
const string EngineTemplateAsEntrySignature = "UReplaySubsystem GetReplaySubsystem()";
const string EngineTemplateNativeSpecialization = "GetReplaySubsystemFromGameInstance(const UGameInstance*)";
const string EngineTemplateHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/Engine/UAngelscriptAutoBindEngineTemplateLibrary.h";
const string EngineTemplateCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/Engine/UAngelscriptAutoBindEngineTemplateLibrary.cpp";
const string TargetDataOwner = "AngelscriptAutoBindBuildTool";
const string TargetDataVersion = "target-data-v1";
const string TargetDataHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/GameplayAbilities/UGameplayAbilityTargetData_Bridge.h";
const string TargetDataCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/GameplayAbilities/UGameplayAbilityTargetData_Bridge.cpp";
const string TargetDataFixtureRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/GameplayAbilities/AngelscriptAutoBindGeneratedTargetDataFixture.h";
const string TargetDataHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayAbilityTargetDataBridge.h.in";
const string TargetDataCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayAbilityTargetDataBridge.cpp.in";
const string TargetDataFixtureTemplateRelativePath = "Build/AutoBindBuildTool/Templates/GameplayAbilityTargetDataTestFixture.h.in";
const string StableDispatcherRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/AutoBindGeneratedShards.inl";
const string GroupTransactionRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/.asab-group-transaction";
const string GroupTransactionManifestName = "manifest.json";
const string TargetDataHeaderInclude = "Abilities/GameplayAbilityTargetTypes.h";
const string TargetDataModule = "GameplayAbilities";
const string TargetDataFamily = "FGameplayAbilityTargetData";
const string P4DualTargetSpecVersion = "p4-dual-target-spec-v1";
const string P4DualTargetEnhancedInputOverridesId = "enhanced-input-overrides";
const string P4DualTargetGameplayAbilityTargetDataId = "gameplay-ability-target-data";
const string GameplayEffectOwner = "UGameplayEffect";
const string GameplayEffectVersion = "gameplay-effect-find-component-ui-data-v1";
const string GameplayEffectMethod = "FindComponent_UIData";
const string GameplayEffectDeclaration = "const UGameplayEffectUIData FindComponent_UIData() const";
const string GameplayEffectSourceRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/GameplayAbilities/GameplayEffectFindComponentBinding.cpp";
const string GameplayEffectHeaderInclude = "GameplayEffect.h";
const string GameplayEffectUIDataHeaderInclude = "GameplayEffectUIData.h";
const string GameplayEffectModule = "GameplayAbilities";
const string InputTriggerEventsOwner = "UInputTrigger";
const string InputTriggerEventsVersion = "p4d-input-trigger-events-haze57-editor-v1";
const string InputTriggerEventsModule = "EnhancedInputTriggerEvents";
const string InputTriggerEventsHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/EnhancedInput/UInputTrigger_Bridge.h";
const string InputTriggerEventsCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/EnhancedInput/UInputTrigger_Bridge.cpp";
const string InputTriggerEventsFixtureRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/EnhancedInput/AngelscriptAutoBindGeneratedInputTriggerEventsFixture.h";
const string InputTriggerEventsHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/InputTriggerEventsBridge.h.in";
const string InputTriggerEventsCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/InputTriggerEventsBridge.cpp.in";
const string InputTriggerEventsFixtureTemplateRelativePath = "Build/AutoBindBuildTool/Templates/InputTriggerEventsTestFixture.h.in";
const string InputTriggerEventsProvenance = "ASAB.P4d.Haze57.Editor.EnumReturn.v1|owner=UInputTrigger";
const string InputTriggerEventsFingerprint = "ASAB.P4d.Haze57.Editor.EnumReturnFingerprint.v1|EnhancedInput.UInputTrigger.GetSupportedTriggerEvents";
const string ActorBeginPlayOwner = "AActor";
const string ActorBeginPlayVersion = "p4e-haze57-pre-native-begin-play-v1";
const string ActorBeginPlayHeaderRelativePath = "Source/AngelscriptAutoBindGenerated/Public/Generated/Engine/AAActorBeginPlay_Bridge.h";
const string ActorBeginPlayCppRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/Engine/AAActorBeginPlay_Bridge.cpp";
const string ActorBeginPlayFixtureRelativePath = "Source/AngelscriptAutoBindGenerated/Private/Generated/Engine/AngelscriptAutoBindGeneratedActorBeginPlayFixture.h";
const string ActorBeginPlayHeaderTemplateRelativePath = "Build/AutoBindBuildTool/Templates/ActorBeginPlayBridge.h.in";
const string ActorBeginPlayCppTemplateRelativePath = "Build/AutoBindBuildTool/Templates/ActorBeginPlayBridge.cpp.in";
const string ActorBeginPlayFixtureTemplateRelativePath = "Build/AutoBindBuildTool/Templates/ActorBeginPlayTestFixture.h.in";
const string ActorBeginPlayProvenance = "ASAB.P4e.Haze57.PreNativeBeginPlay.v1|owner=AActor";
const string ActorBeginPlayFingerprint = "ASAB.P4e.Haze57.PreNativeBeginPlayFingerprint|Engine.AActor.BeginPlay";
const string GeneratedMethodAdapterHeaderRelativePath = "Source/AngelscriptManualBindCoreAdapter/Public/Core/AngelscriptManualBindCoreAdapter.h";
const string GeneratedMethodAdapterSourceRelativePath = "Source/AngelscriptManualBindCoreAdapter/Private/Core/AngelscriptManualBindCoreAdapter.cpp";
const string GeneratedMethodCoreHeaderRelativePath = "Source/AngelscriptManualBindCoreRegistry/Public/Core/AngelscriptManualBindCoreRegistry.h";
const string GeneratedMethodCoreSourceRelativePath = "Source/AngelscriptManualBindCoreRegistry/Private/Core/AngelscriptManualBindCoreRegistry.cpp";
var TargetDataUnsupported = new[]
{
    "GetScriptStruct",
    "NetSerialize",
    "FGameplayAbilityTargetDataDeleter-network-path",
    "opImplConv",
    "unreviewed-virtuals"
};
const int SchemaVersion = 1;
var options = ParseArguments(args);
var engineDir = FullPath(Required(options, "EngineDir"), "EngineDir");
var pluginDir = FullPath(Required(options, "PluginDir"), "PluginDir");
var projectPath = FullPath(Required(options, "ProjectFile"), "ProjectFile");
var outputRoot = FullPath(Required(options, "OutputRoot"), "OutputRoot");
var target = SafeIdentity(Required(options, "Target"), "target");
var targetType = SafeIdentity(Required(options, "TargetType"), "TargetType");
var platform = SafeIdentity(Required(options, "Platform"), "platform");
var configuration = SafeIdentity(Required(options, "Configuration"), "configuration");

if (!Directory.Exists(engineDir)) Fail("EngineDir does not exist");
if (!Directory.Exists(pluginDir)) Fail("PluginDir does not exist");
var generatedModulesRoot = Path.Combine(pluginDir, "Source", "AngelscriptAutoBindGenerated", "Private", "Modules");
if (File.Exists(generatedModulesRoot)) Fail("generated Modules path is a file; remove it before building");
if (Directory.Exists(generatedModulesRoot))
{
    string[] generatedModuleFiles;
    try
    {
        generatedModuleFiles = Directory.EnumerateFiles(generatedModulesRoot, "*", SearchOption.AllDirectories)
            .OrderBy(path => path, StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }
    catch
    {
        Fail("generated Modules directory could not be inspected");
        generatedModuleFiles = Array.Empty<string>();
    }
    if (generatedModuleFiles.Length != 0)
    {
        var relativePath = Path.GetRelativePath(pluginDir, generatedModuleFiles[0]).Replace('\\', '/');
        Fail($"generated Modules source files are forbidden: {relativePath}");
    }
}
string projectRoot = string.Empty;
string projectIdentity = string.Empty;
if (File.Exists(projectPath))
{
    projectRoot = Path.GetDirectoryName(projectPath) ?? FailPath("ProjectFile has no directory");
    projectIdentity = Path.GetFileNameWithoutExtension(projectPath);
}
else if (Directory.Exists(projectPath))
{
    projectRoot = projectPath;
    projectIdentity = new DirectoryInfo(projectPath).Name;
}
else Fail("ProjectFile does not exist");
projectIdentity = SafeIdentity(projectIdentity, "project identity");

// Project bootstrap uses the same fixed renderers, with all source output
// isolated from the installed product. Normal UBT consumes the frozen output.
if (options.TryGetValue("SourceRoot", out var projectSourceRoot))
{
    var sourceRoot = FullPath(projectSourceRoot, "SourceRoot");
    if (!IsUnder(sourceRoot, projectRoot) || IsUnder(sourceRoot, pluginDir))
        Fail("project SourceRoot must be below ProjectFile and outside PluginDir");
    RenderProjectFixedSources(pluginDir, engineDir, sourceRoot,
        SafeIdentity(Required(options, "ModuleName"), "ModuleName"),
        options.GetValueOrDefault("SelectedModules", ""), options.GetValueOrDefault("ActiveModules", ""), options.GetValueOrDefault("CommentTag", BridgeCommentTag));
    return;
}

var knownKeys = new Dictionary<string, HashSet<string>>(StringComparer.OrdinalIgnoreCase)
{
    ["AngelscriptAutoBind"] = NewKeys("bEnableAutoBind", "bApiTiers", "bBindExtendedNativeSignatures", "GeneratedCommentTag"),
    ["AngelscriptAutoBind.ApiTags"] = NewKeys("Rule", "ModuleTier")
};
// The shipped per-module configuration declares the supported module sections.
// Project overlays may change modes but cannot invent modules or target scope.
var baselineConfig = Path.Combine(pluginDir, "Config", "DefaultAngelscriptAutoBind.ini");
foreach (var line in File.ReadAllLines(baselineConfig).Select(line => line.Trim()))
{
    const string prefix = "[AngelscriptAutoBind.";
    if (!line.StartsWith(prefix, StringComparison.Ordinal) || !line.EndsWith(']')) continue;
    var module = line[prefix.Length..^1];
    if (module == "ApiTags") continue;
    SafeIdentity(module, "configured module");
    knownKeys.Add($"AngelscriptAutoBind.{module}", NewKeys("bEnabled", "Mode", "bEditorOnly"));
}
var pluginValues = ReadConfig(baselineConfig, knownKeys);
var values = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
foreach (var configPath in new[]
{
    Path.Combine(pluginDir, "Config", "DefaultAngelscriptAutoBind.ini"),
    Path.Combine(projectRoot, "Config", "DefaultAngelscriptAutoBind.ini")
})
{
    foreach (var pair in ReadConfig(configPath, knownKeys))
    {
        if (pair.Key.EndsWith("/bEditorOnly", StringComparison.OrdinalIgnoreCase)
            && (!pluginValues.TryGetValue(pair.Key, out var baselineScope)
                || ParseBool(pair.Value, pair.Key) != ParseBool(baselineScope, pair.Key)))
            Fail("module target scope differs from plugin baseline");
        values[pair.Key] = pair.Value;
    }
}

foreach (var section in knownKeys.Keys.Where(section => section.StartsWith("AngelscriptAutoBind.") && section != "AngelscriptAutoBind.ApiTags"))
{
    ReadModuleFact(values, section["AngelscriptAutoBind.".Length..]);
    if (values.TryGetValue(section + "/bEditorOnly", out var editorOnly)) ParseBool(editorOnly, section + "/bEditorOnly");
}

var globalEnabled = ParseBool(Required(values, "AngelscriptAutoBind/bEnableAutoBind"), "AngelscriptAutoBind/bEnableAutoBind");
var commentTag = ValidateTag(Required(values, "AngelscriptAutoBind/GeneratedCommentTag"));
var enhancedInput = ReadModuleFact(values, "EnhancedInput");
var enhancedPlayerInputHeader = FindEnhancedPlayerInputHeader(engineDir);
var enhancedPlayerInputAvailable = globalEnabled && enhancedInput.RawEnabled
    && enhancedInput.Mode == "Direct" && enhancedPlayerInputHeader != null
    && HasEnhancedPlayerInputStructure(enhancedPlayerInputHeader);
var enhancedInputUserSettingsHeader = FindEnhancedInputUserSettingsHeader(engineDir);
var enhancedInputUserSettingsAvailable = globalEnabled && enhancedInput.RawEnabled
    && enhancedInput.Mode == "Direct" && enhancedInputUserSettingsHeader != null
    && HasEnhancedInputUserSettingsStructure(enhancedInputUserSettingsHeader);
var gameplayTags = ReadModuleFact(values, "GameplayTags");
var gameplayTagsHeader = FindGameplayTagAssetInterfaceHeader(engineDir);
var gameplayTagsAvailable = globalEnabled && gameplayTags.RawEnabled
    && gameplayTags.Mode == "Direct" && gameplayTagsHeader != null
    && HasGameplayTagAssetInterfaceStructure(gameplayTagsHeader);
var engineTemplate = ReadModuleFact(values, "Engine");
var engineTemplateHeader = FindReplaySubsystemHeader(engineDir);
var engineTemplateHeaderAvailable = engineTemplateHeader != null && HasReplaySubsystemStructure(engineDir, engineTemplateHeader);
var engineTemplateAvailable = globalEnabled && engineTemplate.RawEnabled
    && engineTemplate.Mode == "Direct" && engineTemplateHeaderAvailable;
var engineTemplateSkipReason = engineTemplateAvailable
    ? "none"
    : !globalEnabled
        ? "global-disabled"
        : !engineTemplate.RawEnabled
            ? "engine-disabled"
            : engineTemplate.Mode != "Direct"
                ? "engine-mode-not-direct"
        : engineTemplateHeader == null
                ? "public-replay-subsystem-header-unavailable"
            : "public-replay-subsystem-structure-mismatch";
var targetData = ReadModuleFact(values, "GameplayAbilityTargetData");
var targetDataHeader = FindGameplayAbilityTargetDataHeader(engineDir);
var targetDataHeaderAvailable = targetDataHeader != null
    && HasGameplayAbilityTargetDataStructure(targetDataHeader);
var targetDataAvailable = globalEnabled && targetData.RawEnabled
    && targetData.Mode == "Direct" && targetDataHeaderAvailable;
var targetDataSkipReason = targetDataAvailable
    ? "none"
    : !globalEnabled
        ? "global-disabled"
        : !targetData.RawEnabled
            ? "target-data-disabled"
            : targetData.Mode != "Direct"
                ? "target-data-mode-not-direct"
                : targetDataHeader == null
                    ? "public-target-data-header-unavailable"
                    : "public-target-data-structure-mismatch";
var gameplayAbilitiesPlugin = FindGameplayAbilitiesPlugin(engineDir);
var gameplayEffect = ReadModuleFact(values, "GameplayEffectFindComponent");
var gameplayEffectHeader = FindGameplayEffectHeader(engineDir);
var gameplayEffectUIDataHeader = FindGameplayEffectUIDataHeader(engineDir);
var gameplayEffectSignatureAvailable = gameplayEffectHeader != null
    && HasGameplayEffectFindComponentStructure(gameplayEffectHeader);
// The host proves the ABI from the public Adapter contract. A future
// incompatible Adapter therefore removes this surface instead of emitting a
// callback with a writable or owning surrogate.
var gameplayEffectConstAbiAvailable = HasGameplayEffectConstAbi(pluginDir);
var gameplayEffectAvailable = globalEnabled && gameplayEffect.RawEnabled
    && gameplayEffect.Mode == "Direct" && gameplayAbilitiesPlugin != null
    && gameplayEffectHeader != null && gameplayEffectUIDataHeader != null
    && gameplayEffectSignatureAvailable && gameplayEffectConstAbiAvailable;
var gameplayEffectSkipReason = gameplayEffectAvailable
    ? "none"
    : !globalEnabled
        ? "global-disabled"
        : !gameplayEffect.RawEnabled
            ? "gameplay-effect-disabled"
            : gameplayEffect.Mode != "Direct"
                ? "gameplay-effect-mode-not-direct"
                : gameplayAbilitiesPlugin == null
                    ? "gameplay-abilities-plugin-unavailable"
                    : gameplayEffectHeader == null || gameplayEffectUIDataHeader == null
                        ? "public-gameplay-effect-header-unavailable"
                        : !gameplayEffectSignatureAvailable
                            ? "public-gameplay-effect-find-component-signature-mismatch"
                            : "const-uobject-borrowed-return-abi-unsupported";
var inputTriggerEvents = ReadModuleFact(values, InputTriggerEventsModule);
var inputTriggerEventsHeader = FindInputTriggerHeader(engineDir);
var inputTriggerEventsHeaderAvailable = inputTriggerEventsHeader != null
    && HasInputTriggerEventsStructure(inputTriggerEventsHeader);
var inputTriggerEventsEditorTarget = target.EndsWith("Editor", StringComparison.Ordinal)
    && targetType.Equals("Editor", StringComparison.Ordinal)
    && IsHaze57Engine(engineDir);
var inputTriggerEventsAvailable = globalEnabled && inputTriggerEvents.RawEnabled
    && inputTriggerEvents.Mode == "Direct" && inputTriggerEventsEditorTarget
    && inputTriggerEventsHeaderAvailable;
var inputTriggerEventsSkipReason = inputTriggerEventsAvailable
    ? "none"
    : !globalEnabled
        ? "global-disabled"
        : !inputTriggerEvents.RawEnabled
            ? "input-trigger-events-disabled"
            : inputTriggerEvents.Mode != "Direct"
                ? "input-trigger-events-mode-not-direct"
                : !inputTriggerEventsEditorTarget
                    ? "haze-5.7-editor-target-required"
                    : inputTriggerEventsHeader == null
                        ? "public-input-trigger-header-unavailable"
                        : "public-input-trigger-enum-return-structure-mismatch";
var actorBeginPlayHeader = FindActorHeader(engineDir);
var actorBeginPlayHeaderAvailable = actorBeginPlayHeader != null
    && HasActorBeginPlayStructure(actorBeginPlayHeader);
var actorBeginPlayAvailable = globalEnabled && engineTemplate.RawEnabled
    && engineTemplate.Mode == "Direct" && IsHaze57Engine(engineDir)
    && actorBeginPlayHeaderAvailable;
var actorBeginPlaySkipReason = actorBeginPlayAvailable
    ? "none"
    : !globalEnabled
        ? "global-disabled"
        : !engineTemplate.RawEnabled
            ? "engine-disabled"
            : engineTemplate.Mode != "Direct"
                ? "engine-mode-not-direct"
                : !IsHaze57Engine(engineDir)
                    ? "haze-5.7-engine-required"
                    : actorBeginPlayHeader == null
                        ? "public-actor-header-unavailable"
                        : "public-actor-begin-play-structure-mismatch";
var p4DualTargetSelection = SelectP4DualTargets(
    enhancedPlayerInputAvailable,
    enhancedInputUserSettingsAvailable,
    targetDataAvailable);
ValidateGeneratedLayout(pluginDir, commentTag);
SyncOwnedPair(pluginDir, Path.Combine(pluginDir, AnimInstanceHeaderRelativePath), Path.Combine(pluginDir, AnimInstanceCppRelativePath), true,
    RenderGeneratedTemplate(pluginDir, AnimInstanceHeaderTemplateRelativePath, commentTag, "UAnimInstance", BridgeVersion),
    RenderGeneratedTemplate(pluginDir, AnimInstanceCppTemplateRelativePath, commentTag, "UAnimInstance", BridgeVersion),
    commentTag, "UAnimInstance", BridgeVersion, "ASAB_GENERATED");
SyncOwnedPair(pluginDir, Path.Combine(pluginDir, AbilityHeaderRelativePath), Path.Combine(pluginDir, AbilityCppRelativePath), targetDataAvailable,
    RenderGeneratedTemplate(pluginDir, AbilityHeaderTemplateRelativePath, commentTag, "UGameplayAbility", BridgeVersion),
    RenderGeneratedTemplate(pluginDir, AbilityCppTemplateRelativePath, commentTag, "UGameplayAbility", BridgeVersion),
    commentTag, "UGameplayAbility", BridgeVersion, "ASAB_GENERATED");
var p4aSources = SyncP4aSources(
    pluginDir,
    p4DualTargetSelection.EnhancedInputOverrides,
    gameplayTagsAvailable,
    commentTag);
var gameplayEffectSource = SyncGameplayEffectSource(pluginDir, gameplayEffectAvailable, commentTag);
var targetDataSources = SyncTargetDataSources(
    pluginDir,
    p4DualTargetSelection.GameplayAbilityTargetData,
    RenderGeneratedTemplate(pluginDir, TargetDataHeaderTemplateRelativePath, commentTag, TargetDataOwner, TargetDataVersion),
    RenderGeneratedTemplate(pluginDir, TargetDataCppTemplateRelativePath, commentTag, TargetDataOwner, TargetDataVersion),
    RenderGeneratedTemplate(pluginDir, TargetDataFixtureTemplateRelativePath, commentTag, TargetDataOwner, TargetDataVersion),
    commentTag);
var inputTriggerEventsSources = SyncInputTriggerEventsSources(
    pluginDir,
    inputTriggerEventsAvailable,
    RenderGeneratedTemplate(pluginDir, InputTriggerEventsHeaderTemplateRelativePath, commentTag, InputTriggerEventsOwner, InputTriggerEventsVersion),
    RenderGeneratedTemplate(pluginDir, InputTriggerEventsCppTemplateRelativePath, commentTag, InputTriggerEventsOwner, InputTriggerEventsVersion),
    RenderGeneratedTemplate(pluginDir, InputTriggerEventsFixtureTemplateRelativePath, commentTag, InputTriggerEventsOwner, InputTriggerEventsVersion),
    commentTag);
var actorBeginPlaySources = SyncActorBeginPlaySources(
    pluginDir,
    actorBeginPlayAvailable,
    RenderGeneratedTemplate(pluginDir, ActorBeginPlayHeaderTemplateRelativePath, commentTag, ActorBeginPlayOwner, ActorBeginPlayVersion),
    RenderGeneratedTemplate(pluginDir, ActorBeginPlayCppTemplateRelativePath, commentTag, ActorBeginPlayOwner, ActorBeginPlayVersion),
    RenderGeneratedTemplate(pluginDir, ActorBeginPlayFixtureTemplateRelativePath, commentTag, ActorBeginPlayOwner, ActorBeginPlayVersion),
    commentTag);
var modules = new[] { "GameplayTags", "AssetRegistry", "EnhancedInput" };
var moduleFacts = new Dictionary<string, ModuleFact>(StringComparer.Ordinal);
foreach (var module in modules)
{
    var enabledKey = $"AngelscriptAutoBind.{module}/bEnabled";
    var modeKey = $"AngelscriptAutoBind.{module}/Mode";
    var enabled = ParseBool(Required(values, enabledKey), enabledKey);
    var mode = ParseMode(Required(values, modeKey), modeKey);
    moduleFacts[module] = new ModuleFact(enabled, mode);
}

var templateMap = new Dictionary<string, string>(StringComparer.Ordinal)
{
    ["GameplayTags"] = "Build/AutoBindBuildTool/ProjectTemplates/Plans/GameplayTagsBindings.cpp.in",
    ["AssetRegistry"] = "Build/AutoBindBuildTool/ProjectTemplates/Plans/AssetRegistryBindings.cpp.in",
    ["EnhancedInput"] = "Build/AutoBindBuildTool/ProjectTemplates/Plans/EnhancedInputBindings.cpp.in"
};
var rendered = new Dictionary<string, string>(StringComparer.Ordinal);
var templateFacts = new List<TemplateFact>();
const string ownedEmitterPath = "Build/AutoBindBuildTool/OwnedTargetEmitter.cs";
templateFacts.Add(new TemplateFact(ownedEmitterPath, Sha256File(Path.Combine(pluginDir, ownedEmitterPath))));
foreach (var module in modules)
{
    var relative = templateMap[module];
    var templatePath = Path.Combine(pluginDir, relative.Replace('/', Path.DirectorySeparatorChar));
    if (!File.Exists(templatePath)) Fail($"required template is missing: {relative}");
    var template = File.ReadAllText(templatePath);
    const string placeholder = "__ASAB_GENERATED_COMMENT_TAG__";
    if (!template.Contains(placeholder, StringComparison.Ordinal)) Fail($"template has no comment-tag placeholder: {relative}");
    templateFacts.Add(new TemplateFact(relative.Replace('\\', '/'), Sha256File(templatePath)));
    // Module bEnabled/Mode controls runtime Core execution only. Every known
    // module keeps a complete template plan so disabled configurations remain
    // compile-safe and never change the generated symbol surface.
    rendered[module] = template.Replace(placeholder, commentTag, StringComparison.Ordinal);
}
foreach (var relativePath in new[]
{
    AbilityHeaderTemplateRelativePath, AbilityCppTemplateRelativePath,
    AnimInstanceHeaderTemplateRelativePath, AnimInstanceCppTemplateRelativePath,
    EnhancedInputBridgeHeaderTemplateRelativePath,
    EnhancedInputBridgeCppTemplateRelativePath,
    EnhancedInputUserSettingsBridgeHeaderTemplateRelativePath,
    EnhancedInputUserSettingsBridgeCppTemplateRelativePath,
    GameplayTagsBridgeHeaderTemplateRelativePath,
    GameplayTagsBridgeCppTemplateRelativePath,
    TargetDataHeaderTemplateRelativePath,
    TargetDataCppTemplateRelativePath,
    TargetDataFixtureTemplateRelativePath,
    InputTriggerEventsHeaderTemplateRelativePath,
    InputTriggerEventsCppTemplateRelativePath,
    InputTriggerEventsFixtureTemplateRelativePath,
    ActorBeginPlayHeaderTemplateRelativePath,
    ActorBeginPlayCppTemplateRelativePath,
    ActorBeginPlayFixtureTemplateRelativePath
})
{
    templateFacts.Add(new TemplateFact(relativePath, Sha256File(
        Path.Combine(pluginDir, relativePath.Replace('/', Path.DirectorySeparatorChar)))));
}

var outputDir = Path.Combine(outputRoot, projectIdentity, target, platform, configuration);
if (!IsUnder(outputDir, outputRoot)) Fail("generated output escapes OutputRoot");
Directory.CreateDirectory(outputDir);
var expected = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
{
    "AutoBindGeneratedShards.inl", "AutoBindGenerated.manifest.json", "AutoBindGenerated.stamp"
};
var entries = new DirectoryInfo(outputDir).GetFileSystemInfos();
var unexpected = entries.Where(item => !expected.Contains(item.Name)).Select(item => item.Name).OrderBy(item => item, StringComparer.Ordinal).ToArray();
if (unexpected.Length != 0) Fail($"output directory contains stale or unexpected files: {string.Join(", ", unexpected)}");
var existing = entries.Where(item => expected.Contains(item.Name)).ToArray();
if (existing.Length != 0 && existing.Length != expected.Count) Fail("output directory contains an incomplete generated artifact set");
if (existing.Length == expected.Count) ValidateExistingOutput(outputDir);

var engineTemplateSources = SyncEngineTemplateSources(
    pluginDir,
    engineTemplateAvailable,
    commentTag);

var header = $"// Copyright Cuviss Studio. All Rights Reserved.\n// {commentTag}: generated by {ToolVersion}; edit templates or ini and regenerate.\n";
var inlText = header + string.Join("\r\n", modules.Select(module => rendered[module]));
var normalizedLines = new List<string>
{
    $"bEnableAutoBind={globalEnabled}",
    $"GeneratedCommentTag={commentTag}",
    $"Engine.bEnabled={engineTemplate.RawEnabled}",
    $"Engine.Mode={engineTemplate.Mode}",
    $"Engine.headerAvailable={engineTemplateHeaderAvailable}",
    $"Engine.templateAvailable={engineTemplateAvailable}",
    $"GameplayAbilityTargetData.bEnabled={targetData.RawEnabled}",
    $"GameplayAbilityTargetData.Mode={targetData.Mode}",
    $"GameplayAbilityTargetData.headerAvailable={targetDataHeaderAvailable}",
    $"GameplayAbilityTargetData.available={targetDataAvailable}",
    $"GameplayAbilityTargetData.skipReason={targetDataSkipReason}",
    $"GameplayEffectFindComponent.bEnabled={gameplayEffect.RawEnabled}",
    $"GameplayEffectFindComponent.Mode={gameplayEffect.Mode}",
    $"GameplayEffectFindComponent.pluginAvailable={gameplayAbilitiesPlugin != null}",
    $"GameplayEffectFindComponent.headerAvailable={gameplayEffectHeader != null && gameplayEffectUIDataHeader != null}",
    $"GameplayEffectFindComponent.signatureAvailable={gameplayEffectSignatureAvailable}",
    $"GameplayEffectFindComponent.constAbiAvailable={gameplayEffectConstAbiAvailable}",
    $"GameplayEffectFindComponent.available={gameplayEffectAvailable}",
    $"GameplayEffectFindComponent.skipReason={gameplayEffectSkipReason}",
    $"GameplayAbilities.pluginAvailable={gameplayAbilitiesPlugin != null}",
    $"GameplayAbilities.headerAvailable={gameplayEffectHeader != null && gameplayEffectUIDataHeader != null}",
    $"GameplayAbilities.signatureAvailable={gameplayEffectSignatureAvailable}",
    $"GameplayAbilities.constAbiAvailable={gameplayEffectConstAbiAvailable}",
    $"GameplayAbilities.available={gameplayEffectAvailable}",
    $"GameplayAbilities.skipReason={gameplayEffectSkipReason}",
    $"EnhancedInputTriggerEvents.bEnabled={inputTriggerEvents.RawEnabled}",
    $"EnhancedInputTriggerEvents.Mode={inputTriggerEvents.Mode}",
    $"EnhancedInputTriggerEvents.haze57EditorTarget={inputTriggerEventsEditorTarget}",
    $"EnhancedInputTriggerEvents.headerAvailable={inputTriggerEventsHeaderAvailable}",
    $"EnhancedInputTriggerEvents.available={inputTriggerEventsAvailable}",
    $"EnhancedInputTriggerEvents.skipReason={inputTriggerEventsSkipReason}",
    $"ActorBeginPlay.haze57Engine={IsHaze57Engine(engineDir)}",
    $"ActorBeginPlay.headerAvailable={actorBeginPlayHeaderAvailable}",
    $"ActorBeginPlay.available={actorBeginPlayAvailable}",
    $"ActorBeginPlay.skipReason={actorBeginPlaySkipReason}"
};
foreach (var module in modules)
{
    normalizedLines.Add($"{module}.bEnabled={moduleFacts[module].RawEnabled}");
    normalizedLines.Add($"{module}.Mode={moduleFacts[module].Mode}");
}
var normalizedConfig = string.Join("\n", normalizedLines) + "\n";
var configDigest = Sha256(Encoding.UTF8.GetBytes(normalizedConfig));
var templateDigestInput = string.Join("\n", templateFacts.Select(item => $"{item.Path}={item.Sha256}")) + "\n";
var templateDigest = Sha256(Encoding.UTF8.GetBytes(templateDigestInput));
var bridgeDigestInput = string.Join("\n", new[]
{
    $"sourceMode={BridgeSourceMode}", $"className={BridgeClassName}", $"classPath={BridgeClassPath}",
    $"nativeBaseClass={BridgeNativeBaseClass}", $"nativeBaseClassPath={BridgeNativeBaseClassPath}",
    $"method={BridgeMethod}", $"scriptMethod={BridgeScriptMethod}", $"canonicalSignature={BridgeCanonicalSignature}",
    $"commentTag={BridgeCommentTag}", $"owner={BridgeOwner}", $"module={BridgeModule}",
    $"provenance={BridgeProvenance}", $"fingerprint={BridgeFingerprint}",
    "decision=native-virtual-suffix", "reflectedCollision=false", "reason=fixed-template-uht-bootstrap",
    $"enhancedInputHeaderPath={p4aSources.EnhancedInputHeaderPath}", $"enhancedInputHeaderSha256={p4aSources.EnhancedInputHeaderSha256}",
    $"enhancedInputCppPath={p4aSources.EnhancedInputCppPath}", $"enhancedInputCppSha256={p4aSources.EnhancedInputCppSha256}",
    $"enhancedInputUserSettingsHeaderPath={p4aSources.EnhancedInputUserSettingsHeaderPath}", $"enhancedInputUserSettingsHeaderSha256={p4aSources.EnhancedInputUserSettingsHeaderSha256}",
    $"enhancedInputUserSettingsCppPath={p4aSources.EnhancedInputUserSettingsCppPath}", $"enhancedInputUserSettingsCppSha256={p4aSources.EnhancedInputUserSettingsCppSha256}",
    $"gameplayTagsHeaderPath={p4aSources.GameplayTagsHeaderPath}", $"gameplayTagsHeaderSha256={p4aSources.GameplayTagsHeaderSha256}",
    $"gameplayTagsCppPath={p4aSources.GameplayTagsCppPath}", $"gameplayTagsCppSha256={p4aSources.GameplayTagsCppSha256}"
}) + "\n";
var bridgeDigest = Sha256(Encoding.UTF8.GetBytes(bridgeDigestInput));
var outputDigest = Sha256(Encoding.UTF8.GetBytes(inlText));

var manifest = new JsonObject
{
    ["schemaVersion"] = SchemaVersion,
    ["toolVersion"] = ToolVersion,
    ["engineIdentity"] = EngineIdentity,
    ["bEnableAutoBind"] = globalEnabled,
    ["project"] = projectIdentity,
    ["target"] = target,
    ["platform"] = platform,
    ["configuration"] = configuration,
    ["commentTag"] = commentTag,
    ["engineTemplateOwner"] = EngineTemplateOwner,
    ["engineTemplateVersion"] = EngineTemplateVersion,
    ["engineTemplateAsEntry"] = EngineTemplateAsEntry,
    ["engineTemplateNativeSpecialization"] = EngineTemplateNativeSpecialization,
    ["generatedPaths"] = BuildEngineTemplateGeneratedPaths(engineTemplateSources),
    ["targetDataGeneratedPaths"] = BuildTargetDataGeneratedPaths(targetDataSources),
    ["p4aGeneratedPaths"] = BuildP4aGeneratedPaths(p4aSources),
    ["p4dInputTriggerEventsGeneratedPaths"] = BuildInputTriggerEventsGeneratedPaths(inputTriggerEventsSources),
    ["p4eActorBeginPlayGeneratedPaths"] = BuildActorBeginPlayGeneratedPaths(actorBeginPlaySources),
    ["gameplayEffectGeneratedPath"] = BuildGameplayEffectGeneratedPath(gameplayEffectSource),
    ["p4DualTargetSpecs"] = BuildP4DualTargetManifestSpecs(p4DualTargetSelection),
    ["templatesSha256"] = templateDigest,
    ["normalizedConfigSha256"] = configDigest,
    ["engineTemplate"] = new JsonObject
    {
        ["bEnabled"] = engineTemplate.RawEnabled,
        ["mode"] = engineTemplate.Mode,
        ["headerAvailable"] = engineTemplateHeaderAvailable,
        ["engineTemplateAvailable"] = engineTemplateAvailable,
        ["skipReason"] = engineTemplateSkipReason,
        ["header"] = engineTemplateHeader == null ? null : RelativeEnginePath(engineTemplateHeader, engineDir),
        ["headerSha256"] = engineTemplateHeader == null ? null : Sha256File(engineTemplateHeader),
        ["owner"] = EngineTemplateOwner,
        ["version"] = EngineTemplateVersion,
        ["asEntry"] = EngineTemplateAsEntry,
        ["asEntrySignature"] = EngineTemplateAsEntrySignature,
        ["nativeSpecialization"] = EngineTemplateNativeSpecialization,
        ["generatedPaths"] = BuildEngineTemplateGeneratedPaths(engineTemplateSources)
    },
    ["targetData"] = new JsonObject
    {
        ["module"] = TargetDataModule,
        ["family"] = TargetDataFamily,
        ["bEnabled"] = targetData.RawEnabled,
        ["mode"] = targetData.Mode,
        ["headerAvailable"] = targetDataHeaderAvailable,
        ["available"] = targetDataAvailable,
        ["skipReason"] = targetDataSkipReason,
        ["header"] = targetDataHeader == null ? null : RelativeEnginePath(targetDataHeader, engineDir),
        ["headerSha256"] = targetDataHeader == null ? null : Sha256File(targetDataHeader),
        ["owner"] = TargetDataOwner,
        ["version"] = TargetDataVersion,
        ["structBridge"] = new JsonObject
        {
            ["name"] = "FGameplayAbilityTargetData_Bridge",
            ["reflection"] = "native-only",
            ["reflectionSuppressed"] = true,
            ["reason"] = "uht-normalized-name-collision-with-reflected-carrier"
        },
        ["carrierBridge"] = new JsonObject
        {
            ["name"] = "UGameplayAbilityTargetData_Bridge",
            ["reflection"] = "reflected",
            ["reflectionSuppressed"] = false
        },
        ["emittedVirtuals"] = new JsonArray(new[]
        {
            JsonValue.Create("HasOrigin"),
            JsonValue.Create("GetOrigin"),
            JsonValue.Create("HasEndPoint"),
            JsonValue.Create("GetEndPoint"),
            JsonValue.Create("GetEndPointTransform"),
            JsonValue.Create("ToString")
        }),
        ["unsupported"] = new JsonArray(TargetDataUnsupported.Select(item => JsonValue.Create(item)).ToArray()),
        ["generatedPaths"] = BuildTargetDataGeneratedPaths(targetDataSources)
    },
    ["gameplayEffect"] = new JsonObject
    {
        ["module"] = GameplayEffectModule,
        ["owner"] = GameplayEffectOwner,
        ["version"] = GameplayEffectVersion,
        ["method"] = GameplayEffectMethod,
        ["declaration"] = GameplayEffectDeclaration,
        ["bEnabled"] = gameplayEffect.RawEnabled,
        ["mode"] = gameplayEffect.Mode,
        ["pluginAvailable"] = gameplayAbilitiesPlugin != null,
        ["headerAvailable"] = gameplayEffectHeader != null && gameplayEffectUIDataHeader != null,
        ["signatureAvailable"] = gameplayEffectSignatureAvailable,
        ["constAbiAvailable"] = gameplayEffectConstAbiAvailable,
        ["available"] = gameplayEffectAvailable,
        ["skipReason"] = gameplayEffectSkipReason,
        ["plugin"] = gameplayAbilitiesPlugin == null ? null : RelativeEnginePath(gameplayAbilitiesPlugin, engineDir),
        ["header"] = gameplayEffectHeader == null ? null : RelativeEnginePath(gameplayEffectHeader, engineDir),
        ["headerSha256"] = gameplayEffectHeader == null ? null : Sha256File(gameplayEffectHeader),
        ["generatedPath"] = gameplayEffectSource
    },
    ["p4dInputTriggerEvents"] = new JsonObject
    {
        ["editorOnly"] = true,
        ["engine"] = "Haze-5.7",
        ["module"] = InputTriggerEventsModule,
        ["owner"] = InputTriggerEventsOwner,
        ["method"] = "GetSupportedTriggerEvents",
        ["scriptMethod"] = "GetSupportedTriggerEvents_Native",
        ["declaration"] = "ETriggerEventsSupported GetSupportedTriggerEvents_Native() const",
        ["enum"] = "ETriggerEventsSupported",
        ["underlyingType"] = "uint8",
        ["validDWordRange"] = "0..7",
        ["bEnabled"] = inputTriggerEvents.RawEnabled,
        ["mode"] = inputTriggerEvents.Mode,
        ["haze57EditorTarget"] = inputTriggerEventsEditorTarget,
        ["headerAvailable"] = inputTriggerEventsHeaderAvailable,
        ["available"] = inputTriggerEventsAvailable,
        ["skipReason"] = inputTriggerEventsSkipReason,
        ["header"] = inputTriggerEventsHeader == null ? null : RelativeEnginePath(inputTriggerEventsHeader, engineDir),
        ["headerSha256"] = inputTriggerEventsHeader == null ? null : Sha256File(inputTriggerEventsHeader),
        ["provenance"] = InputTriggerEventsProvenance,
        ["fingerprint"] = InputTriggerEventsFingerprint,
        ["generatedPaths"] = BuildInputTriggerEventsGeneratedPaths(inputTriggerEventsSources)
    },
    ["p4eActorBeginPlay"] = new JsonObject
    {
        ["engine"] = "Haze-5.7",
        ["module"] = "Engine",
        ["owner"] = ActorBeginPlayOwner,
        ["method"] = "BeginPlay",
        ["scriptMethod"] = "BeginPlay_Native",
        ["declaration"] = "void BeginPlay_Native()",
        ["contract"] = "pre-native-game-world-only",
        ["bEnabled"] = engineTemplate.RawEnabled,
        ["mode"] = engineTemplate.Mode,
        ["haze57Engine"] = IsHaze57Engine(engineDir),
        ["headerAvailable"] = actorBeginPlayHeaderAvailable,
        ["available"] = actorBeginPlayAvailable,
        ["skipReason"] = actorBeginPlaySkipReason,
        ["header"] = actorBeginPlayHeader == null ? null : RelativeEnginePath(actorBeginPlayHeader, engineDir),
        ["headerSha256"] = actorBeginPlayHeader == null ? null : Sha256File(actorBeginPlayHeader),
        ["provenance"] = ActorBeginPlayProvenance,
        ["fingerprint"] = ActorBeginPlayFingerprint,
        ["childActorExcluded"] = true,
        ["generatedPaths"] = BuildActorBeginPlayGeneratedPaths(actorBeginPlaySources)
    },
    ["bridgeBootstrapSha256"] = bridgeDigest,
    ["templates"] = new JsonArray(templateFacts.Select(item => (JsonNode)new JsonObject
    {
        ["path"] = item.Path,
        ["sha256"] = item.Sha256
    }).ToArray()),
    ["modules"] = new JsonObject(modules.Select(module => new KeyValuePair<string, JsonNode?>(module, new JsonObject
    {
        ["bEnabled"] = moduleFacts[module].RawEnabled,
        ["mode"] = moduleFacts[module].Mode
    })).ToArray()),
    ["bridgeBootstrap"] = new JsonObject
    {
        ["sourceMode"] = BridgeSourceMode,
        ["className"] = BridgeClassName,
        ["classPath"] = BridgeClassPath,
        ["nativeBaseClass"] = BridgeNativeBaseClass,
        ["nativeBaseClassPath"] = BridgeNativeBaseClassPath,
        ["method"] = BridgeMethod,
        ["scriptMethod"] = BridgeScriptMethod,
        ["canonicalSignature"] = BridgeCanonicalSignature,
        ["commentTag"] = BridgeCommentTag,
        ["owner"] = BridgeOwner,
        ["module"] = BridgeModule,
        ["provenance"] = BridgeProvenance,
        ["fingerprint"] = BridgeFingerprint,
        ["decision"] = "native-virtual-suffix",
        ["reflectedCollision"] = false,
        ["reason"] = "public-native-virtual-fixed-template-bootstrap",
        ["generatedPaths"] = BuildP4aGeneratedPaths(p4aSources)
    },
    ["enhancedInputUserSettingsBridge"] = new JsonObject
    {
        ["sourceMode"] = BridgeSourceMode,
        ["className"] = EnhancedInputUserSettingsBridgeClassName,
        ["classPath"] = EnhancedInputUserSettingsBridgeClassPath,
        ["nativeBaseClass"] = EnhancedInputUserSettingsNativeBaseClass,
        ["nativeBaseClassPath"] = EnhancedInputUserSettingsNativeBaseClassPath,
        ["method"] = EnhancedInputUserSettingsBridgeMethod,
        ["scriptMethod"] = EnhancedInputUserSettingsBridgeScriptMethod,
        ["canonicalSignature"] = BridgeCanonicalSignature,
        ["commentTag"] = BridgeCommentTag,
        ["owner"] = EnhancedInputUserSettingsBridgeOwner,
        ["module"] = BridgeModule,
        ["provenance"] = EnhancedInputUserSettingsBridgeProvenance,
        ["fingerprint"] = EnhancedInputUserSettingsBridgeFingerprint,
        ["decision"] = "native-virtual-suffix",
        ["reflectedCollision"] = false,
        ["reason"] = "public-native-virtual-fixed-template-bootstrap",
        ["generatedPaths"] = BuildP4aGeneratedPaths(p4aSources)
    },
    ["output"] = new JsonObject
    {
        ["file"] = "AutoBindGeneratedShards.inl",
        ["sha256"] = outputDigest
    }
};
var manifestJson = manifest.ToJsonString(new JsonSerializerOptions { WriteIndented = false }) + "\n";
var stamp = string.Join("\n", new[]
{
    $"schemaVersion={SchemaVersion}", $"toolVersion={ToolVersion}",
    $"engineIdentity={EngineIdentity}", $"project={projectIdentity}",
    $"target={target}", $"platform={platform}", $"configuration={configuration}",
    $"commentTag={commentTag}", $"templatesSha256={templateDigest}",
    $"normalizedConfigSha256={configDigest}", $"bridgeBootstrapSha256={bridgeDigest}", $"outputSha256={outputDigest}",
    $"enhancedPlayerInputHeaderAvailable={enhancedPlayerInputHeader != null}", $"enhancedPlayerInputAvailable={enhancedPlayerInputAvailable}",
    $"enhancedInputUserSettingsHeaderAvailable={enhancedInputUserSettingsHeader != null}", $"enhancedInputUserSettingsAvailable={enhancedInputUserSettingsAvailable}",
    $"engineTemplateHeaderAvailable={engineTemplateHeaderAvailable}", $"engineTemplateAvailable={engineTemplateAvailable}",
    $"engineTemplateSkipReason={engineTemplateSkipReason}", $"engineTemplateOwner={EngineTemplateOwner}",
    $"engineTemplateVersion={EngineTemplateVersion}", $"engineTemplateAsEntry={EngineTemplateAsEntry}",
    $"engineTemplateAsEntrySignature={EngineTemplateAsEntrySignature}",
    $"engineTemplateNativeSpecialization={EngineTemplateNativeSpecialization}",
    $"engineTemplateHeaderSha256={(engineTemplateHeader == null ? "" : Sha256File(engineTemplateHeader))}",
    $"targetDataModule={TargetDataModule}", $"targetDataFamily={TargetDataFamily}",
    $"targetDataHeaderAvailable={targetDataHeaderAvailable}", $"targetDataAvailable={targetDataAvailable}",
    $"targetDataSkipReason={targetDataSkipReason}", $"targetDataOwner={TargetDataOwner}",
    $"targetDataVersion={TargetDataVersion}",
    $"targetDataHeaderSha256={(targetDataHeader == null ? "" : Sha256File(targetDataHeader))}",
    $"gameplayEffectConfigEnabled={gameplayEffect.RawEnabled}",
    $"gameplayEffectConfigMode={gameplayEffect.Mode}",
    $"gameplayEffectOwner={GameplayEffectOwner}", $"gameplayEffectVersion={GameplayEffectVersion}",
    $"gameplayEffectMethod={GameplayEffectMethod}", $"gameplayEffectDeclaration={GameplayEffectDeclaration}",
    $"gameplayEffectAvailable={gameplayEffectAvailable}", $"gameplayEffectSkipReason={gameplayEffectSkipReason}",
    $"gameplayEffectGeneratedPath={gameplayEffectSource}",
    $"gameplayEffectPluginAvailable={gameplayAbilitiesPlugin != null}",
    $"gameplayEffectSignatureAvailable={gameplayEffectSignatureAvailable}",
    $"gameplayEffectConstAbiAvailable={gameplayEffectConstAbiAvailable}",
    $"inputTriggerEventsConfigEnabled={inputTriggerEvents.RawEnabled}",
    $"inputTriggerEventsConfigMode={inputTriggerEvents.Mode}",
    $"inputTriggerEventsHaze57EditorTarget={inputTriggerEventsEditorTarget}",
    $"inputTriggerEventsHeaderAvailable={inputTriggerEventsHeaderAvailable}",
    $"inputTriggerEventsAvailable={inputTriggerEventsAvailable}",
    $"inputTriggerEventsSkipReason={inputTriggerEventsSkipReason}",
    $"inputTriggerEventsHeaderSha256={(inputTriggerEventsHeader == null ? "" : Sha256File(inputTriggerEventsHeader))}",
    $"inputTriggerEventsProvenance={InputTriggerEventsProvenance}",
    $"inputTriggerEventsFingerprint={InputTriggerEventsFingerprint}"
}) + "\n";
WriteAtomic(Path.Combine(outputDir, "AutoBindGeneratedShards.inl"), inlText);
WriteAtomic(Path.Combine(outputDir, "AutoBindGenerated.manifest.json"), manifestJson);
WriteAtomic(Path.Combine(outputDir, "AutoBindGenerated.stamp"), stamp);
var stableDispatcherPath = Path.GetFullPath(Path.Combine(pluginDir, StableDispatcherRelativePath.Replace('/', Path.DirectorySeparatorChar)));
if (!IsUnder(stableDispatcherPath, pluginDir)) Fail("stable generated dispatcher escapes PluginDir");
var stableDispatcherDirectory = Path.GetDirectoryName(stableDispatcherPath) ?? FailPath("stable generated dispatcher directory is unavailable");
if (File.Exists(stableDispatcherDirectory)) Fail("stable generated dispatcher directory is a file");
Directory.CreateDirectory(stableDispatcherDirectory);
WriteAtomic(stableDispatcherPath, inlText);
Console.WriteLine($"AngelscriptAutoBind generated {outputDir}");
return;

static Dictionary<string, string> ParseArguments(string[] args)
{
    var result = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
    for (var index = 0; index < args.Length; index++)
    {
        var key = args[index].TrimStart('-');
        if (key.Length == 0 || index + 1 >= args.Length || args[index + 1].StartsWith('-')) Fail("all host options require values");
        if (!new[] { "EngineDir", "PluginDir", "ProjectFile", "Target", "TargetType", "Platform", "Configuration", "OutputRoot", "SourceRoot", "ModuleName", "SelectedModules", "ActiveModules", "CommentTag" }.Contains(key, StringComparer.OrdinalIgnoreCase)) Fail($"unknown host option: {args[index]}");
        if (!result.TryAdd(key, args[++index])) Fail($"duplicate host option: {key}");
    }
    return result;
}

static string Required(IReadOnlyDictionary<string, string> values, string key) => values.TryGetValue(key, out var value) && value.Length != 0 ? value : FailPath($"required host option/configuration is missing: {key}");
static string FullPath(string path, string label)
{
    if (string.IsNullOrWhiteSpace(path) || !Path.IsPathRooted(path)) Fail($"{label} must be an explicit absolute path");
    try { return Path.GetFullPath(path); } catch { Fail($"{label} is not a valid path"); return string.Empty; }
}
static string SafeIdentity(string value, string label) => !string.IsNullOrWhiteSpace(value) && value.All(character => char.IsLetterOrDigit(character) || character is '_' or '.' or '-') ? value : FailPath($"{label} contains unsupported path characters");
static bool IsUnder(string child, string parent)
{
    var childFull = Path.GetFullPath(child).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
    var parentFull = Path.GetFullPath(parent).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
    return childFull.StartsWith(parentFull + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);
}
static string RenderGeneratedTemplate(
    string pluginDir,
    string relativePath,
    string commentTag,
    string owner,
    string version)
{
    var fullPath = Path.GetFullPath(Path.Combine(pluginDir, relativePath.Replace('/', Path.DirectorySeparatorChar)));
    if (!IsUnder(fullPath, pluginDir) || !File.Exists(fullPath))
        Fail($"required generated template is missing: {relativePath}");
    var text = File.ReadAllText(fullPath);
    foreach (var placeholder in new[]
    {
        "__ASAB_GENERATED_COMMENT_TAG__", "__ASAB_GENERATED_OWNER__", "__ASAB_GENERATED_VERSION__"
    })
    {
        if (!text.Contains(placeholder, StringComparison.Ordinal))
            Fail($"generated template is missing placeholder '{placeholder}': {relativePath}");
    }
    if (relativePath == EnhancedInputBridgeHeaderTemplateRelativePath || relativePath == EnhancedInputBridgeCppTemplateRelativePath)
        text = RenderOwnedTargets(text, "UEnhancedPlayerInput_Bridge", "UEnhancedPlayerInput", "SubmitPlayerInputBinding", OwnedTargetEmitter.PlayerInput);
    if (relativePath == EnhancedInputUserSettingsBridgeHeaderTemplateRelativePath || relativePath == EnhancedInputUserSettingsBridgeCppTemplateRelativePath)
        text = RenderOwnedTargets(text, "UEnhancedInputUserSettings_Bridge", "UEnhancedInputUserSettings", "SubmitUserSettingsBinding", OwnedTargetEmitter.UserSettings);
    if (relativePath == AbilityHeaderTemplateRelativePath || relativePath == AbilityCppTemplateRelativePath)
        text = RenderOwnedTargets(text, "UGameplayAbility_Bridge", "UGameplayAbility", "SubmitAbilityBinding", OwnedTargetEmitter.GameplayAbility);
    if (relativePath == AnimInstanceHeaderTemplateRelativePath || relativePath == AnimInstanceCppTemplateRelativePath)
        text = RenderOwnedTargets(text, "UAnimInstance_Bridge", "UAnimInstance", "SubmitAnimInstanceBinding", OwnedTargetEmitter.AnimInstance);
    return text.Replace("__ASAB_GENERATED_COMMENT_TAG__", commentTag, StringComparison.Ordinal)
        .Replace("__ASAB_GENERATED_OWNER__", owner, StringComparison.Ordinal)
        .Replace("__ASAB_GENERATED_VERSION__", version, StringComparison.Ordinal);
}
static string RenderOwnedTargets(string template, string bridge, string native, string submission, OwnedTargetEmitter.Target[] targets)
{
    return template.Replace("__ASAB_TARGET_DECLARATIONS__", OwnedTargetEmitter.Declarations(targets), StringComparison.Ordinal)
        .Replace("__ASAB_TARGET_MEMBERS__", OwnedTargetEmitter.Members(targets), StringComparison.Ordinal)
        .Replace("__ASAB_TARGET_DEFINITIONS__", OwnedTargetEmitter.Definitions(bridge, native, submission, targets), StringComparison.Ordinal);
}

static P4DualTargetSelection SelectP4DualTargets(
    bool enhancedPlayerInputAvailable,
    bool enhancedInputUserSettingsAvailable,
    bool gameplayAbilityTargetDataAvailable)
{
    // This is deliberately a closed P4 selector, not a type discovery or
    // generic emission surface. Its exact ids, version, and sort keys are
    // checked before either declared target is materialized.
    var specs = new[]
    {
        new P4DualTargetSpec(P4DualTargetEnhancedInputOverridesId, P4DualTargetSpecVersion, 0, true),
        new P4DualTargetSpec(P4DualTargetGameplayAbilityTargetDataId, P4DualTargetSpecVersion, 1, true)
    };
    var requiredIds = new[]
    {
        P4DualTargetEnhancedInputOverridesId,
        P4DualTargetGameplayAbilityTargetDataId
    };
    if (specs.Length != requiredIds.Length)
        Fail("P4 dual-target spec set must contain exactly the two declared groups");
    if (specs.Any(spec => !requiredIds.Contains(spec.Id, StringComparer.Ordinal)))
        Fail("P4 dual-target spec set contains an unknown group");
    if (specs.GroupBy(spec => spec.Id, StringComparer.Ordinal).Any(group => group.Count() != 1))
        Fail("P4 dual-target spec set contains a duplicate id");
    foreach (var requiredId in requiredIds)
    {
        if (!specs.Any(spec => spec.Required && spec.Id.Equals(requiredId, StringComparison.Ordinal)))
            Fail($"P4 dual-target spec set is missing required group: {requiredId}");
    }

    var ordered = specs.OrderBy(spec => spec.SortOrder).ThenBy(spec => spec.Id, StringComparer.Ordinal).ToArray();
    for (var index = 0; index < requiredIds.Length; index++)
    {
        var spec = ordered[index];
        if (!spec.Version.Equals(P4DualTargetSpecVersion, StringComparison.Ordinal)
            || spec.SortOrder != index
            || !spec.Id.Equals(requiredIds[index], StringComparison.Ordinal))
        {
            Fail("P4 dual-target spec ordering or version changed");
        }
    }

    if (enhancedPlayerInputAvailable != enhancedInputUserSettingsAvailable)
    {
        Fail("P4 enhanced-input-overrides pair availability mismatch; atomic spec requires both pairs to agree");
    }

    // This spec owns two pairs as one availability decision. Both are
    // materialized when available; the existing all-off paths clean both.
    return new(
        new P4EnhancedInputOverridesMaterialization(
            ordered[0],
            enhancedPlayerInputAvailable,
            enhancedInputUserSettingsAvailable),
        new P4GameplayAbilityTargetDataMaterialization(
            ordered[1],
            gameplayAbilityTargetDataAvailable));
}
static JsonArray BuildP4DualTargetManifestSpecs(P4DualTargetSelection selection)
{
    var enhancedInput = selection.EnhancedInputOverrides;
    var targetData = selection.GameplayAbilityTargetData;
    RequireP4DualTargetSpec(enhancedInput.Spec, P4DualTargetEnhancedInputOverridesId, 0);
    RequireP4DualTargetSpec(targetData.Spec, P4DualTargetGameplayAbilityTargetDataId, 1);
    return new JsonArray(
        new JsonObject
        {
            ["id"] = enhancedInput.Spec.Id,
            ["version"] = enhancedInput.Spec.Version,
            ["sortOrder"] = enhancedInput.Spec.SortOrder,
            ["required"] = enhancedInput.Spec.Required,
            ["available"] = enhancedInput.Available,
            ["materialized"] = enhancedInput.Available,
            ["dispatch"] = "SyncP4aSources",
            ["skipReason"] = enhancedInput.Available ? "none" : "enhanced-input-pairs-unavailable",
            ["enhancedPlayerInputPairAvailable"] = enhancedInput.EnhancedPlayerInputAvailable,
            ["enhancedInputUserSettingsPairAvailable"] = enhancedInput.EnhancedInputUserSettingsAvailable
        },
        new JsonObject
        {
            ["id"] = targetData.Spec.Id,
            ["version"] = targetData.Spec.Version,
            ["sortOrder"] = targetData.Spec.SortOrder,
            ["required"] = targetData.Spec.Required,
            ["available"] = targetData.Available,
            ["materialized"] = targetData.Available,
            ["dispatch"] = "SyncTargetDataSources",
            ["skipReason"] = targetData.Available ? "none" : "target-data-unavailable"
        });
}
static void RequireP4DualTargetSpec(P4DualTargetSpec spec, string expectedId, int expectedSortOrder)
{
    if (!spec.Required
        || !spec.Id.Equals(expectedId, StringComparison.Ordinal)
        || !spec.Version.Equals(P4DualTargetSpecVersion, StringComparison.Ordinal)
        || spec.SortOrder != expectedSortOrder)
    {
        Fail($"P4 dual-target materialization spec mismatch: {expectedId}");
    }
}
static P4aSources SyncP4aSources(
    string pluginDir,
    P4EnhancedInputOverridesMaterialization enhancedInputOverrides,
    bool gameplayTagsAvailable,
    string commentTag)
{
    RequireP4DualTargetSpec(enhancedInputOverrides.Spec, P4DualTargetEnhancedInputOverridesId, 0);
    if (enhancedInputOverrides.EnhancedPlayerInputAvailable != enhancedInputOverrides.EnhancedInputUserSettingsAvailable)
        Fail("P4 enhanced-input-overrides pair availability mismatch; refusing partial materialization");
    var enhancedHeader = Path.Combine(pluginDir, EnhancedInputBridgeHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var enhancedCpp = Path.Combine(pluginDir, EnhancedInputBridgeCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var enhancedInputUserSettingsHeader = Path.Combine(pluginDir, EnhancedInputUserSettingsBridgeHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var enhancedInputUserSettingsCpp = Path.Combine(pluginDir, EnhancedInputUserSettingsBridgeCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var tagsHeader = Path.Combine(pluginDir, GameplayTagsBridgeHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var tagsCpp = Path.Combine(pluginDir, GameplayTagsBridgeCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    SyncOwnedPair(
        pluginDir,
        enhancedHeader, enhancedCpp, enhancedInputOverrides.Available,
        RenderGeneratedTemplate(pluginDir, EnhancedInputBridgeHeaderTemplateRelativePath, commentTag, EnhancedInputBridgeOwner, BridgeVersion),
        RenderGeneratedTemplate(pluginDir, EnhancedInputBridgeCppTemplateRelativePath, commentTag, EnhancedInputBridgeOwner, BridgeVersion),
        commentTag, EnhancedInputBridgeOwner, BridgeVersion, "ASAB_GENERATED");
    SyncOwnedPair(
        pluginDir,
        enhancedInputUserSettingsHeader, enhancedInputUserSettingsCpp, enhancedInputOverrides.Available,
        RenderGeneratedTemplate(pluginDir, EnhancedInputUserSettingsBridgeHeaderTemplateRelativePath, commentTag, EnhancedInputUserSettingsBridgeOwner, BridgeVersion),
        RenderGeneratedTemplate(pluginDir, EnhancedInputUserSettingsBridgeCppTemplateRelativePath, commentTag, EnhancedInputUserSettingsBridgeOwner, BridgeVersion),
        commentTag, EnhancedInputUserSettingsBridgeOwner, BridgeVersion, "ASAB_GENERATED");
    SyncOwnedPair(
        pluginDir,
        tagsHeader, tagsCpp, gameplayTagsAvailable,
        RenderGeneratedTemplate(pluginDir, GameplayTagsBridgeHeaderTemplateRelativePath, commentTag, GameplayTagsBridgeOwner, BridgeVersion),
        RenderGeneratedTemplate(pluginDir, GameplayTagsBridgeCppTemplateRelativePath, commentTag, GameplayTagsBridgeOwner, BridgeVersion),
        commentTag, GameplayTagsBridgeOwner, BridgeVersion, "ASAB_GENERATED");
    return new(
        EnhancedInputBridgeHeaderRelativePath, EnhancedInputBridgeCppRelativePath,
        EnhancedInputUserSettingsBridgeHeaderRelativePath, EnhancedInputUserSettingsBridgeCppRelativePath,
        GameplayTagsBridgeHeaderRelativePath, GameplayTagsBridgeCppRelativePath,
        File.Exists(enhancedHeader) ? Sha256File(enhancedHeader) : null,
        File.Exists(enhancedCpp) ? Sha256File(enhancedCpp) : null,
        File.Exists(enhancedInputUserSettingsHeader) ? Sha256File(enhancedInputUserSettingsHeader) : null,
        File.Exists(enhancedInputUserSettingsCpp) ? Sha256File(enhancedInputUserSettingsCpp) : null,
        File.Exists(tagsHeader) ? Sha256File(tagsHeader) : null,
        File.Exists(tagsCpp) ? Sha256File(tagsCpp) : null);
}
static void SyncOwnedPair(
    string pluginDir,
    string headerPath,
    string cppPath,
    bool available,
    string headerText,
    string cppText,
    string commentTag,
    string owner,
    string version,
    string markerPrefix)
{
    var headerPresent = File.Exists(headerPath);
    var cppPresent = File.Exists(cppPath);
    if (headerPresent != cppPresent)
        Fail($"generated source group is incomplete: {Path.GetFileName(headerPath)}");
    foreach (var path in new[] { headerPath, cppPath })
    {
        if (File.Exists(path) && !HasOwnedMarker(path, commentTag, owner, version, markerPrefix))
            Fail($"generated source is not owned by the fixed surface: {Path.GetFileName(path)}");
    }
    if (available)
    {
        WriteOwnedGroupAtomic(pluginDir, (headerPath, headerText), (cppPath, cppText));
    }
    else if (headerPresent)
    {
        RemoveOwnedGroupAtomic(pluginDir, headerPath, cppPath);
    }
}
static bool HasOwnedMarker(string path, string commentTag, string owner, string version, string prefix)
{
    var lines = File.ReadAllText(path).Replace("\r\n", "\n", StringComparison.Ordinal).Split('\n');
    return lines.Contains($"// {commentTag}", StringComparer.Ordinal)
        && lines.Contains($"// {prefix}_OWNER={owner}", StringComparer.Ordinal)
        && lines.Contains($"// {prefix}_VERSION={version}", StringComparer.Ordinal);
}
static void WriteOwnedGroupAtomic(string pluginDir, params (string Path, string Text)[] group)
{
    var transaction = CreateOwnedGroupTransaction(pluginDir, group.Select(item => (item.Path, (string?)item.Text)).ToArray());
    ApplyOwnedGroupTransaction(pluginDir, transaction, useNewState: true);
}
static void RemoveOwnedGroupAtomic(string pluginDir, params string[] paths)
{
    var transaction = CreateOwnedGroupTransaction(pluginDir, paths.Select(path => (path, (string?)null)).ToArray());
    ApplyOwnedGroupTransaction(pluginDir, transaction, useNewState: true);
}
static GroupTransactionJournal CreateOwnedGroupTransaction(string pluginDir, (string Path, string? Text)[] group)
{
    var transactionDirectory = GroupTransactionDirectory(pluginDir);
    if (Directory.Exists(transactionDirectory) || File.Exists(transactionDirectory))
        Fail("generated group transaction requires recovery before another group can change");
    if (group.Length == 0 || group.Length > 3)
        Fail("generated source group size is outside the fixed transaction contract");
    var oldPresentCount = group.Count(item => File.Exists(item.Path));
    if (oldPresentCount != 0 && oldPresentCount != group.Length)
        Fail("generated source group is incomplete; refusing an unrecoverable transition");

    var entries = new List<GroupTransactionEntry>();
    for (var index = 0; index < group.Length; index++)
    {
        var (path, text) = group[index];
        var relative = ValidateOwnedGroupPath(pluginDir, path);
        if (entries.Any(entry => entry.Path.Equals(relative, StringComparison.OrdinalIgnoreCase)))
            Fail("generated source group contains a duplicate path");
        entries.Add(new(relative, File.Exists(path) ? Sha256File(path) : null, text == null ? null : Sha256(Encoding.UTF8.GetBytes(text))));
    }

    try
    {
        Directory.CreateDirectory(transactionDirectory);
        Directory.CreateDirectory(Path.Combine(transactionDirectory, "old"));
        Directory.CreateDirectory(Path.Combine(transactionDirectory, "new"));
        for (var index = 0; index < group.Length; index++)
        {
            var (path, text) = group[index];
            if (entries[index].OldSha256 != null)
                CopyDurable(path, Path.Combine(transactionDirectory, "old", index.ToString(System.Globalization.CultureInfo.InvariantCulture)));
            if (text != null)
                WriteDurableText(Path.Combine(transactionDirectory, "new", index.ToString(System.Globalization.CultureInfo.InvariantCulture)), text);
        }
        var journal = new GroupTransactionJournal(1, "prepared", entries);
        WriteDurableText(Path.Combine(transactionDirectory, GroupTransactionManifestName), JsonSerializer.Serialize(journal));
        return journal;
    }
    catch
    {
        // A partially written journal is intentionally retained and rejected by
        // the next preflight; deleting unknown partial state would hide damage.
        Fail("could not prepare the recoverable generated source group transaction");
        return new GroupTransactionJournal(0, string.Empty, new List<GroupTransactionEntry>());
    }
}
static void ApplyOwnedGroupTransaction(string pluginDir, GroupTransactionJournal journal, bool useNewState)
{
    var transactionDirectory = GroupTransactionDirectory(pluginDir);
    try
    {
        var applying = journal with { Phase = useNewState ? "applying" : "restoring" };
        WriteDurableText(Path.Combine(transactionDirectory, GroupTransactionManifestName), JsonSerializer.Serialize(applying));
        MaterializeOwnedGroupState(pluginDir, transactionDirectory, applying, useNewState);
        VerifyOwnedGroupState(pluginDir, applying, useNewState);
        DeleteOwnedGroupTransaction(pluginDir, transactionDirectory, applying);
    }
    catch
    {
        // The durable journal chooses a deterministic recovery state. A later
        // host run either completes that state or rejects an invalid journal.
        Fail("could not materialize a complete generated source group; recovery is required");
    }
}
static void RecoverOwnedGroupTransaction(string pluginDir)
{
    var transactionDirectory = GroupTransactionDirectory(pluginDir);
    if (!Directory.Exists(transactionDirectory))
    {
        if (File.Exists(transactionDirectory)) Fail("generated group transaction root is a file");
        return;
    }
    try
    {
        var manifestPath = Path.Combine(transactionDirectory, GroupTransactionManifestName);
        var journal = JsonSerializer.Deserialize<GroupTransactionJournal>(File.ReadAllText(manifestPath))
            ?? throw new InvalidDataException();
        ValidateOwnedGroupTransaction(pluginDir, transactionDirectory, journal, requirePayload: false);
        var useNewState = journal.Phase is "applying";
        if (journal.Phase is not "prepared" and not "restoring" and not "applying")
            throw new InvalidDataException();
        if (OwnedGroupStateMatches(pluginDir, journal, useNewState))
        {
            DeleteOwnedGroupTransaction(pluginDir, transactionDirectory, journal);
            return;
        }
        ValidateOwnedGroupTransaction(pluginDir, transactionDirectory, journal, requirePayload: true);
        MaterializeOwnedGroupState(pluginDir, transactionDirectory, journal, useNewState);
        VerifyOwnedGroupState(pluginDir, journal, useNewState);
        DeleteOwnedGroupTransaction(pluginDir, transactionDirectory, journal);
    }
    catch
    {
        Fail("generated source group journal is invalid or cannot be recovered");
    }
}
static string GroupTransactionDirectory(string pluginDir)
{
    var directory = Path.GetFullPath(Path.Combine(pluginDir, GroupTransactionRelativePath.Replace('/', Path.DirectorySeparatorChar)));
    return IsUnder(directory, pluginDir) ? directory : FailPath("generated group transaction escapes PluginDir");
}
static string ValidateOwnedGroupPath(string pluginDir, string path)
{
    var fullPath = Path.GetFullPath(path);
    var relative = Path.GetRelativePath(pluginDir, fullPath).Replace('\\', '/');
    if (!IsUnder(fullPath, pluginDir) || !IsKnownGeneratedEntityPath(relative))
        Fail($"generated source group path is outside the closed fixed spec: {relative}");
    return relative;
}
static bool IsKnownGeneratedEntityPath(string relative) => new[]
{
    AbilityHeaderRelativePath, AbilityCppRelativePath,
    AnimInstanceHeaderRelativePath, AnimInstanceCppRelativePath,
    EnhancedInputBridgeHeaderRelativePath, EnhancedInputBridgeCppRelativePath,
    EnhancedInputUserSettingsBridgeHeaderRelativePath, EnhancedInputUserSettingsBridgeCppRelativePath,
    GameplayTagsBridgeHeaderRelativePath, GameplayTagsBridgeCppRelativePath,
    TargetDataHeaderRelativePath, TargetDataCppRelativePath, TargetDataFixtureRelativePath,
    GameplayEffectSourceRelativePath, EngineTemplateHeaderRelativePath, EngineTemplateCppRelativePath,
    InputTriggerEventsHeaderRelativePath, InputTriggerEventsCppRelativePath, InputTriggerEventsFixtureRelativePath,
    ActorBeginPlayHeaderRelativePath, ActorBeginPlayCppRelativePath, ActorBeginPlayFixtureRelativePath
}.Contains(relative, StringComparer.OrdinalIgnoreCase);
static void ValidateOwnedGroupTransaction(string pluginDir, string transactionDirectory, GroupTransactionJournal journal, bool requirePayload = true)
{
    if (journal.Schema != 1 || journal.Entries is null || journal.Entries.Count is < 1 or > 3)
        throw new InvalidDataException();
    var allowedFiles = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { GroupTransactionManifestName };
    for (var index = 0; index < journal.Entries.Count; index++)
    {
        var entry = journal.Entries[index];
        var path = Path.Combine(pluginDir, entry.Path.Replace('/', Path.DirectorySeparatorChar));
        if (string.IsNullOrWhiteSpace(entry.Path) || ValidateOwnedGroupPath(pluginDir, path) != entry.Path
            || journal.Entries.Count(other => other.Path.Equals(entry.Path, StringComparison.OrdinalIgnoreCase)) != 1)
            throw new InvalidDataException();
        if (entry.OldSha256 != null)
        {
            var backup = Path.Combine(transactionDirectory, "old", index.ToString(System.Globalization.CultureInfo.InvariantCulture));
            if (File.Exists(backup) && Sha256File(backup) != entry.OldSha256) throw new InvalidDataException();
            if (requirePayload && !File.Exists(backup)) throw new InvalidDataException();
            allowedFiles.Add($"old/{index}");
        }
        if (entry.NewSha256 != null)
        {
            var next = Path.Combine(transactionDirectory, "new", index.ToString(System.Globalization.CultureInfo.InvariantCulture));
            if (File.Exists(next) && Sha256File(next) != entry.NewSha256) throw new InvalidDataException();
            if (requirePayload && !File.Exists(next)) throw new InvalidDataException();
            allowedFiles.Add($"new/{index}");
        }
    }
    var actualFiles = Directory.EnumerateFiles(transactionDirectory, "*", SearchOption.AllDirectories)
        .Select(path => Path.GetRelativePath(transactionDirectory, path).Replace('\\', '/')).ToHashSet(StringComparer.OrdinalIgnoreCase);
    var actualDirectories = Directory.EnumerateDirectories(transactionDirectory, "*", SearchOption.AllDirectories)
        .Select(path => Path.GetRelativePath(transactionDirectory, path).Replace('\\', '/')).ToHashSet(StringComparer.OrdinalIgnoreCase);
    if (!actualFiles.IsSubsetOf(allowedFiles)
        || !actualDirectories.IsSubsetOf(new[] { "old", "new" }))
        throw new InvalidDataException();
}
static void MaterializeOwnedGroupState(string pluginDir, string transactionDirectory, GroupTransactionJournal journal, bool useNewState)
{
    for (var index = 0; index < journal.Entries.Count; index++)
    {
        var entry = journal.Entries[index];
        var destination = Path.Combine(pluginDir, entry.Path.Replace('/', Path.DirectorySeparatorChar));
        var expectedDigest = useNewState ? entry.NewSha256 : entry.OldSha256;
        var stage = destination + ".asab-group-stage";
        if (File.Exists(stage)) File.Delete(stage);
        if (expectedDigest == null)
        {
            if (File.Exists(destination)) File.Delete(destination);
            continue;
        }
        var source = Path.Combine(transactionDirectory, useNewState ? "new" : "old", index.ToString(System.Globalization.CultureInfo.InvariantCulture));
        var directory = Path.GetDirectoryName(destination) ?? throw new InvalidDataException();
        if (File.Exists(directory)) throw new InvalidDataException();
        Directory.CreateDirectory(directory);
        CopyDurable(source, stage);
        if (File.Exists(destination)) File.Replace(stage, destination, null);
        else File.Move(stage, destination);
    }
}
static void VerifyOwnedGroupState(string pluginDir, GroupTransactionJournal journal, bool useNewState)
{
    if (!OwnedGroupStateMatches(pluginDir, journal, useNewState))
        throw new InvalidDataException();
}
static bool OwnedGroupStateMatches(string pluginDir, GroupTransactionJournal journal, bool useNewState)
{
    foreach (var entry in journal.Entries)
    {
        var path = Path.Combine(pluginDir, entry.Path.Replace('/', Path.DirectorySeparatorChar));
        var expectedDigest = useNewState ? entry.NewSha256 : entry.OldSha256;
        if (expectedDigest == null ? File.Exists(path) : !File.Exists(path) || Sha256File(path) != expectedDigest)
            return false;
    }
    return true;
}
static void DeleteOwnedGroupTransaction(string pluginDir, string transactionDirectory, GroupTransactionJournal journal)
{
    ValidateOwnedGroupTransaction(pluginDir, transactionDirectory, journal, requirePayload: false);
    foreach (var file in Directory.EnumerateFiles(transactionDirectory, "*", SearchOption.AllDirectories).ToArray().OrderByDescending(path => path.Length))
        File.Delete(file);
    foreach (var directory in Directory.EnumerateDirectories(transactionDirectory, "*", SearchOption.AllDirectories).ToArray().OrderByDescending(path => path.Length))
        Directory.Delete(directory);
    Directory.Delete(transactionDirectory);
}
static void CopyDurable(string source, string destination)
{
    using var input = new FileStream(source, FileMode.Open, FileAccess.Read, FileShare.Read);
    using var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None);
    input.CopyTo(output);
    output.Flush(true);
}
static void WriteDurableText(string path, string text)
{
    using var output = new FileStream(path, FileMode.Create, FileAccess.Write, FileShare.None);
    using var writer = new StreamWriter(output, new UTF8Encoding(false), 1024, leaveOpen: true);
    writer.Write(text);
    writer.Flush();
    output.Flush(true);
}
static EngineTemplateSources SyncEngineTemplateSources(string pluginDir, bool available, string commentTag)
{
    var headerPath = Path.Combine(pluginDir, EngineTemplateHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var cppPath = Path.Combine(pluginDir, EngineTemplateCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var publicGeneratedDirectory = Path.GetDirectoryName(headerPath) ?? FailPath("Engine template public generated directory is unavailable");
    var privateGeneratedDirectory = Path.GetDirectoryName(cppPath) ?? FailPath("Engine template private generated directory is unavailable");
    foreach (var path in new[] { headerPath, cppPath })
    {
        if (File.Exists(path) && !HasOwnedMarker(path, commentTag, EngineTemplateOwner, EngineTemplateVersion, "ASAB_ENGINE_TEMPLATE"))
            Fail($"existing Engine template source is not owned by {EngineTemplateOwner}: {Path.GetRelativePath(pluginDir, path).Replace('\\', '/')}");
    }

    if (available)
    {
        WriteOwnedGroupAtomic(pluginDir, (headerPath, BuildEngineTemplateHeader(commentTag)), (cppPath, BuildEngineTemplateCpp(commentTag)));
    }
    else
    {
        RemoveOwnedGroupAtomic(pluginDir, headerPath, cppPath);
    }

    return new(
        EngineTemplateHeaderRelativePath,
        EngineTemplateCppRelativePath,
        File.Exists(headerPath),
        File.Exists(headerPath) ? Sha256File(headerPath) : null,
        File.Exists(cppPath) ? Sha256File(cppPath) : null);
}
static TargetDataSources SyncTargetDataSources(
    string pluginDir,
    P4GameplayAbilityTargetDataMaterialization targetData,
    string headerText,
    string cppText,
    string fixtureText,
    string commentTag)
{
    RequireP4DualTargetSpec(targetData.Spec, P4DualTargetGameplayAbilityTargetDataId, 1);
    var headerPath = Path.Combine(pluginDir, TargetDataHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var cppPath = Path.Combine(pluginDir, TargetDataCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var fixturePath = Path.Combine(pluginDir, TargetDataFixtureRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var publicGeneratedDirectory = Path.GetDirectoryName(headerPath) ?? FailPath("TargetData public generated directory is unavailable");
    var privateGeneratedDirectory = Path.GetDirectoryName(cppPath) ?? FailPath("TargetData private generated directory is unavailable");
    foreach (var path in new[] { headerPath, cppPath, fixturePath })
    {
        if (File.Exists(path) && !HasOwnedMarker(path, commentTag, TargetDataOwner, TargetDataVersion, "ASAB_TARGET_DATA"))
            Fail($"existing TargetData bridge source is not owned by {TargetDataOwner}: {Path.GetRelativePath(pluginDir, path).Replace('\\', '/')}");
    }

    if (targetData.Available)
    {
        WriteOwnedGroupAtomic(pluginDir, (headerPath, headerText), (cppPath, cppText), (fixturePath, fixtureText));
    }
    else
    {
        RemoveOwnedGroupAtomic(pluginDir, headerPath, cppPath, fixturePath);
    }

    return new(
        TargetDataHeaderRelativePath,
        TargetDataCppRelativePath,
        TargetDataFixtureRelativePath,
        File.Exists(headerPath),
        File.Exists(headerPath) ? Sha256File(headerPath) : null,
        File.Exists(cppPath) ? Sha256File(cppPath) : null,
        File.Exists(fixturePath) ? Sha256File(fixturePath) : null);
}
static InputTriggerEventsSources SyncInputTriggerEventsSources(
    string pluginDir,
    bool available,
    string headerText,
    string cppText,
    string fixtureText,
    string commentTag)
{
    var headerPath = Path.Combine(pluginDir, InputTriggerEventsHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var cppPath = Path.Combine(pluginDir, InputTriggerEventsCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var fixturePath = Path.Combine(pluginDir, InputTriggerEventsFixtureRelativePath.Replace('/', Path.DirectorySeparatorChar));
    foreach (var path in new[] { headerPath, cppPath, fixturePath })
    {
        if (File.Exists(path) && !HasOwnedMarker(path, commentTag, InputTriggerEventsOwner, InputTriggerEventsVersion, "ASAB_INPUT_TRIGGER_EVENTS"))
            Fail($"existing P4d InputTrigger source is not owned by {InputTriggerEventsOwner}: {Path.GetRelativePath(pluginDir, path).Replace('\\', '/')}");
    }
    if (available)
    {
        WriteOwnedGroupAtomic(pluginDir, (headerPath, headerText), (cppPath, cppText), (fixturePath, fixtureText));
    }
    else if (File.Exists(headerPath) || File.Exists(cppPath) || File.Exists(fixturePath))
    {
        RemoveOwnedGroupAtomic(pluginDir, headerPath, cppPath, fixturePath);
    }
    return new(
        InputTriggerEventsHeaderRelativePath,
        InputTriggerEventsCppRelativePath,
        InputTriggerEventsFixtureRelativePath,
        File.Exists(headerPath) ? Sha256File(headerPath) : null,
        File.Exists(cppPath) ? Sha256File(cppPath) : null,
        File.Exists(fixturePath) ? Sha256File(fixturePath) : null);
}
static ActorBeginPlaySources SyncActorBeginPlaySources(
    string pluginDir,
    bool available,
    string headerText,
    string cppText,
    string fixtureText,
    string commentTag)
{
    var headerPath = Path.Combine(pluginDir, ActorBeginPlayHeaderRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var cppPath = Path.Combine(pluginDir, ActorBeginPlayCppRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var fixturePath = Path.Combine(pluginDir, ActorBeginPlayFixtureRelativePath.Replace('/', Path.DirectorySeparatorChar));
    foreach (var path in new[] { headerPath, cppPath, fixturePath })
    {
        if (File.Exists(path) && !HasOwnedMarker(path, commentTag, ActorBeginPlayOwner, ActorBeginPlayVersion, "ASAB_ACTOR_BEGIN_PLAY"))
            Fail($"existing P4e Actor BeginPlay source is not owned by {ActorBeginPlayOwner}: {Path.GetRelativePath(pluginDir, path).Replace('\\', '/')}");
    }
    if (available)
    {
        WriteOwnedGroupAtomic(pluginDir, (headerPath, headerText), (cppPath, cppText), (fixturePath, fixtureText));
    }
    else if (File.Exists(headerPath) || File.Exists(cppPath) || File.Exists(fixturePath))
    {
        RemoveOwnedGroupAtomic(pluginDir, headerPath, cppPath, fixturePath);
    }
    return new(
        ActorBeginPlayHeaderRelativePath,
        ActorBeginPlayCppRelativePath,
        ActorBeginPlayFixtureRelativePath,
        File.Exists(headerPath) ? Sha256File(headerPath) : null,
        File.Exists(cppPath) ? Sha256File(cppPath) : null,
        File.Exists(fixturePath) ? Sha256File(fixturePath) : null);
}
static JsonObject BuildActorBeginPlayGeneratedPaths(ActorBeginPlaySources sources) => new()
{
    ["header"] = sources.HeaderPath,
    ["cpp"] = sources.CppPath,
    ["fixture"] = sources.FixturePath,
    ["headerSha256"] = sources.HeaderSha256,
    ["cppSha256"] = sources.CppSha256,
    ["fixtureSha256"] = sources.FixtureSha256
};
static string? FindGameplayAbilitiesPlugin(string engineDirectory)
{
    var candidates = new[]
    {
        "Plugins/Runtime/GameplayAbilities/GameplayAbilities.uplugin",
        "Engine/Plugins/Runtime/GameplayAbilities/GameplayAbilities.uplugin",
        "Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/GameplayAbilities.uplugin",
        "Source/Runtime/GameplayAbilities/GameplayAbilities.uplugin"
    };
    foreach (var relative in candidates)
    {
        var candidate = Path.Combine(engineDirectory, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(candidate)) return candidate;
    }
    return null;
}
static string? FindGameplayEffectHeader(string engineDirectory)
{
    var candidates = new[]
    {
        "Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/GameplayEffect.h",
        "Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/GameplayEffect.h",
        "Source/Runtime/GameplayAbilities/Public/GameplayEffect.h",
        "Source/Runtime/GameplayAbilities/Classes/GameplayEffect.h"
    };
    foreach (var relative in candidates)
    {
        var candidate = Path.Combine(engineDirectory, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(candidate)) return candidate;
    }
    return null;
}
static string? FindGameplayEffectUIDataHeader(string engineDirectory)
{
    var candidates = new[]
    {
        "Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/GameplayEffectUIData.h",
        "Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/GameplayEffectUIData.h",
        "Source/Runtime/GameplayAbilities/Public/GameplayEffectUIData.h",
        "Source/Runtime/GameplayAbilities/Classes/GameplayEffectUIData.h"
    };
    foreach (var relative in candidates)
    {
        var candidate = Path.Combine(engineDirectory, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(candidate)) return candidate;
    }
    return null;
}
static bool HasGameplayEffectFindComponentStructure(string headerPath)
{
    var text = File.ReadAllText(headerPath);
    return text.Contains("template<typename GEComponentClass>", StringComparison.Ordinal)
        && text.Contains("const GEComponentClass* FindComponent() const;", StringComparison.Ordinal)
        && text.Contains("const GEComponentClass* UGameplayEffect::FindComponent() const", StringComparison.Ordinal)
        && text.Contains("for (const TObjectPtr<UGameplayEffectComponent>& GEComponent : GEComponents)", StringComparison.Ordinal)
        && text.Contains("Cast<GEComponentClass>(GEComponent)", StringComparison.Ordinal);
}
static bool HasGameplayEffectConstAbi(string pluginDir)
{
    var adapterHeader = ReadPluginSource(Path.Combine(pluginDir, "..", "AngelscriptManualBindCore"), GeneratedMethodAdapterHeaderRelativePath);
    var adapterSource = ReadPluginSource(Path.Combine(pluginDir, "..", "AngelscriptManualBindCore"), GeneratedMethodAdapterSourceRelativePath);
    var coreHeader = ReadPluginSource(Path.Combine(pluginDir, "..", "AngelscriptManualBindCore"), GeneratedMethodCoreHeaderRelativePath);
    var coreSource = ReadPluginSource(Path.Combine(pluginDir, "..", "AngelscriptManualBindCore"), GeneratedMethodCoreSourceRelativePath);
    if (adapterHeader == null || adapterSource == null || coreHeader == null || coreSource == null)
    {
        return false;
    }

    foreach (var fragment in new[]
    {
        "using FGeneratedBorrowedObjectCallback = const UObject*(*)(const UObject*);",
        "enum class EGeneratedMethodCallbackKind",
        "BorrowedObject",
        "struct FGeneratedMethodDescriptor",
        "FString StableId",
        "FString ScriptClass",
        "FString ScriptDeclaration",
        "uint64 Epoch = 0",
        "EGeneratedMethodCallbackKind CallbackKind",
        "FGeneratedMethodCallback Callback",
        "FGeneratedBorrowedObjectCallback BorrowedObjectCallback",
        "SubmitGeneratedMethodDescriptor(",
    })
    {
        if (!adapterHeader.Contains(fragment, StringComparison.Ordinal)) return false;
    }
    if (!adapterSource.Contains(
            "Descriptor.CallbackKind == AngelscriptAutoBind::EGeneratedMethodCallbackKind::BorrowedObject",
            StringComparison.Ordinal)
        || !adapterSource.Contains(
            "Binds.Method(Descriptor.ScriptDeclaration, Descriptor.BorrowedObjectCallback)",
            StringComparison.Ordinal))
    {
        return false;
    }

    // The generated callback must use the same Core lifecycle/epoch guard as
    // every other generated direct method.  Without this proof a compatible
    // callback ABI could still bypass reinstance, seal, or stale-epoch checks.
    foreach (var fragment in new[]
    {
        "bool IsGeneratedMethodInvocationAllowed(const FString& StableId, const UObject* Object);",
        "bool FAutoBindOverrideRegistry::IsGeneratedMethodInvocationAllowed(",
        "IsGeneratedObjectInvocationAllowed(Object)",
        "IsActiveEpoch(ActiveEpoch)",
        "IsGeneratedMethodRegisteredForEpoch(StableId, ActiveEpoch)",
    })
    {
        if (!coreHeader.Contains(fragment, StringComparison.Ordinal)
            && !coreSource.Contains(fragment, StringComparison.Ordinal)) return false;
    }
    return true;
}
static string? ReadPluginSource(string pluginDir, string relativePath)
{
    var path = Path.Combine(pluginDir, relativePath.Replace('/', Path.DirectorySeparatorChar));
    return File.Exists(path) ? File.ReadAllText(path) : null;
}
static string SyncGameplayEffectSource(string pluginDir, bool available, string commentTag)
{
    var path = Path.Combine(pluginDir, GameplayEffectSourceRelativePath.Replace('/', Path.DirectorySeparatorChar));
    var directory = Path.GetDirectoryName(path) ?? FailPath("GameplayEffect generated directory is unavailable");
    if (File.Exists(path) && !HasGameplayEffectOwnerMarker(path, commentTag))
        Fail($"existing GameplayEffect generated source is not owned by {GameplayEffectOwner}: {GameplayEffectSourceRelativePath}");
    if (available)
    {
        WriteOwnedGroupAtomic(pluginDir, (path, BuildGameplayEffectSource(commentTag)));
    }
    else if (File.Exists(path))
    {
        RemoveOwnedGroupAtomic(pluginDir, path);
    }
    if (Directory.Exists(directory)
        && !Directory.EnumerateFileSystemEntries(directory, "*", SearchOption.TopDirectoryOnly).Any())
    {
        Directory.Delete(directory);
    }
    return File.Exists(path) ? GameplayEffectSourceRelativePath : string.Empty;
}
static bool HasGameplayEffectOwnerMarker(string path, string commentTag)
{
    return HasOwnedMarker(path, commentTag, GameplayEffectOwner, GameplayEffectVersion, "ASAB_GAMEPLAY_EFFECT");
}
static string BuildGameplayEffectSource(string commentTag)
{
    return string.Join("\n", new[]
    {
        "// Copyright Cuviss Studio. All Rights Reserved.",
        $"// {commentTag}",
        $"// ASAB_GAMEPLAY_EFFECT_OWNER={GameplayEffectOwner}",
        $"// ASAB_GAMEPLAY_EFFECT_VERSION={GameplayEffectVersion}",
        "#if defined(ASAB_GAMEPLAY_EFFECT_ENABLED) && ASAB_GAMEPLAY_EFFECT_ENABLED",
        $"#include \"{GameplayEffectHeaderInclude}\"",
        $"#include \"{GameplayEffectUIDataHeaderInclude}\"",
        "#include \"AngelscriptManualBindCoreAdapter.h\"",
        "#include \"AngelscriptManualBindCoreRegistry.h\"",
        "#include \"Compat/SoloASRuntimeCompat.h\"",
        "#include \"Engine/World.h\"",
        "#include \"UObject/Package.h\"",
        "#include \"UObject/UObjectGlobals.h\"",
        "",
        "// Fixed P4c-1 surface: CDO and Archetype package assets are valid when usable;",
        "// Invalid/garbage objects, WorldCleanup, Reinstance, Core shutdown/seal, and stale Epoch are rejected.",
        "// Core also requires IsInGameThread, valid Outer identity, and a live non-cleanup world for transients.",
        "// The reflected GetGameplayEffectUIData consumer remains untouched; it is not a fallback.",
        "namespace AngelscriptAutoBind::Generated::GameplayEffect",
        "{",
        "\tconst UObject* FindComponentUIData(const UObject* Object)",
        "\t{",
        "\t\tFAutoBindOverrideRegistry& Core = FAutoBindOverrideRegistry::Get();",
        "\t\tif (!Core.IsGeneratedMethodInvocationAllowed(TEXT(\"AngelscriptAutoBind.Generated.GameplayAbilities.FindComponent_UIData\"), Object))",
        "\t\t{",
        "\t\t\treturn nullptr;",
        "\t\t}",
        "",
        "\t\tconst UGameplayEffect* Effect = Cast<UGameplayEffect>(Object);",
        "\t\tif (Effect == nullptr)",
        "\t\t{",
        "\t\t\treturn nullptr;",
        "\t\t}",
        "\t\tconst UGameplayEffectUIData* Result = Effect->FindComponent<UGameplayEffectUIData>();",
        "\t\tif (Result == nullptr || !IsValid(Result)",
        "\t\t\t|| Result->IsUnreachable() || Result->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)",
        "\t\t\t|| Result->GetOuter() != Effect)",
        "\t\t{",
        "\t\t\treturn nullptr;",
        "\t\t}",
        "\t\treturn Result;",
        "\t}",
        "",
        "\tbool SubmitBinding(uint64 Epoch, FString& OutReason)",
        "\t{",
        "\t\tOutReason.Reset();",
        "\t\tFGeneratedMethodDescriptor Descriptor;",
        "\t\tDescriptor.Epoch = Epoch;",
        "\t\tDescriptor.StableId = TEXT(\"AngelscriptAutoBind.Generated.GameplayAbilities.FindComponent_UIData\");",
        "\t\tDescriptor.ScriptClass = TEXT(\"UGameplayEffect\");",
        $"\t\tDescriptor.ScriptDeclaration = TEXT(\"{GameplayEffectDeclaration}\");",
        "\t\tDescriptor.CallbackKind = EGeneratedMethodCallbackKind::BorrowedObject;",
        "\t\tDescriptor.BorrowedObjectCallback = &FindComponentUIData;",
        "\t\treturn SubmitGeneratedMethodDescriptor(Descriptor, OutReason);",
        "\t}",
        "}",
        "#endif",
        ""
    });
}
static string BuildGameplayEffectGeneratedPath(string generatedPath)
{
    return generatedPath;
}
static JsonArray BuildTargetDataGeneratedPaths(TargetDataSources sources)
{
    return new JsonArray(
        new JsonObject
        {
            ["path"] = sources.HeaderPath,
            ["sha256"] = sources.HeaderSha256,
            ["present"] = sources.HeaderSha256 != null,
            ["role"] = "struct-bridge-header",
            ["owner"] = TargetDataOwner,
            ["version"] = TargetDataVersion
        },
        new JsonObject
        {
            ["path"] = sources.CppPath,
            ["sha256"] = sources.CppSha256,
            ["present"] = sources.CppSha256 != null,
            ["role"] = "struct-bridge-source",
            ["owner"] = TargetDataOwner,
            ["version"] = TargetDataVersion
        },
        new JsonObject
        {
            ["path"] = sources.FixturePath,
            ["sha256"] = sources.FixtureSha256,
            ["present"] = sources.FixtureSha256 != null,
            ["role"] = "test-fixture",
            ["owner"] = TargetDataOwner,
            ["version"] = TargetDataVersion
        });
}
static JsonArray BuildInputTriggerEventsGeneratedPaths(InputTriggerEventsSources sources)
{
    return new JsonArray(
        GeneratedPath(sources.HeaderPath, sources.HeaderSha256, InputTriggerEventsOwner, InputTriggerEventsVersion),
        GeneratedPath(sources.CppPath, sources.CppSha256, InputTriggerEventsOwner, InputTriggerEventsVersion),
        GeneratedPath(sources.FixturePath, sources.FixtureSha256, InputTriggerEventsOwner, InputTriggerEventsVersion));
}
static JsonArray BuildP4aGeneratedPaths(P4aSources sources)
{
    return new JsonArray(
        GeneratedPath(sources.EnhancedInputHeaderPath, sources.EnhancedInputHeaderSha256, EnhancedInputBridgeOwner, BridgeVersion),
        GeneratedPath(sources.EnhancedInputCppPath, sources.EnhancedInputCppSha256, EnhancedInputBridgeOwner, BridgeVersion),
        GeneratedPath(sources.EnhancedInputUserSettingsHeaderPath, sources.EnhancedInputUserSettingsHeaderSha256, EnhancedInputUserSettingsBridgeOwner, BridgeVersion),
        GeneratedPath(sources.EnhancedInputUserSettingsCppPath, sources.EnhancedInputUserSettingsCppSha256, EnhancedInputUserSettingsBridgeOwner, BridgeVersion),
        GeneratedPath(sources.GameplayTagsHeaderPath, sources.GameplayTagsHeaderSha256, GameplayTagsBridgeOwner, BridgeVersion),
        GeneratedPath(sources.GameplayTagsCppPath, sources.GameplayTagsCppSha256, GameplayTagsBridgeOwner, BridgeVersion));
}
static JsonObject GeneratedPath(string path, string? sha256, string owner, string version)
{
    return new JsonObject { ["path"] = path, ["sha256"] = sha256, ["present"] = sha256 != null, ["owner"] = owner, ["version"] = version };
}
static void ValidateGeneratedLayout(string pluginDir, string commentTag)
{
    var generatedRoot = Path.Combine(pluginDir, "Source", "AngelscriptAutoBindGenerated");
    RecoverOwnedGroupTransaction(pluginDir);
    foreach (var legacy in new[]
    {
        "Public/UEnhancedPlayerInput_Bridge.h", "Private/UEnhancedPlayerInput_Bridge.cpp",
        "Public/UGameplayTagAssetInterface_Bridge.h", "Private/UGameplayTagAssetInterface_Bridge.cpp"
    })
    {
        if (File.Exists(Path.Combine(generatedRoot, legacy.Replace('/', Path.DirectorySeparatorChar))))
            Fail($"legacy tracked P4a generated entity is forbidden: {legacy}");
    }
    var allowed = new Dictionary<string, (string Owner, string Version, string Prefix)>(StringComparer.OrdinalIgnoreCase)
    {
        ["Public/Generated/Animation/UAnimInstance_Bridge.h"] = ("UAnimInstance", BridgeVersion, "ASAB_GENERATED"),
        ["Private/Generated/Animation/UAnimInstance_Bridge.cpp"] = ("UAnimInstance", BridgeVersion, "ASAB_GENERATED"),
        ["Public/Generated/GameplayAbilities/UGameplayAbility_Bridge.h"] = ("UGameplayAbility", BridgeVersion, "ASAB_GENERATED"),
        ["Private/Generated/GameplayAbilities/UGameplayAbility_Bridge.cpp"] = ("UGameplayAbility", BridgeVersion, "ASAB_GENERATED"),
        ["Public/Generated/EnhancedInput/UEnhancedPlayerInput_Bridge.h"] = (EnhancedInputBridgeOwner, BridgeVersion, "ASAB_GENERATED"),
        ["Private/Generated/EnhancedInput/UEnhancedPlayerInput_Bridge.cpp"] = (EnhancedInputBridgeOwner, BridgeVersion, "ASAB_GENERATED"),
        ["Public/Generated/EnhancedInput/UEnhancedInputUserSettings_Bridge.h"] = (EnhancedInputUserSettingsBridgeOwner, BridgeVersion, "ASAB_GENERATED"),
        ["Private/Generated/EnhancedInput/UEnhancedInputUserSettings_Bridge.cpp"] = (EnhancedInputUserSettingsBridgeOwner, BridgeVersion, "ASAB_GENERATED"),
        ["Public/Generated/GameplayTags/UGameplayTagAssetInterface_Bridge.h"] = (GameplayTagsBridgeOwner, BridgeVersion, "ASAB_GENERATED"),
        ["Private/Generated/GameplayTags/UGameplayTagAssetInterface_Bridge.cpp"] = (GameplayTagsBridgeOwner, BridgeVersion, "ASAB_GENERATED"),
        ["Public/Generated/GameplayAbilities/UGameplayAbilityTargetData_Bridge.h"] = (TargetDataOwner, TargetDataVersion, "ASAB_TARGET_DATA"),
        ["Private/Generated/GameplayAbilities/UGameplayAbilityTargetData_Bridge.cpp"] = (TargetDataOwner, TargetDataVersion, "ASAB_TARGET_DATA"),
        ["Private/Generated/GameplayAbilities/AngelscriptAutoBindGeneratedTargetDataFixture.h"] = (TargetDataOwner, TargetDataVersion, "ASAB_TARGET_DATA"),
        ["Private/Generated/GameplayAbilities/GameplayEffectFindComponentBinding.cpp"] = (GameplayEffectOwner, GameplayEffectVersion, "ASAB_GAMEPLAY_EFFECT"),
        ["Public/Generated/EnhancedInput/UInputTrigger_Bridge.h"] = (InputTriggerEventsOwner, InputTriggerEventsVersion, "ASAB_INPUT_TRIGGER_EVENTS"),
        ["Private/Generated/EnhancedInput/UInputTrigger_Bridge.cpp"] = (InputTriggerEventsOwner, InputTriggerEventsVersion, "ASAB_INPUT_TRIGGER_EVENTS"),
        ["Private/Generated/EnhancedInput/AngelscriptAutoBindGeneratedInputTriggerEventsFixture.h"] = (InputTriggerEventsOwner, InputTriggerEventsVersion, "ASAB_INPUT_TRIGGER_EVENTS"),
        ["Public/Generated/Engine/AAActorBeginPlay_Bridge.h"] = (ActorBeginPlayOwner, ActorBeginPlayVersion, "ASAB_ACTOR_BEGIN_PLAY"),
        ["Private/Generated/Engine/AAActorBeginPlay_Bridge.cpp"] = (ActorBeginPlayOwner, ActorBeginPlayVersion, "ASAB_ACTOR_BEGIN_PLAY"),
        ["Private/Generated/Engine/AngelscriptAutoBindGeneratedActorBeginPlayFixture.h"] = (ActorBeginPlayOwner, ActorBeginPlayVersion, "ASAB_ACTOR_BEGIN_PLAY"),
        ["Public/Generated/Engine/UAngelscriptAutoBindEngineTemplateLibrary.h"] = (EngineTemplateOwner, EngineTemplateVersion, "ASAB_ENGINE_TEMPLATE"),
        ["Private/Generated/Engine/UAngelscriptAutoBindEngineTemplateLibrary.cpp"] = (EngineTemplateOwner, EngineTemplateVersion, "ASAB_ENGINE_TEMPLATE")
    };
    foreach (var root in new[] { "Public/Generated", "Private/Generated" })
    {
        var directory = Path.Combine(generatedRoot, root.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(directory)) Fail($"generated root is a file: {root}");
        if (!Directory.Exists(directory)) continue;
        foreach (var path in Directory.EnumerateFiles(directory, "*", SearchOption.AllDirectories))
        {
            var relative = Path.GetRelativePath(generatedRoot, path).Replace('\\', '/');
            // This fixed root dispatcher is generated into Intermediate and is
            // deliberately not an owner/version entity. It must be recognized
            // before the closed entity map rejects unknown recursive files.
            if (relative.Equals("Private/Generated/AutoBindGeneratedShards.inl", StringComparison.OrdinalIgnoreCase))
                continue;
            if (!allowed.TryGetValue(relative, out var expected))
                Fail($"generated path is not in the closed fixed spec: {relative}");
            if (!HasOwnedMarker(path, commentTag, expected.Owner, expected.Version, expected.Prefix))
                Fail($"generated source marker/owner/version mismatch: {relative}");
        }
        foreach (var path in Directory.EnumerateDirectories(directory, "*", SearchOption.AllDirectories))
        {
            var relative = Path.GetRelativePath(generatedRoot, path).Replace('\\', '/');
            if (!allowed.Keys.Any(file => file.StartsWith(relative + "/", StringComparison.OrdinalIgnoreCase)))
                Fail($"generated module directory is not in the closed fixed spec: {relative}");
        }
    }
    var dispatcher = Path.Combine(generatedRoot, "Private", "Generated", "AutoBindGeneratedShards.inl");
    var dispatcherDirectory = Path.GetDirectoryName(dispatcher) ?? FailPath("stable dispatcher directory is unavailable");
    var transactionDirectory = GroupTransactionDirectory(pluginDir);
    if (Directory.Exists(dispatcherDirectory))
    {
        foreach (var path in Directory.EnumerateFileSystemEntries(dispatcherDirectory, "*", SearchOption.TopDirectoryOnly))
        {
            if (Directory.Exists(path))
            {
                if (string.Equals(Path.GetFullPath(path), transactionDirectory, StringComparison.OrdinalIgnoreCase))
                {
                    // The only non-entity directory is the exact transaction
                    // staging root, which must be consumed before layout passes.
                    RecoverOwnedGroupTransaction(pluginDir);
                    if (Directory.Exists(transactionDirectory))
                        Fail("generated group transaction remains after recovery");
                }
                else
                {
                    var relative = Path.GetRelativePath(generatedRoot, path).Replace('\\', '/');
                    if (!allowed.Keys.Any(file => file.StartsWith(relative + "/", StringComparison.OrdinalIgnoreCase)))
                        Fail($"generated root has an unknown module directory: {relative}");
                }
            }
            else if (!string.Equals(Path.GetFullPath(path), Path.GetFullPath(dispatcher), StringComparison.OrdinalIgnoreCase))
                Fail($"generated root has an unknown sibling: {Path.GetFileName(path)}");
        }
    }
    foreach (var group in new[]
    {
        new[] { AbilityHeaderRelativePath, AbilityCppRelativePath },
        new[] { EnhancedInputBridgeHeaderRelativePath, EnhancedInputBridgeCppRelativePath },
        new[] { EnhancedInputUserSettingsBridgeHeaderRelativePath, EnhancedInputUserSettingsBridgeCppRelativePath },
        new[] { GameplayTagsBridgeHeaderRelativePath, GameplayTagsBridgeCppRelativePath },
        new[] { TargetDataHeaderRelativePath, TargetDataCppRelativePath, TargetDataFixtureRelativePath },
        new[] { InputTriggerEventsHeaderRelativePath, InputTriggerEventsCppRelativePath, InputTriggerEventsFixtureRelativePath },
        new[] { ActorBeginPlayHeaderRelativePath, ActorBeginPlayCppRelativePath, ActorBeginPlayFixtureRelativePath },
        new[] { EngineTemplateHeaderRelativePath, EngineTemplateCppRelativePath }
    })
    {
        var present = group.Count(relative => File.Exists(Path.Combine(pluginDir, relative.Replace('/', Path.DirectorySeparatorChar))));
        if (present != 0 && present != group.Length)
            Fail($"generated fixed-surface group is incomplete: {group[0]}");
    }
}
static string BuildEngineTemplateHeader(string commentTag)
{
    return string.Join("\n", new[]
    {
        "// Copyright Cuviss Studio. All Rights Reserved.",
        $"// {commentTag}",
        $"// ASAB_ENGINE_TEMPLATE_OWNER={EngineTemplateOwner}",
        $"// ASAB_ENGINE_TEMPLATE_VERSION={EngineTemplateVersion}",
        $"// GeneratedCommentTag={commentTag}",
        "#pragma once",
        "",
        "#include \"CoreMinimal.h\"",
        "#include \"Engine/GameInstance.h\"",
        "#include \"Kismet/BlueprintFunctionLibrary.h\"",
        "#include \"ReplaySubsystem.h\"",
        "#include \"UAngelscriptAutoBindEngineTemplateLibrary.generated.h\"",
        "",
        "/** Generated fixed wrapper for the public Engine template specialization. */",
        "UCLASS()",
        "class ANGELSCRIPTAUTOBINDGENERATED_API UAngelscriptAutoBindEngineTemplateLibrary : public UBlueprintFunctionLibrary",
        "{",
        "\tGENERATED_BODY()",
        "",
        "public:",
        "\t/** Returns the live replay subsystem for the hidden WorldContext, or nullptr at a lifecycle boundary. */",
        "\tUFUNCTION(BlueprintCallable, Category=\"Angelscript Auto Bind|Engine\", meta=(WorldContext=\"WorldContextObject\"))",
        "\tstatic UReplaySubsystem* GetReplaySubsystem(const UObject* WorldContextObject);",
        "",
        "\t/** Native fixed specialization used by generated callers that already own a GameInstance. */",
        "\tstatic UReplaySubsystem* GetReplaySubsystemFromGameInstance(const UGameInstance* GameInstance);",
        "};",
        ""
    });
}
static string BuildEngineTemplateCpp(string commentTag)
{
    return string.Join("\n", new[]
    {
        "// Copyright Cuviss Studio. All Rights Reserved.",
        $"// {commentTag}",
        $"// ASAB_ENGINE_TEMPLATE_OWNER={EngineTemplateOwner}",
        $"// ASAB_ENGINE_TEMPLATE_VERSION={EngineTemplateVersion}",
        "#include \"Generated/Engine/UAngelscriptAutoBindEngineTemplateLibrary.h\"",
        "#include \"Engine/World.h\"",
        "#include \"Kismet/GameplayStatics.h\"",
        "",
        "UReplaySubsystem* UAngelscriptAutoBindEngineTemplateLibrary::GetReplaySubsystem(const UObject* WorldContextObject)",
        "{",
        "\tif (!IsInGameThread() || WorldContextObject == nullptr || !IsValid(WorldContextObject)",
        "\t\t|| WorldContextObject->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)",
        "\t\t|| WorldContextObject->IsUnreachable()",
        "\t\t|| WorldContextObject->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))",
        "\t{",
        "\t\treturn nullptr;",
        "\t}",
        "",
        "\tUWorld* World = WorldContextObject->GetWorld();",
        "\tif (World == nullptr || !IsValid(World)",
        "\t\t|| World->IsBeingCleanedUp() || SoloASBridge::Compat::IsWorldRetired(*World) || World->bIsTearingDown",
        "\t\t|| World->IsUnreachable() || World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))",
        "\t{",
        "\t\treturn nullptr;",
        "\t}",
        "",
        "\tUGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);",
        "\treturn GetReplaySubsystemFromGameInstance(GameInstance);",
        "}",
        "",
        "UReplaySubsystem* UAngelscriptAutoBindEngineTemplateLibrary::GetReplaySubsystemFromGameInstance(const UGameInstance* GameInstance)",
        "{",
        "\tif (!IsInGameThread() || GameInstance == nullptr || !IsValid(GameInstance)",
        "\t\t|| GameInstance->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)",
        "\t\t|| GameInstance->IsUnreachable()",
        "\t\t|| GameInstance->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))",
        "\t{",
        "\t\treturn nullptr;",
        "\t}",
        "",
        "\tUWorld* World = GameInstance->GetWorld();",
        "\tif (World == nullptr || !IsValid(World)",
        "\t\t|| World->IsBeingCleanedUp() || SoloASBridge::Compat::IsWorldRetired(*World) || World->bIsTearingDown",
        "\t\t|| World->IsUnreachable() || World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))",
        "\t{",
        "\t\treturn nullptr;",
        "\t}",
        "",
        "\tif (World->GetGameInstance() != GameInstance)",
        "\t{",
        "\t\treturn nullptr;",
        "\t}",
        "",
        "\tUReplaySubsystem* Subsystem = UGameInstance::GetSubsystem<UReplaySubsystem>(GameInstance);",
        "\tif (Subsystem == nullptr || !IsValid(Subsystem)",
        "\t\t|| !Subsystem->IsA(UReplaySubsystem::StaticClass())",
        "\t\t|| Subsystem->GetOuter() != GameInstance)",
        "\t{",
        "\t\treturn nullptr;",
        "\t}",
        "\treturn Subsystem;",
        "}",
        ""
    });
}
static JsonArray BuildEngineTemplateGeneratedPaths(EngineTemplateSources sources)
{
    return new JsonArray(
        new JsonObject
        {
            ["path"] = sources.HeaderPath,
            ["sha256"] = sources.HeaderSha256,
            ["present"] = sources.HeaderSha256 != null,
            ["owner"] = EngineTemplateOwner,
            ["version"] = EngineTemplateVersion
        },
        new JsonObject
        {
            ["path"] = sources.CppPath,
            ["sha256"] = sources.CppSha256,
            ["present"] = sources.CppSha256 != null,
            ["owner"] = EngineTemplateOwner,
            ["version"] = EngineTemplateVersion
        });
}
static HashSet<string> NewKeys(params string[] keys) => new(keys, StringComparer.OrdinalIgnoreCase);
static Dictionary<string, string> ReadConfig(string path, IReadOnlyDictionary<string, HashSet<string>> knownKeys)
{
    var values = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
    if (!File.Exists(path)) return values;
    var section = string.Empty;
    var lineNumber = 0;
    foreach (var rawLine in File.ReadAllLines(path))
    {
        lineNumber++;
        var line = rawLine.Trim();
        if (line.Length == 0 || line.StartsWith(';') || line.StartsWith('#')) continue;
        if (line.StartsWith('[') && line.EndsWith(']'))
        {
            section = line[1..^1].Trim();
            if (section.StartsWith("AngelscriptAutoBind", StringComparison.OrdinalIgnoreCase) && !knownKeys.ContainsKey(section)) Fail($"unknown AutoBind section '{section}' in {path}:{lineNumber}");
            continue;
        }
        var separator = line.IndexOf('=');
        if (separator < 1)
        {
            if (section.StartsWith("AngelscriptAutoBind", StringComparison.OrdinalIgnoreCase)) Fail($"invalid AutoBind setting in {path}:{lineNumber}");
            continue;
        }
        if (!section.StartsWith("AngelscriptAutoBind", StringComparison.OrdinalIgnoreCase)) continue;
        var key = line[..separator].Trim();
        if (section.Equals("AngelscriptAutoBind.ApiTags", StringComparison.OrdinalIgnoreCase) && key.StartsWith('+')) key = key[1..].Trim();
        var value = line[(separator + 1)..].Trim();
        if (!knownKeys.TryGetValue(section, out var sectionKeys) || !sectionKeys.Contains(key)) Fail($"unknown AutoBind key '{section}/{key}' in {path}:{lineNumber}");
        var identity = $"{section}/{key}";
        if (section.Equals("AngelscriptAutoBind.ApiTags", StringComparison.OrdinalIgnoreCase)) continue;
        if (!values.TryAdd(identity, value)) Fail($"duplicate AutoBind key '{identity}' in {path}:{lineNumber}");
        if (value.Length == 0) Fail($"empty AutoBind value '{identity}' in {path}:{lineNumber}");
    }
    return values;
}
static bool ParseBool(string value, string key) => value.Equals("True", StringComparison.OrdinalIgnoreCase) ? true : value.Equals("False", StringComparison.OrdinalIgnoreCase) ? false : FailBool(key);
static bool FailBool(string key) { Fail($"AutoBind key '{key}' must be True or False"); return false; }
static ModuleFact ReadModuleFact(IReadOnlyDictionary<string, string> values, string module)
{
    var enabledKey = $"AngelscriptAutoBind.{module}/bEnabled";
    var modeKey = $"AngelscriptAutoBind.{module}/Mode";
    return new ModuleFact(ParseBool(Required(values, enabledKey), enabledKey), ParseMode(Required(values, modeKey), modeKey));
}
static string ParseMode(string value, string key) => value.Equals("Off", StringComparison.OrdinalIgnoreCase) ? "Off" : value.Equals("Direct", StringComparison.OrdinalIgnoreCase) ? "Direct" : value.Equals("ReflectedOnly", StringComparison.OrdinalIgnoreCase) ? "ReflectedOnly" : FailPath($"AutoBind key '{key}' must be Off, Direct, or ReflectedOnly");
static string ValidateTag(string value) => !string.IsNullOrWhiteSpace(value) && value.All(character => char.IsLetterOrDigit(character) || character is '_' or '.' or ':' or '-') ? value : FailPath("GeneratedCommentTag contains unsafe characters");
static string Sha256File(string path) => Sha256(File.ReadAllBytes(path));
static string Sha256(byte[] bytes) { using var algorithm = SHA256.Create(); return Convert.ToHexString(algorithm.ComputeHash(bytes)).ToLowerInvariant(); }
static string? FindReplaySubsystemHeader(string? engineDir)
{
    if (string.IsNullOrWhiteSpace(engineDir) || !Directory.Exists(engineDir)) return null;
    var candidates = new[]
    {
        "Source/Runtime/Engine/Public/ReplaySubsystem.h",
        "Source/Runtime/Engine/Classes/ReplaySubsystem.h",
        "Source/Runtime/Engine/Public/Subsystems/ReplaySubsystem.h",
        "Source/Runtime/Engine/Classes/Subsystems/ReplaySubsystem.h",
        "Source/Runtime/Engine/Public/GameFramework/ReplaySubsystem.h",
        "Source/Runtime/Engine/Classes/GameFramework/ReplaySubsystem.h"
    };
    foreach (var relative in candidates)
    {
        var candidate = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(candidate) && File.ReadAllText(candidate).Contains("UReplaySubsystem", StringComparison.Ordinal)) return candidate;
    }
    return null;
}
static bool HasReplaySubsystemStructure(string engineDir, string replayHeader)
{
    var replayText = File.ReadAllText(replayHeader);
    if (!replayText.Contains("class UReplaySubsystem", StringComparison.Ordinal)
        || !replayText.Contains("UGameInstanceSubsystem", StringComparison.Ordinal)) return false;
    var gameInstanceCandidates = new[]
    {
        "Source/Runtime/Engine/Classes/Engine/GameInstance.h",
        "Source/Runtime/Engine/Public/Engine/GameInstance.h"
    };
    foreach (var relative in gameInstanceCandidates)
    {
        var candidate = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (!File.Exists(candidate)) continue;
        var gameInstanceText = File.ReadAllText(candidate);
        if (gameInstanceText.Contains("static inline TSubsystemClass* GetSubsystem", StringComparison.Ordinal)
            && gameInstanceText.Contains("const UGameInstance* GameInstance", StringComparison.Ordinal)) return true;
    }
    return false;
}
static string? FindEnhancedPlayerInputHeader(string engineDir)
{
    foreach (var relative in new[]
    {
        "Plugins/EnhancedInput/Source/EnhancedInput/Public/EnhancedPlayerInput.h",
        "Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/EnhancedPlayerInput.h",
        "Plugins/Runtime/EnhancedInput/Source/EnhancedInput/Public/EnhancedPlayerInput.h"
    })
    {
        var path = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(path)) return path;
    }
    return null;
}
static bool HasEnhancedPlayerInputStructure(string path)
{
    var text = File.ReadAllText(path);
    return text.Contains("class UEnhancedPlayerInput", StringComparison.Ordinal)
        && text.Contains("virtual void FlushPressedKeys()", StringComparison.Ordinal);
}
static string? FindEnhancedInputUserSettingsHeader(string engineDir)
{
    foreach (var relative in new[]
    {
        "Plugins/EnhancedInput/Source/EnhancedInput/Public/UserSettings/EnhancedInputUserSettings.h",
        "Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/UserSettings/EnhancedInputUserSettings.h",
        "Plugins/Runtime/EnhancedInput/Source/EnhancedInput/Public/UserSettings/EnhancedInputUserSettings.h",
        "Plugins/EnhancedInput/Source/EnhancedInput/Public/EnhancedInputUserSettings.h",
        "Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/EnhancedInputUserSettings.h",
        "Plugins/Runtime/EnhancedInput/Source/EnhancedInput/Public/EnhancedInputUserSettings.h"
    })
    {
        var path = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(path)) return path;
    }
    return null;
}
static bool HasEnhancedInputUserSettingsStructure(string path)
{
    var text = File.ReadAllText(path);
    return text.Contains("class UEnhancedInputUserSettings", StringComparison.Ordinal)
        && text.Contains("virtual void ApplySettings()", StringComparison.Ordinal);
}
static string? FindInputTriggerHeader(string engineDir)
{
    foreach (var relative in new[]
    {
        "Plugins/EnhancedInput/Source/EnhancedInput/Public/InputTriggers.h",
        "Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/InputTriggers.h",
        "Plugins/Runtime/EnhancedInput/Source/EnhancedInput/Public/InputTriggers.h"
    })
    {
        var path = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(path)) return path;
    }
    return null;
}
static bool HasInputTriggerEventsStructure(string path)
{
    var text = File.ReadAllText(path);
    foreach (var fragment in new[]
    {
        "UENUM",
        "enum class ETriggerEventsSupported : uint8",
        "None\t\t\t\t= (0x0)",
        "Instant\t\t\t\t= (1 << 0)",
        "Uninterruptible\t\t= (1 << 1)",
        "Ongoing\t\t\t\t= (1 << 2)",
        "All\t\t\t\t\t= (Instant | Uninterruptible | Ongoing)",
        "class UInputTrigger",
        "virtual ETriggerEventsSupported GetSupportedTriggerEvents() const"
    })
    {
        if (!text.Contains(fragment, StringComparison.Ordinal)) return false;
    }
    return true;
}
static string? FindActorHeader(string engineDir)
{
    foreach (var relative in new[]
    {
        "Source/Runtime/Engine/Classes/GameFramework/Actor.h",
        "Source/Runtime/Engine/Public/GameFramework/Actor.h"
    })
    {
        var path = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(path) && HasActorBeginPlayStructure(path)) return path;
    }
    return null;
}
static bool HasActorBeginPlayStructure(string path)
{
    var text = File.ReadAllText(path);
    return text.Contains("class AActor : public UObject", StringComparison.Ordinal)
        && text.Contains("ENGINE_API virtual void BeginPlay();", StringComparison.Ordinal);
}
static bool IsHaze57Engine(string engineDir)
{
    if (engineDir.IndexOf("Haze", StringComparison.OrdinalIgnoreCase) < 0)
    {
        return false;
    }
    var candidates = new[]
    {
        "Build/Build.version",
        "Engine/Build/Build.version"
    };
    foreach (var relative in candidates)
    {
        var path = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (!File.Exists(path)) continue;
        try
        {
            var build = JsonNode.Parse(File.ReadAllText(path))?.AsObject();
                                                                                                                                     
            if (build?["MajorVersion"]?.GetValue<int>() == 5
                && build["MinorVersion"]?.GetValue<int>() == 7)
            // SOLOAS-COMPAT-END
            {
                // This target gate is deliberately stronger than the public
                // header fact: P4d is authorized for the named UE-AS fork Editor,
                // not for a stock 5.7 installation with a coincident ABI.
                return true;
            }
        }
        catch { return false; }
    }
    return false;
}
static string? FindGameplayTagAssetInterfaceHeader(string engineDir)
{
    foreach (var relative in new[]
    {
        "Source/Runtime/GameplayTags/Public/GameplayTagAssetInterface.h",
        "Source/Runtime/GameplayTags/Classes/GameplayTagAssetInterface.h"
    })
    {
        var path = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(path)) return path;
    }
    return null;
}
static bool HasGameplayTagAssetInterfaceStructure(string path)
{
    var text = File.ReadAllText(path);
    return text.Contains("class IGameplayTagAssetInterface", StringComparison.Ordinal)
        && text.Contains("GetOwnedGameplayTags(FGameplayTagContainer&", StringComparison.Ordinal);
}
static string? FindGameplayAbilityTargetDataHeader(string? engineDir)
{
    if (string.IsNullOrWhiteSpace(engineDir) || !Directory.Exists(engineDir)) return null;
    var candidates = new[]
    {
        $"Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/{TargetDataHeaderInclude}",
        $"Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/{TargetDataHeaderInclude}",
        $"Source/Runtime/GameplayAbilities/Public/{TargetDataHeaderInclude}",
        $"Source/Runtime/GameplayAbilities/Classes/{TargetDataHeaderInclude}"
    };
    foreach (var relative in candidates)
    {
        var candidate = Path.Combine(engineDir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (File.Exists(candidate) && File.ReadAllText(candidate).Contains("struct FGameplayAbilityTargetData", StringComparison.Ordinal))
            return candidate;
    }
    return null;
}
static bool HasGameplayAbilityTargetDataStructure(string headerPath)
{
    var text = File.ReadAllText(headerPath);
    foreach (var fragment in new[]
    {
        "struct FGameplayAbilityTargetData",
        "virtual bool HasOrigin() const",
        "virtual FTransform GetOrigin() const",
        "virtual bool HasEndPoint() const",
        "virtual FVector GetEndPoint() const",
        "virtual FTransform GetEndPointTransform() const",
        "virtual FString ToString() const"
    })
    {
        if (!text.Contains(fragment, StringComparison.Ordinal)) return false;
    }
    return true;
}
static string RelativeEnginePath(string path, string? engineDir) => string.IsNullOrWhiteSpace(engineDir)
    ? Path.GetFileName(path).Replace('\\', '/')
    : Path.GetRelativePath(engineDir, path).Replace('\\', '/');
static void ValidateExistingOutput(string outputDir)
{
    try
    {
        var manifest = JsonNode.Parse(File.ReadAllText(Path.Combine(outputDir, "AutoBindGenerated.manifest.json")))?.AsObject() ?? throw new InvalidDataException();
        var output = manifest["output"]?.AsObject() ?? throw new InvalidDataException();
        var digest = Sha256File(Path.Combine(outputDir, "AutoBindGeneratedShards.inl"));
        if (output["file"]?.GetValue<string>() != "AutoBindGeneratedShards.inl" || output["sha256"]?.GetValue<string>() != digest) throw new InvalidDataException();
        var stamp = File.ReadAllText(Path.Combine(outputDir, "AutoBindGenerated.stamp"));
        if (!stamp.Split('\n').Any(line => line.TrimEnd('\r') == $"outputSha256={digest}")) throw new InvalidDataException();
    }
    catch { Fail("existing generated manifest or stamp does not match its output"); }
}
static void WriteAtomic(string path, string text)
{
    var temporary = path + ".tmp";
    File.WriteAllText(temporary, text, new UTF8Encoding(false));
    try
    {
        if (File.Exists(path)) File.Replace(temporary, path, null);
        else File.Move(temporary, path);
    }
    catch
    {
        try { if (File.Exists(temporary)) File.Delete(temporary); } catch { }
        Fail($"could not atomically replace generated output: {Path.GetFileName(path)}");
    }
}
static void Fail(string message) { Console.Error.WriteLine($"AngelscriptAutoBind build host: {message}"); Environment.Exit(1); }
static string FailPath(string message) { Fail(message); return string.Empty; }


static void RenderProjectFixedSources(string pluginDir, string engineDir, string sourceRoot, string moduleName, string selectedText, string activeText, string commentTag)
{
    var tag = ValidateTag(commentTag);
    var selected = selectedText.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries).ToHashSet(StringComparer.Ordinal);
    foreach (var name in selected) SafeIdentity(name, "selected module");
    var active = activeText.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries).ToHashSet(StringComparer.Ordinal);
    if (!active.IsSubsetOf(selected)) Fail("active fixed module is not selected");
    Directory.CreateDirectory(sourceRoot);
    ValidateGeneratedLayout(sourceRoot, tag);
    string PathFor(string relative) => Path.Combine(sourceRoot, relative.Replace('/', Path.DirectorySeparatorChar));
    string Render(string relative, string owner, string version) => RenderGeneratedTemplate(pluginDir, relative, tag, owner, version);
    void Pair(string header, string cpp, string ht, string ct, bool available, string owner, string version = BridgeVersion)
        => SyncOwnedPair(sourceRoot, PathFor(header), PathFor(cpp), available,
            Render(ht, owner, version), Render(ct, owner, version), tag, owner, version, "ASAB_GENERATED");
    bool Proved(string? header, Func<string, bool> predicate) => header != null && predicate(header);
    bool engine = active.Contains("Engine"), gas = active.Contains("GameplayAbilities"), input = active.Contains("EnhancedInput"), tags = active.Contains("GameplayTags");
    bool targetData = gas && Proved(FindGameplayAbilityTargetDataHeader(engineDir), HasGameplayAbilityTargetDataStructure);
    Pair(AnimInstanceHeaderRelativePath, AnimInstanceCppRelativePath, AnimInstanceHeaderTemplateRelativePath, AnimInstanceCppTemplateRelativePath, selected.Contains("Engine"), "UAnimInstance");
    Pair(AbilityHeaderRelativePath, AbilityCppRelativePath, AbilityHeaderTemplateRelativePath, AbilityCppTemplateRelativePath, targetData, "UGameplayAbility");
    Pair(EnhancedInputBridgeHeaderRelativePath, EnhancedInputBridgeCppRelativePath, EnhancedInputBridgeHeaderTemplateRelativePath, EnhancedInputBridgeCppTemplateRelativePath,
        input && Proved(FindEnhancedPlayerInputHeader(engineDir), HasEnhancedPlayerInputStructure), EnhancedInputBridgeOwner);
    Pair(EnhancedInputUserSettingsBridgeHeaderRelativePath, EnhancedInputUserSettingsBridgeCppRelativePath, EnhancedInputUserSettingsBridgeHeaderTemplateRelativePath, EnhancedInputUserSettingsBridgeCppTemplateRelativePath,
        input && Proved(FindEnhancedInputUserSettingsHeader(engineDir), HasEnhancedInputUserSettingsStructure), EnhancedInputUserSettingsBridgeOwner);
    Pair(GameplayTagsBridgeHeaderRelativePath, GameplayTagsBridgeCppRelativePath, GameplayTagsBridgeHeaderTemplateRelativePath, GameplayTagsBridgeCppTemplateRelativePath,
        tags && Proved(FindGameplayTagAssetInterfaceHeader(engineDir), HasGameplayTagAssetInterfaceStructure), GameplayTagsBridgeOwner);
    var choice = SelectP4DualTargets(false, false, targetData);
    SyncTargetDataSources(sourceRoot, choice.GameplayAbilityTargetData,
        Render(TargetDataHeaderTemplateRelativePath, TargetDataOwner, TargetDataVersion),
        Render(TargetDataCppTemplateRelativePath, TargetDataOwner, TargetDataVersion),
        Render(TargetDataFixtureTemplateRelativePath, TargetDataOwner, TargetDataVersion), tag);
    var replay = FindReplaySubsystemHeader(engineDir);
    SyncEngineTemplateSources(sourceRoot, engine && replay != null && HasReplaySubsystemStructure(engineDir, replay), tag);
    var effect = FindGameplayEffectHeader(engineDir);
    var uiData = FindGameplayEffectUIDataHeader(engineDir);
    SyncGameplayEffectSource(sourceRoot, gas && effect != null && uiData != null && HasGameplayEffectFindComponentStructure(effect) && HasGameplayEffectConstAbi(pluginDir), tag);
    // Preserve the old renderer's platform qualification. These two surfaces
    // were never available in the Stock baseline; selection is not new credit.
    bool legacy = IsHaze57Engine(engineDir);
    SyncInputTriggerEventsSources(sourceRoot, input && legacy && Proved(FindInputTriggerHeader(engineDir), HasInputTriggerEventsStructure),
        Render(InputTriggerEventsHeaderTemplateRelativePath, InputTriggerEventsOwner, InputTriggerEventsVersion),
        Render(InputTriggerEventsCppTemplateRelativePath, InputTriggerEventsOwner, InputTriggerEventsVersion),
        Render(InputTriggerEventsFixtureTemplateRelativePath, InputTriggerEventsOwner, InputTriggerEventsVersion), tag);
    var startup = new StringBuilder("#include \"AngelscriptManualBindCoreRegistry.h\"\n#include \"AngelscriptManualBindCoreAdapter.h\"\n");
    var calls = new StringBuilder();
    void Submit(string file, string owner, string space, string method, bool epoch = false)
    {
        if (!File.Exists(PathFor(file))) return;
        startup.AppendLine($"namespace AngelscriptAutoBind::Generated::{space} {{ bool {method}({(epoch ? "uint64, " : "")}FString&); }}");
        calls.AppendLine($"    if (Registry.GetModuleMode(FName(TEXT(\"{owner}\"))) == EAutoBindModuleMode::Direct) {{ FString Reason; if (!Generated::{space}::{method}({(epoch ? "GetNextGeneratedMethodEpoch(), " : "")}Reason)) UE_LOG(LogTemp, Fatal, TEXT(\"Project fixed binding submission rejected: %s\"), *Reason); }}");
    }
    Submit(AbilityCppRelativePath, "GameplayAbilities", "GameplayAbility", "SubmitAbilityBinding");
    Submit(EnhancedInputBridgeCppRelativePath, "EnhancedInput", "EnhancedInput", "SubmitPlayerInputBinding");
    Submit(EnhancedInputUserSettingsBridgeCppRelativePath, "EnhancedInput", "EnhancedInput", "SubmitUserSettingsBinding");
    Submit(TargetDataCppRelativePath, "GameplayAbilities", "TargetData", "SubmitBinding");
    Submit(GameplayEffectSourceRelativePath, "GameplayAbilities", "GameplayEffect", "SubmitBinding", true);
    startup.AppendLine("namespace AngelscriptAutoBind { void SubmitProjectFixedBindings() { const auto& Registry = FAutoBindRegistry::Get(); if (!Registry.IsEnabled()) return;");
    startup.Append(calls).AppendLine("} }");
    WriteAtomic(Path.Combine(sourceRoot, "ProjectFixedBindings.cpp"), startup.ToString());
    foreach (var path in Directory.EnumerateFiles(Path.Combine(sourceRoot, "Source", "AngelscriptAutoBindGenerated"), "*", SearchOption.AllDirectories))
    {
        if (!path.EndsWith(".h", StringComparison.Ordinal) && !path.EndsWith(".cpp", StringComparison.Ordinal)) continue;
        var body = File.ReadAllText(path).Replace("ANGELSCRIPTAUTOBINDGENERATED_API", moduleName.ToUpperInvariant() + "_API", StringComparison.Ordinal)
            .Replace("/Script/AngelscriptAutoBindGenerated.", "/Script/" + moduleName + ".", StringComparison.Ordinal)
            .Replace("TEXT(\"GameplayAbilityTargetData\")", "TEXT(\"GameplayAbilities\")", StringComparison.Ordinal)
            .Replace("TEXT(\"GameplayEffectFindComponent\")", "TEXT(\"GameplayAbilities\")", StringComparison.Ordinal);
        if (path.EndsWith("GameplayEffectFindComponentBinding.cpp", StringComparison.Ordinal)) body = "#define ASAB_GAMEPLAY_EFFECT_ENABLED 1\n" + body;
        WriteAtomic(path, body);
    }
    Console.WriteLine($"AngelscriptAutoBind fixed project sources generated {sourceRoot}");
}

record ModuleFact(bool RawEnabled, string Mode);
record TemplateFact(string Path, string Sha256);
record P4DualTargetSpec(string Id, string Version, int SortOrder, bool Required);
record P4EnhancedInputOverridesMaterialization(
    P4DualTargetSpec Spec,
    bool EnhancedPlayerInputAvailable,
    bool EnhancedInputUserSettingsAvailable)
{
    public bool Available => EnhancedPlayerInputAvailable && EnhancedInputUserSettingsAvailable;
}
record P4GameplayAbilityTargetDataMaterialization(P4DualTargetSpec Spec, bool Available);
record P4DualTargetSelection(
    P4EnhancedInputOverridesMaterialization EnhancedInputOverrides,
    P4GameplayAbilityTargetDataMaterialization GameplayAbilityTargetData);
record EngineTemplateSources(string HeaderPath, string CppPath, bool HeaderPresent, string? HeaderSha256, string? CppSha256);
record P4aSources(
    string EnhancedInputHeaderPath,
    string EnhancedInputCppPath,
    string EnhancedInputUserSettingsHeaderPath,
    string EnhancedInputUserSettingsCppPath,
    string GameplayTagsHeaderPath,
    string GameplayTagsCppPath,
    string? EnhancedInputHeaderSha256,
    string? EnhancedInputCppSha256,
    string? EnhancedInputUserSettingsHeaderSha256,
    string? EnhancedInputUserSettingsCppSha256,
    string? GameplayTagsHeaderSha256,
    string? GameplayTagsCppSha256);
record TargetDataSources(
    string HeaderPath,
    string CppPath,
    string FixturePath,
    bool HeaderPresent,
    string? HeaderSha256,
    string? CppSha256,
    string? FixtureSha256);
record InputTriggerEventsSources(
    string HeaderPath,
    string CppPath,
    string FixturePath,
    string? HeaderSha256,
    string? CppSha256,
    string? FixtureSha256);
record ActorBeginPlaySources(
    string HeaderPath,
    string CppPath,
    string FixturePath,
    string? HeaderSha256,
    string? CppSha256,
    string? FixtureSha256);
record GroupTransactionJournal(int Schema, string Phase, List<GroupTransactionEntry> Entries);
record GroupTransactionEntry(string Path, string? OldSha256, string? NewSha256);

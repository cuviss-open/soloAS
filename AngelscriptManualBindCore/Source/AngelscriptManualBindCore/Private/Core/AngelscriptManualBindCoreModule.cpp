// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
#include "AngelscriptManualBindCoreAdapter.h"
namespace AngelscriptAutoBind::Manual
{
    void InstallProjectManualBindings();
    void UninstallProjectManualBindings();
}
namespace AngelscriptAutoBind
{
    void InstallGameplayTagsProjectAdapter();
    void UninstallGameplayTagsProjectAdapter();
    void InstallAssetRegistryProjectAdapter();
    void UninstallAssetRegistryProjectAdapter();
}
class FAngelscriptManualBindCoreModule final : public IModuleInterface
{
public:
    bool SupportsDynamicReloading() override { return false; }
    void StartupModule() override
    {
        FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptManualBindCoreRegistry");
        AngelscriptAutoBind::ConfigureFoundationBindingEnabled(true);
        AngelscriptAutoBind::Manual::InstallProjectManualBindings();
        AngelscriptAutoBind::InstallGameplayTagsProjectAdapter();
        AngelscriptAutoBind::InstallAssetRegistryProjectAdapter();
    }
    void ShutdownModule() override
    {
        AngelscriptAutoBind::UninstallAssetRegistryProjectAdapter();
        AngelscriptAutoBind::UninstallGameplayTagsProjectAdapter();
        AngelscriptAutoBind::Manual::UninstallProjectManualBindings();
    }
};
IMPLEMENT_MODULE(FAngelscriptManualBindCoreModule, AngelscriptManualBindCore)

#if WITH_DEV_AUTOMATION_TESTS
#include "AngelscriptManager.h"
#include "AngelscriptInclude.h"
#include "AngelscriptManualBindCoreRegistry.h"
#include "GameplayTags/GameplayTagsDirect.h"
#include "AssetRegistry/AssetRegistryDirect.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindCuratedBindingsTest,
    "AngelscriptAutoBind.ManualCore.CuratedBindings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindCuratedBindingsTest::RunTest(const FString&)
{
    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
    if (!TestNotNull(TEXT("script engine"), Engine)) return false;
    const auto Method = [this, Engine](const char* TypeName, const char* Declaration)
    {
        auto* Type = Engine->GetTypeInfoByDecl(TypeName);
        TestNotNull(UTF8_TO_TCHAR(Declaration), Type ? Type->GetMethodByDecl(Declaration) : nullptr);
    };
    const auto TagMethod = [this, Engine](const char* Name, const char* ReturnType)
    {
        auto* Type = Engine->GetTypeInfoByDecl("FGameplayTagContainer");
        const int32 ExpectedReturn = Engine->GetTypeIdByDecl(ReturnType);
        const int32 ExpectedArgument = Engine->GetTypeIdByDecl("int32");
        int32 Exact = 0;
        if (Type) for (asUINT Index = 0; Index < Type->GetMethodCount(); ++Index)
        {
            auto* Candidate = Type->GetMethodByIndex(Index);
            if (FCStringAnsi::Strcmp(Candidate->GetName(), Name) != 0) continue;
            UE_LOG(LogTemp, Display, TEXT("BindReg VM method=%s"), UTF8_TO_TCHAR(Candidate->GetDeclaration(false, false, true)));
            if (Candidate->GetFuncType() != asFUNC_SYSTEM || Candidate->GetObjectType() != Type
                || !Candidate->IsReadOnly() || Candidate->GetParamCount() != 1) continue;
            asDWORD ReturnFlags = asTM_NONE, ArgumentFlags = asTM_NONE;
            int32 Argument = 0;
            if (Candidate->GetReturnTypeId(&ReturnFlags) == ExpectedReturn && ReturnFlags == asTM_NONE
                && Candidate->GetParam(0, &Argument, &ArgumentFlags) >= 0 && Argument == ExpectedArgument
                && ArgumentFlags == asTM_NONE) ++Exact;
        }
        TestEqual(FString::Printf(TEXT("one exact plugin-owned FGameplayTagContainer::%s"), UTF8_TO_TCHAR(Name)), Exact, 1);
    };
    TagMethod("IsValidIndex", "bool");
    TagMethod("GetByIndex", "FGameplayTag");
    Method("FAssetData", "FPrimaryAssetId GetPrimaryAssetId() const");
    Method("FAssetData", "bool IsTopLevelAsset() const");
    TestEqual(TEXT("GameplayTags methods have plugin provenance"), AngelscriptAutoBind::Direct::GetGameplayTagsProvenanceLedger().Num(), 2);
    TestEqual(TEXT("AssetRegistry methods have plugin provenance"), AngelscriptAutoBind::Direct::GetAssetRegistryProvenanceLedger().Num(), 2);
    const auto& GlobalProvenance = AngelscriptAutoBind::GetAutoBindProvenanceLedger();
    for (const auto* Local : {&AngelscriptAutoBind::Direct::GetGameplayTagsProvenanceLedger(),
                             &AngelscriptAutoBind::Direct::GetAssetRegistryProvenanceLedger()})
        for (const auto& Item : *Local)
        {
            const auto* Published = GlobalProvenance.Find(Item.Key);
            TestTrue(TEXT("curated global provenance equals the plugin ledger"), Published && *Published == Item.Value);
        }
    int32 AnimationDescriptors = 0;
    for (const auto& Descriptor : AngelscriptAutoBind::GetSubmittedGeneratedVirtualOverrideDescriptors())
        if (Descriptor.StableId.StartsWith(TEXT("AngelscriptAutoBind.Generated.AnimInstance."))) ++AnimationDescriptors;
    TestEqual(TEXT("five plugin-owned animation descriptors exist without a project submission"), AnimationDescriptors, 5);
    auto& Config = AngelscriptAutoBind::FAutoBindRegistry::Get();
    auto RestoreConfig = Config.PreserveStateForTesting();
    auto& Overrides = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
    auto RestoreOverrides = Overrides.PreserveStateForTesting();
    ON_SCOPE_EXIT { RestoreOverrides(); RestoreConfig(); };
    Config.ResetForTesting();
    Config.SetEnabledForTesting(false);
    Overrides.ResetForTesting();
    TestTrue(TEXT("plugin descriptors activate without a project Direct module"), Overrides.ActivateEpoch(0xCB01));
    TestTrue(TEXT("plugin descriptor epoch remains active with project selection off"), Overrides.IsActiveEpoch(0xCB01));
    TestTrue(TEXT("plugin descriptors materialize without project plan entries"), Overrides.MaterializeSubmittedGeneratedVirtualOverrides(0xCB01));
    TestTrue(TEXT("materialized plugin descriptor reaches lifecycle validation with project selection off"),
        Overrides.InvokeGeneratedVirtualOverride(TEXT("AngelscriptAutoBind.Generated.AnimInstance.UAnimInstance.NativeUpdateAnimation"), nullptr)
        == AngelscriptAutoBind::EAutoBindOverrideInvocationResult::LifecycleRejected);
    return true;
}
#endif

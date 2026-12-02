// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
#include "Shared/SoloASBridgeReflection.h"
#include "UObject/Class.h"
#include "Targeting/AbilityTask_WaitTargetData_MixinLibrary.h"
#include "Effects/ActiveGameplayEffectHandle_MixinLibrary.h"
#include "Targeting/GameplayAbilityTargetActor_MixinLibrary.h"
#include "Targeting/GameplayAbilityTargetDataHandle_MixinLibrary.h"
#include "Targeting/GameplayAbilityTargetingLocationInfo_MixinLibrary.h"
#include "GameplayCues/SoloGameplayCueNotify_Burst.h"
#include "Effects/SoloGameplayEffectExecutionCalculation.h"
#include "AbilitySystem/SoloAbilitySystemComponentMixinLibrary.h"
#include "Abilities/SoloGameplayAbilityMixinLibrary.h"
#include "Effects/SoloGameplayEffectCustomExecutionParametersMixinLibrary.h"
#include "Effects/SoloGameplayEffectSpecMixinLibrary.h"
#include "Effects/SoloGameplayModifierEvaluatedDataMixinLibrary.h"
#include "Mixin/GameplayEffectSpecHandleMixinLibrary.h"
#include "Mixin/GameplayCueParametersMixinLibrary.h"
#include "Mixin/GameplayEffectCustomExecutionParametersMixinLibrary.h"
class FAngelscriptGameplayAbilitiesBindingsModule final : public IModuleInterface
{
public:
 bool SupportsDynamicReloading() override { return false; }
 void StartupModule() override
 {
  FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptManualBindCore");
  FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptGAS");
 }
};
IMPLEMENT_MODULE(FAngelscriptGameplayAbilitiesBindingsModule, AngelscriptGameplayAbilitiesBindings)

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AngelscriptManager.h"
#include "AngelscriptInclude.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAngelscriptGameplayAbilitiesBindingsOwnershipTest,
    "SoloAS.Packs.Ownership.GameplayAbilities",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAngelscriptGameplayAbilitiesBindingsOwnershipTest::RunTest(const FString& Parameters)
{
    asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
    if (!TestNotNull(TEXT("script engine"), Engine)) return false;
    TestTrue(TEXT("AngelscriptGAS is loaded alongside the GameplayAbilities pack"), FModuleManager::Get().IsModuleLoaded(FName(TEXT("AngelscriptGAS"))));
    auto CountMethods = [this, Engine](const char* TypeName, const char* MethodName, int32 Expected)
    {
        asITypeInfo* Type = Engine->GetTypeInfoByName(TypeName);
        if (!TestNotNull(UTF8_TO_TCHAR(TypeName), Type)) return;
        int32 Count = 0;
        for (asUINT Index = 0; Index < Type->GetMethodCount(); ++Index)
            if (FCStringAnsi::Strcmp(Type->GetMethodByIndex(Index)->GetName(), MethodName) == 0)
                ++Count;
        TestEqual(FString::Printf(TEXT("%s.%s has one owner per overload"), UTF8_TO_TCHAR(TypeName), UTF8_TO_TCHAR(MethodName)), Count, Expected);
    };

    UClass* ActiveHandleMixin = UActiveGameplayEffectHandle_MixinLibrary::StaticClass();
    TestNull(TEXT("pack mixin omits GAS IsValid"), ActiveHandleMixin->FindFunctionByName(TEXT("BP_IsValid")));
    TestNull(TEXT("pack mixin omits GAS WasSuccessfullyApplied"), ActiveHandleMixin->FindFunctionByName(TEXT("BP_WasSuccessfullyApplied")));
    TestNull(TEXT("pack mixin omits GAS Invalidate"), ActiveHandleMixin->FindFunctionByName(TEXT("BP_Invalidate")));
    CountMethods("FActiveGameplayEffectHandle", "IsValid", 1);
    CountMethods("FActiveGameplayEffectHandle", "WasSuccessfullyApplied", 1);
    CountMethods("FActiveGameplayEffectHandle", "Invalidate", 1);

    UFunction* Original = UGameplayEffectSpecHandleMixinLibrary::StaticClass()->FindFunctionByName(TEXT("GetSpec"));
    ESoloASBridgeFunctionTrait Traits = ESoloASBridgeFunctionTrait::None;
    TestTrue(TEXT("original GAS reflected function remains native"), Original && Original->HasAnyFunctionFlags(FUNC_Native));
    TestFalse(TEXT("pack preserves the GAS reflected declaration"), SoloASBridge::GetFunctionTraits(Original, Traits) && EnumHasAnyFlags(Traits, ESoloASBridgeFunctionTrait::NotInAngelscript));
    FGameplayEffectSpecHandle Handle(new FGameplayEffectSpec());
    TestTrue(TEXT("upstream native GetSpec keeps the actual spec"), &UGameplayEffectSpecHandleMixinLibrary::GetSpec(Handle) == Handle.Data.Get());
    CountMethods("FGameplayEffectSpecHandle", "GetSpec", 2);
    CountMethods("FGameplayCueParameters", "GetSourceObject", 1);
    CountMethods("FGameplayEffectCustomExecutionParameters", "AttemptCalculateTransientAggregatorMagnitude", 1);
    CountMethods("FGameplayEffectCustomExecutionParameters", "TryCalculateTransientAggregatorMagnitude", 1);
    CountMethods("FGameplayModifierEvaluatedData", "GetAttributeName", 1);
    CountMethods("FGameplayAttribute", "GetName", 1);
    CountMethods("UAbilitySystemComponent", "SetNumericAttributeBase", 1);
    CountMethods("UAbilitySystemComponent", "ApplyModToAttribute", 1);
    CountMethods("UAbilitySystemComponent", "HasAnyMatchingGameplayTags_Inf", 1);
    CountMethods("UAbilitySystemComponent", "HasMatchingGameplayTag_Inf", 1);
    CountMethods("UAbilitySystemComponent", "GetOwnedGameplayTags_Inf", 1);
    CountMethods("FGameplayEffectQuery", "GetIgnoreHandles", 1);
    CountMethods("FGameplayEffectQuery", "SetIgnoreHandles", 1);
    CountMethods("UAbilityTask_WaitGameplayEvent", "GetTag", 1);
    CountMethods("UAbilityTask_WaitGameplayEvent", "SetTag", 1);
    CountMethods("UAbilityTask_WaitGameplayTag", "GetTag", 1);
    CountMethods("UAbilityTask_WaitGameplayTag", "SetTag", 1);

    return true;
}
#endif

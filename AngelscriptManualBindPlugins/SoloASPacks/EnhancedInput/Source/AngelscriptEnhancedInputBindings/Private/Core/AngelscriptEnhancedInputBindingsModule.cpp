// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
#include "UObject/Class.h"
#include "Mixin/EnhancedInputSubsystemsMixinLibrary.h"
#include "Mixin/InputActionValueMixinLibrary.h"
namespace AngelscriptAutoBind { void InstallEnhancedInputProjectAdapter(); void UninstallEnhancedInputProjectAdapter(); }
class FAngelscriptEnhancedInputBindingsModule final : public IModuleInterface
{
public:
 bool SupportsDynamicReloading() override { return false; }
 void StartupModule() override
 {
  FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptManualBindCore");
  FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptEnhancedInput");
  AngelscriptAutoBind::InstallEnhancedInputProjectAdapter();
 }
 void ShutdownModule() override
 {
  AngelscriptAutoBind::UninstallEnhancedInputProjectAdapter();
 }
};
IMPLEMENT_MODULE(FAngelscriptEnhancedInputBindingsModule, AngelscriptEnhancedInputBindings)

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AngelscriptManager.h"
#include "AngelscriptInclude.h"
#include "EnhancedInputDirect.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAngelscriptEnhancedInputBindingsOwnershipTest,
    "SoloAS.Packs.Ownership.EnhancedInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAngelscriptEnhancedInputBindingsOwnershipTest::RunTest(const FString& Parameters)
{
    asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
    if (!TestNotNull(TEXT("script engine"), Engine)) return false;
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

    const FInputActionValue Value(FVector2D(2.0, 3.0));
    TestTrue(TEXT("original EI value binding preserves native value"), Value.Get<FVector2D>() == FVector2D(2.0, 3.0));
    UFunction* Original = FindObject<UClass>(nullptr, TEXT("/Script/AngelscriptEnhancedInput.InputActionValueMixinLibrary"))->FindFunctionByName(TEXT("GetMagnitudeSq"));
    TestTrue(TEXT("original EI mixin remains native"), Original && Original->HasAnyFunctionFlags(FUNC_Native));
    CountMethods("FInputActionValue", "GetMagnitudeSq", 1);
    CountMethods("FInputActionValue", "Reset", 1);
    auto* Profile = Engine->GetTypeInfoByDecl("UEnhancedPlayerMappableKeyProfile");
    const int32 ExpectedReturn = Engine->GetTypeIdByDecl("TRawPtr<FPlayerKeyMapping>");
    const int32 ExpectedArgument = Engine->GetTypeIdByDecl("FMapPlayerKeyArgs");
    int32 ExactNative = 0;
    if (Profile) for (asUINT Index = 0; Index < Profile->GetMethodCount(); ++Index)
    {
        auto* Method = Profile->GetMethodByIndex(Index);
        if (FCStringAnsi::Strcmp(Method->GetName(), "FindKeyMapping") != 0) continue;
        UE_LOG(LogTemp, Display, TEXT("BindReg VM method=%s"), UTF8_TO_TCHAR(Method->GetDeclaration(false, false, true)));
        if (Method->GetFuncType() != asFUNC_SYSTEM || Method->GetObjectType() != Profile
            || !Method->IsReadOnly() || Method->GetParamCount() != 1) continue;
        asDWORD ReturnFlags = asTM_NONE, ArgumentFlags = asTM_NONE;
        int32 Argument = 0;
        if (Method->GetReturnTypeId(&ReturnFlags) == ExpectedReturn && ReturnFlags == asTM_NONE
            && Method->GetParam(0, &Argument, &ArgumentFlags) >= 0 && Argument == ExpectedArgument
            && ArgumentFlags == (asTM_INREF | asTM_CONST)) ++ExactNative;
    }
    TestEqual(TEXT("one exact curated native FindKeyMapping independently of project selection"), ExactNative, 1);
    TestEqual(TEXT("native FindKeyMapping has plugin provenance"), AngelscriptAutoBind::Direct::GetEnhancedInputProvenanceLedger().Num(), 1);
    for (const auto& Item : AngelscriptAutoBind::Direct::GetEnhancedInputProvenanceLedger())
    {
        const auto* Published = AngelscriptAutoBind::GetAutoBindProvenanceLedger().Find(Item.Key);
        TestTrue(TEXT("curated EI global provenance equals the plugin ledger"), Published && *Published == Item.Value);
    }

    return true;
}
#endif

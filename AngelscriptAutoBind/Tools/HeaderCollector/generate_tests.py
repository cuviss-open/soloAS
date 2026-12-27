#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Generate catalog signature checks and a value-receiver behavioral prototype."""
import argparse
import contextlib
import concurrent.futures
import hashlib
import io
import json
import multiprocessing
import os
import pathlib
import re
import sys
import time
from types import SimpleNamespace

import module_collect as mc
import dual_backend
import registration_expectations as expectations
import plain_values

ALIASES = {'int32': 'int', 'uint32': 'uint', 'signed char': 'int8', 'unsigned char': 'uint8',
           'short': 'int16', 'unsigned short': 'uint16', 'unsigned int': 'uint',
           'long long': 'int64', 'unsigned long long': 'uint64', 'float': 'float32', 'double': 'float64'}
ORACLE_UHT_RESULTS = {'bool', 'int32', 'float', 'double', 'uint8', 'FName', 'FString', 'FText'}
VALUE_QUERY_CONSTRUCTION_EXCEPTIONS = {
    'FSoundConcurrencySettings': 'Stock consumer link failed because the default constructor is not exported.',
    'FActiveGameplayCueContainer': 'Stock consumer link failed because its FFastArraySerializer base constructor/destructor are not exported.',
    'FSpecularProfileStruct': 'Stock consumer link failed because the default constructor is not exported.',
    'FToonProfileStruct': 'Stock consumer link failed because the default constructor is not exported.',
}
VALUE_QUERY_BEHAVIOR_EXCEPTIONS = {
    'FAnimNode_Base::GetNodeIndex': 'Stock consumer behavior oracle terminated on the default-constructed owner; a deterministic native state recipe is not established.',
    'FRealCurve::HasAnyData': 'Stock consumer behavior oracle terminated on the default-constructed owner; a deterministic native state recipe is not established.',
}
VALUE_QUERY_OWNER_BEHAVIOR_EXCEPTIONS = {
    'FStaticMeshSourceModel': 'Stock consumer behavior oracle terminated on a default-constructed source model; deterministic default mesh state is not established.',
    'FTextureSource': 'Stock consumer behavior oracle terminated on a default-constructed texture source; valid texture data state is not established.',
    'FGameplayAttribute': 'Stock consumer behavior oracle terminated on a default-constructed attribute; a backing property is required for a valid attribute state.',
}
VALUE_QUERY_BATCH_SIZE = 32
DIRECT_BINDING_FILE_SIZE = 300
DIRECT_BINDING_BATCH_SIZE = 32
GAMEPLAY_TAGS_GENERATED_DIRECT_OWNER_IDS = {
    'GameplayTags|FGameplayTagContainer::GetByIndex|FGameplayTag{c=0,r=0,p=0,o=value}(int{c=0,r=0,p=0,o=value}) const',
    'GameplayTags|FGameplayTagContainer::IsValidIndex|bool{c=0,r=0,p=0,o=value}(int{c=0,r=0,p=0,o=value}) const',
}
SCRIPT_TEMPLATE_FAMILIES = {
    'TDelegate', 'TMulticastDelegate', 'TSharedPtr', 'TSharedRef', 'TWeakPtr', 'TUniquePtr', 'TRawPtr',
    'TArray', 'TSet', 'TMap', 'TMultiMap', 'TOptional', 'TObjectPtr', 'TWeakObjectPtr',
    'TSoftObjectPtr', 'TSoftClassPtr', 'TSubclassOf',
}


HAS_METHOD_SOURCE = [
    'static bool AutoBindHasMethod(asIScriptEngine* Engine, asITypeInfo* Type, const char* Name,',
    '                               const char* ReturnType, std::initializer_list<const char*> Parameters, bool bReadOnly) {',
    '    const int ExpectedReturnTypeId = Engine->GetTypeIdByDecl(ReturnType);',
    '    if (ExpectedReturnTypeId < 0) return false;',
    '    for (asITypeInfo* CurrentType = Type; CurrentType; CurrentType = CurrentType->GetBaseType()) {',
    '        for (asUINT Index = 0; Index < CurrentType->GetMethodCount(); ++Index) {',
    '            auto* Function = CurrentType->GetMethodByIndex(Index);',
    '            if (!Function || FCStringAnsi::Strcmp(Function->GetName(), Name) != 0',
    '                || Function->IsReadOnly() != bReadOnly || Function->GetReturnTypeId() != ExpectedReturnTypeId',
    '                || Function->GetParamCount() != Parameters.size()) continue;',
    '            bool bMatches = true;',
    '            asUINT ParameterIndex = 0;',
    '            for (const char* ParameterType : Parameters) {',
    '                const int ExpectedParameterTypeId = Engine->GetTypeIdByDecl(ParameterType);',
    '                int ActualParameterTypeId = -1;',
    '                bMatches &= ExpectedParameterTypeId >= 0',
    '                    && Function->GetParam(ParameterIndex++, &ActualParameterTypeId) >= 0',
    '                    && ActualParameterTypeId == ExpectedParameterTypeId;',
    '            }',
    '            if (bMatches) return true;',
    '        }',
    '    }',
    '    return false;',
    '}'
]


# AngelScript callable identity excludes the return type (except conversion operators).
REGISTRATION_METHOD_SOURCE = [line.replace(' || Function->GetReturnTypeId() != ExpectedReturnTypeId', '')
                              for line in HAS_METHOD_SOURCE]


def method_policy_source(section):
    path = mc.HERE.parents[1] / 'Source/AngelscriptAutoBindGenerator/Private/AngelscriptAutoBindMethodPolicy.inl'
    source = path.read_text(encoding='utf-8')
    body = source.split('// BEGIN ' + section + '\n', 1)[1].split('// END ' + section, 1)[0]
    return body.replace('AUTOBIND_METHOD_PARAMETERS', 'std::initializer_list<const char*>').splitlines()


METHOD_OWNER_IDENTITY_SOURCE = method_policy_source('METHOD_OWNER_IDENTITY_SOURCE')


NATIVE_DESCENDANT_METHOD_SOURCE = method_policy_source('NATIVE_DESCENDANT_METHOD_SOURCE')


def product_alias_modules():
    """Use product descriptor module identities, never consumer class/name prefixes."""
    product_plugins = {
        'Angelscript', 'SoloASBridge', 'AngelscriptManualBindCore', 'AngelscriptAutoBind',
        'SoloASCoreExtensions', 'AngelscriptModKit',
        'AngelscriptGAS', 'AngelscriptEnhancedInput', 'AngelscriptCommonUIBindings',
        'AngelscriptPCGBindings', 'AngelscriptNiagaraBindings', 'AngelscriptGameplayGraphBindings',
        'AngelscriptGameFeaturesBindings', 'AngelscriptGameplayAbilitiesBindings',
        'AngelscriptEnhancedInputBindings',
    }
    product_root = mc.HERE.parents[1].parent
    descriptors = [path for pattern in ('*/*.uplugin', '*/*/*.uplugin', '*/*/*/*.uplugin', '*/*/*/*/*.uplugin')
                   for path in product_root.glob(pattern)
                   if path.stem in product_plugins and '.local' not in path.relative_to(product_root).parts]
    return sorted({row['Name'] for path in descriptors
                   for row in mc.read(path).get('Modules', [])})


def product_alias_owner_source(modules=None):
    modules = product_alias_modules() if modules is None else modules
    lines = [
        'static bool AutoBindIsProductAliasOwner(const asITypeInfo* Type) {',
        '    const UClass* Class = Type ? FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() : nullptr;',
        '    if (!Class) return false;',
        '    const FName Package = Class->GetOutermost()->GetFName();',
    ]
    lines += ['    if (Package == FName(TEXT("/Script/' + name + '"))) return true;' for name in modules]
    return lines + ['    return false;', '}']


EXISTING_VIRTUAL_DESCENDANT_SOURCE = [
    'static bool AutoBindExistingVirtualDescendant(asIScriptEngine* Engine, const UClass* NativeOwner, const char* Name) {',
    '    for (asUINT I = 0; I < Engine->GetObjectTypeCount(); ++I) {',
    '        auto* Type = Engine->GetObjectTypeByIndex(I);',
    '        if (!Type || (Type->GetFlags() & asOBJ_SCRIPT_OBJECT) != 0) continue;',
    '        const UClass* Native = FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass();',
    '        if (!Native || Native == NativeOwner || !Native->IsChildOf(NativeOwner)) continue;',
    '        for (asUINT M = 0; M < Type->GetMethodCount(); ++M) {',
    '            auto* Method = Type->GetMethodByIndex(M);',
    '            if (Method && !Method->IsPrivate() && !Method->IsProtected()',
    '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
    '        }',
    '    }',
    '    return false;',
    '}'
]


REGISTRATION_SOURCE = r"""// Generated; compile in an Editor automation module with Json, AutoBindMcp and Foundation dependencies.
#include "Modules/ModuleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Crc.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "AngelscriptAutoBindMcpProvider.h"
#include "AngelscriptManualBindCoreRegistry.h"
#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "AngelscriptManager.h"
#include "AngelscriptInclude.h"
#include "AngelscriptDocs.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "AutoBindCoverageOracle.h"
using namespace AngelscriptAutoBind::Mcp;
using namespace AngelscriptAutoBind::Foundation;
struct FAutoBindCatalogKey {
    FString Text;
    bool operator==(const FAutoBindCatalogKey& Other) const { return Text.Equals(Other.Text, ESearchCase::CaseSensitive); }
    friend uint32 GetTypeHash(const FAutoBindCatalogKey& Value) { return FCrc::StrCrc32(*Value.Text); }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindGeneratedRegistration, "AngelscriptAutoBind.Generated.ScaleRegistration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindGeneratedRegistration::RunTest(const FString&) {
    FString Text;
    TSharedPtr<FJsonObject> Plan;
    if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Config/AutoBindGeneratedTestPlan.json")))
        || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Plan) || !Plan.IsValid()) {
        AddError(TEXT("generated registration plan is missing or invalid")); return false;
    }
    auto& Provider = FApiCatalogProvider::Get();
    if (!Provider.Refresh(false, false)) { AddError(TEXT("catalog refresh failed")); return false; }
    const auto Snapshot = Provider.GetSnapshot();
    if (!Snapshot.bReady || Snapshot.bStaleAfterFailedReload) { AddError(TEXT("catalog is not current")); return false; }
    // Record positive native identities through public APIs; unmapped entries stay unknown.
    TSet<FString> ReflectedPaths;
    auto* ScriptEngine = FAngelscriptManager::Get().GetScriptEngine();
    if (!ScriptEngine) { AddError(TEXT("script engine is unavailable")); return false; }
    // These optional owners are present in the complete selected Engine/GAS input.
    if (auto* History = ScriptEngine->GetTypeInfoByDecl("FDebugFloatHistory")) {
        TestNotNull(TEXT("array scalar aliases remain valid application declarations"),
            History->GetMethodByDecl("TArray<float32> GetSamples() const"));
    }
    if (auto* Handle = ScriptEngine->GetTypeInfoByDecl("FGameplayAbilityTargetDataHandle")) {
        int EqualsCount = 0;
        for (asUINT I = 0; I < Handle->GetMethodCount(); ++I) {
            auto* Method = Handle->GetMethodByIndex(I);
            if (!Method || FCStringAnsi::Strcmp(Method->GetName(), "opEquals") != 0
                || !Method->IsReadOnly() || Method->GetParamCount() != 1) continue;
            int Parameter = -1;
            Method->GetParam(0, &Parameter);
            if (Parameter == Handle->GetTypeId()) ++EqualsCount;
        }
        TestEqual(TEXT("manual equality retains one callable owner"), EqualsCount, 1);
    }
    const auto ObserveFunction = [&ReflectedPaths](asIScriptFunction* Function) {
        if (!Function || Function->IsPrivate() || Function->IsProtected()) return;
        if (UFunction* Native = FAngelscriptDocs::LookupAngelscriptFunction(Function->GetId()))
            ReflectedPaths.Add(Native->GetPathName());
    };
    for (asUINT I = 0; I < ScriptEngine->GetGlobalFunctionCount(); ++I)
        ObserveFunction(ScriptEngine->GetGlobalFunctionByIndex(I));
    TMap<void*, UStruct*> NativeTypes;
    for (TObjectIterator<UStruct> It; It; ++It) {
        if ((It->IsA<UClass>() || It->IsA<UScriptStruct>()) && It->GetOutermost()->GetName().StartsWith(TEXT("/Script/")))
            NativeTypes.Add(*It, *It);
    }
    for (asUINT I = 0; I < ScriptEngine->GetObjectTypeCount(); ++I) {
        auto* Type = ScriptEngine->GetObjectTypeByIndex(I);
        if (!Type) continue;
        for (asUINT M = 0; M < Type->GetMethodCount(); ++M) ObserveFunction(Type->GetMethodByIndex(M));
        UStruct* const* Native = NativeTypes.Find(Type->GetUserData());
        if (!Native) continue;
        ReflectedPaths.Add((*Native)->GetPathName());
        TMap<int32, FString> UniqueOffsets;
        TSet<int32> AmbiguousOffsets;
        for (TFieldIterator<FProperty> P(*Native); P; ++P) {
            const int32 Offset = P->GetOffset_ForInternal();
            if (UniqueOffsets.Contains(Offset)) AmbiguousOffsets.Add(Offset);
            else UniqueOffsets.Add(Offset, P->GetPathName());
        }
        for (asUINT P = 0; P < Type->GetPropertyCount(); ++P) {
            bool Private = false, Protected = false;
            int Offset = INDEX_NONE;
            if (Type->GetProperty(P, nullptr, nullptr, &Private, &Protected, &Offset) < 0 || Private || Protected) continue;
            if (const FString* Path = UniqueOffsets.Find(Offset); Path && !AmbiguousOffsets.Contains(Offset)) ReflectedPaths.Add(*Path);
        }
    }
    TArray<FString> SortedPaths = ReflectedPaths.Array();
    SortedPaths.Sort();
    TArray<TSharedPtr<FJsonValue>> Observations;
    for (const auto& Path : SortedPaths) {
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("reflectionPath"), Path);
        Item->SetBoolField(TEXT("registered"), true);
        Observations.Add(MakeShared<FJsonValueObject>(Item));
    }
    auto Coverage = MakeShared<FJsonObject>();
    Coverage->SetBoolField(TEXT("complete"), false);
    Coverage->SetStringField(TEXT("source"), TEXT("public-sdk-runtime-docs-and-unique-native-property-offsets"));
    Coverage->SetArrayField(TEXT("symbols"), Observations);
    FString CoverageText;
    FJsonSerializer::Serialize(Coverage, TJsonWriterFactory<>::Create(&CoverageText));
    if (!FFileHelper::SaveStringToFile(CoverageText, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AutoBindHeaderReflectionCoverage.json")))) {
        AddError(TEXT("could not write native reflection coverage")); return false;
    }
    const auto Key = [](const FString& Kind, const FString& Scope, const FString& Name) {
        return FAutoBindCatalogKey{FString::Printf(TEXT("%d:%s%d:%s%d:%s"), Kind.Len(), *Kind, Scope.Len(), *Scope, Name.Len(), *Name)};
    };
    TMultiMap<FAutoBindCatalogKey, int32> CaseProbe;
    CaseProbe.Add(Key(TEXT("method"), TEXT("Owner"), TEXT("Call")), 1);
    CaseProbe.Add(Key(TEXT("method"), TEXT("Owner"), TEXT("call")), 2);
    TArray<int32> ExactUpper, ExactLower;
    CaseProbe.MultiFind(Key(TEXT("method"), TEXT("Owner"), TEXT("Call")), ExactUpper);
    CaseProbe.MultiFind(Key(TEXT("method"), TEXT("Owner"), TEXT("call")), ExactLower);
    TestEqual(TEXT("case-sensitive upper identifier lookup"), ExactUpper.Num(), 1);
    TestEqual(TEXT("case-sensitive lower identifier lookup"), ExactLower.Num(), 1);
    TMultiMap<FAutoBindCatalogKey, const FApiSymbol*> Index;
    for (const auto& Symbol : Snapshot.Symbols) {
        if (!Symbol.bAvailable || Symbol.Origin != EApiOrigin::Cpp) continue;
        const FString Scope = (Symbol.Kind == EApiSymbolKind::Method || Symbol.Kind == EApiSymbolKind::EnumValue || Symbol.Kind == EApiSymbolKind::Property)
            ? Symbol.Owner : Symbol.Namespace;
        Index.Add(Key(GetApiSymbolKindName(Symbol.Kind), Scope, Symbol.Name), &Symbol);
    }
    const auto MatchType = [](const FApiCallableType& Actual, const FString& Declaration) {
        FTypeSnapshot Expected;
        return Actual.Knownness == EApiCallableTypeKnownness::Known
            && ResolveTypeByDeclaration(Declaration, Expected) && Actual.TypeId == Expected.TypeId;
    };
    TSharedRef<FJsonObject> SkipReport = MakeShared<FJsonObject>();
    const auto& RuntimeSkips = AngelscriptAutoBind::GetGeneratedBindingSkips();
    for (const auto& Skip : RuntimeSkips) SkipReport->SetStringField(Skip.Key, Skip.Value);
    FString SkipText;
    if (!FJsonSerializer::Serialize(SkipReport, TJsonWriterFactory<>::Create(&SkipText))
        || !FFileHelper::SaveStringToFile(SkipText, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AutoBindRegistrationSkips.json")))) {
        AddError(TEXT("could not write conditional registration skips")); return false;
    }
    int32 Unexplained = 0;
    const auto HasExplainedConditionalSkip = [&RuntimeSkips](const TSharedPtr<FJsonObject>& Case, int32 ExactMatches) {
        if (ExactMatches != 0 || !Case->HasField(TEXT("conditional"))) return false;
        const FString* ActualReason = RuntimeSkips.Find(Case->GetStringField(TEXT("id")));
        if (!ActualReason) return false;
        for (const auto& Reason : Case->GetArrayField(TEXT("conditional")))
            if (Reason->AsString() == *ActualReason) return true;
        return false;
    };
    struct FProcessedCaseReceipt {
        FAutomationTestBase& Test;
        FString Id;
        ~FProcessedCaseReceipt() { Test.AddInfo(FString::Printf(TEXT("AutoBind case processed: %s"), *Id)); }
    };
    for (const auto& Value : Plan->GetArrayField(TEXT("cases"))) {
        const auto Case = Value->AsObject();
        FProcessedCaseReceipt Receipt{*this, Case->GetStringField(TEXT("id"))};
        FString RequiredPlugin;
        const TArray<TSharedPtr<FJsonValue>>* DisabledPlugins = nullptr;
        if (Case->TryGetStringField(TEXT("requiresBindingPlugin"), RequiredPlugin)
            && Plan->TryGetArrayField(TEXT("disabledBindingPlugins"), DisabledPlugins)
            && DisabledPlugins->ContainsByPredicate([&](const TSharedPtr<FJsonValue>& Plugin) { return Plugin->AsString() == RequiredPlugin; })) {
            TestFalse(TEXT("consumer excludes the binding provider module"), FModuleManager::Get().IsModuleLoaded(FName(*RequiredPlugin)));
            AddInfo(FString::Printf(TEXT("Consumer-gated registration %s requires %s"), *Case->GetStringField(TEXT("id")), *RequiredPlugin));
            continue;
        }
        FString Exclusion;
        if (Case->TryGetStringField(TEXT("registrationExclusion"), Exclusion)) {
            const FString Module = Case->GetStringField(TEXT("module"));
            const auto& Registry = AngelscriptAutoBind::FAutoBindRegistry::Get();
            TestEqual(TEXT("module exclusion has a declared reason"), Exclusion, FString(TEXT("project-module-mode-disabled")));
            TestFalse(FString::Printf(TEXT("%s excluded module is inactive"), *Case->GetStringField(TEXT("id"))),
                Registry.IsEnabled() && Registry.GetModuleMode(FName(*Module)) == AngelscriptAutoBind::EAutoBindModuleMode::Direct);
            AddInfo(FString::Printf(TEXT("Excluded registration %s: %s"), *Case->GetStringField(TEXT("id")), *Exclusion));
            continue;
        }
        const auto Expected = Case->GetObjectField(TEXT("expected"));
        TArray<const FApiSymbol*> Candidates;
        const FString CatalogKind = Expected->GetStringField(TEXT("catalogKind"));
        const FString ExpectedScope = Expected->GetStringField(TEXT("scope"));
        const FString ExpectedName = Expected->GetStringField(TEXT("name"));
        if (CatalogKind == TEXT("static-field-accessors")) {
            bool FoundAll = true;
            for (const auto& Entry : Expected->GetArrayField(TEXT("accessors"))) {
                const auto Accessor = Entry->AsObject();
                const FString Name = Accessor->GetStringField(TEXT("name"));
                const int ReturnType = ScriptEngine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Accessor->GetStringField(TEXT("returnType"))));
                const auto& Parameters = Accessor->GetArrayField(TEXT("parameters"));
                int32 Exact = 0;
                for (asUINT I = 0; I < ScriptEngine->GetGlobalFunctionCount(); ++I) {
                    auto* Function = ScriptEngine->GetGlobalFunctionByIndex(I);
                    if (!Function || !Function->GetNamespace() || !Function->GetName()
                        || !ExpectedScope.Equals(ANSI_TO_TCHAR(Function->GetNamespace()), ESearchCase::CaseSensitive)
                        || !Name.Equals(ANSI_TO_TCHAR(Function->GetName()), ESearchCase::CaseSensitive)
                        || Function->GetParamCount() != Parameters.Num()) continue;
                    asDWORD ReturnFlags = 0;
                    bool Match = Function->GetReturnTypeId(&ReturnFlags) == ReturnType
                        && ReturnFlags == (asDWORD)Accessor->GetIntegerField(TEXT("returnFlags"));
                    for (int32 P = 0; Match && P < Parameters.Num(); ++P) {
                        const auto Parameter = Parameters[P]->AsObject();
                        int Type = -1; asDWORD Flags = 0;
                        Match = Function->GetParam(P, &Type, &Flags) >= 0
                            && Type == ScriptEngine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Parameter->GetStringField(TEXT("type"))))
                            && Flags == (asDWORD)Parameter->GetIntegerField(TEXT("flags"));
                    }
                    Exact += Match ? 1 : 0;
                }
                FoundAll &= Exact == 1;
            }
            if (!FoundAll && HasExplainedConditionalSkip(Case, 0)) continue;
            Unexplained += FoundAll ? 0 : 1;
            TestTrue(*Case->GetStringField(TEXT("id")), FoundAll);
            continue;
        }
        if (CatalogKind == TEXT("property-or-accessor")) {
            auto* Type = ScriptEngine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*ExpectedScope));
            FString FieldType = Expected->GetStringField(TEXT("returnType"));
            if (FieldType == TEXT("void"))
                FieldType = Expected->GetArrayField(TEXT("parameters"))[0]->AsObject()->GetStringField(TEXT("type"));
            const int ExpectedType = ScriptEngine->GetTypeIdByDecl(TCHAR_TO_UTF8(*FieldType));
            bool Found = false;
            if (Type) for (asUINT I = 0; I < Type->GetPropertyCount(); ++I) {
                const char* Name = nullptr; int TypeId = -1;
                if (Type->GetProperty(I, &Name, &TypeId) >= 0 && Name
                    && ExpectedName.Equals(ANSI_TO_TCHAR(Name), ESearchCase::CaseSensitive)
                    && TypeId == ExpectedType) Found = true;
            }
            if (Type) for (const auto& Accessor : Expected->GetArrayField(TEXT("accessorNames"))) {
                const FString AccessorName = Accessor->AsString();
                const bool Getter = AccessorName.StartsWith(TEXT("Get"), ESearchCase::CaseSensitive);
                const bool Setter = AccessorName.StartsWith(TEXT("Set"), ESearchCase::CaseSensitive);
                if (!Getter && !Setter) continue;
                for (asUINT I = 0; I < Type->GetMethodCount(); ++I) {
                    auto* Method = Type->GetMethodByIndex(I);
                    if (!Method || !AccessorName.Equals(ANSI_TO_TCHAR(Method->GetName()), ESearchCase::CaseSensitive)) continue;
                    if (Getter && Method->GetParamCount() == 0 && Method->IsReadOnly()
                        && Method->GetReturnTypeId() == ExpectedType) Found = true;
                    int ParameterType = -1; asDWORD ParameterFlags = 0;
                    if (Setter && Method->GetParamCount() == 1 && !Method->IsReadOnly()
                        && Method->GetReturnTypeId() == asTYPEID_VOID
                        && Method->GetParam(0, &ParameterType, &ParameterFlags) >= 0
                        && ParameterType == ExpectedType && ParameterFlags == 0) Found = true;
                }
            }
            FString Policy;
            if (!Found && Type && Expected->TryGetStringField(TEXT("nativeExposurePolicy"), Policy)
                && Policy == TEXT("emitter-native-property-flags-and-metadata")) {
                UStruct* Owner = nullptr;
                if (UStruct* const* Native = NativeTypes.Find(Type->GetUserData())) Owner = *Native;
                auto* Property = Owner ? FindFProperty<FProperty>(Owner, *Expected->GetStringField(TEXT("nativeFieldName"))) : nullptr;
                if (Property) {
                    Found = Property->HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintAssignable | CPF_Deprecated)
                        || (Property->HasAnyPropertyFlags(CPF_Edit) && !Property->HasAnyPropertyFlags(CPF_EditConst));
#if WITH_METADATA
                    Found |= Property->HasMetaData(TEXT("NotInAngelscript")) || Property->HasMetaData(TEXT("ScriptReadOnly"))
                        || Property->HasMetaData(TEXT("ScriptReadWrite")) || Property->HasMetaData(TEXT("ScriptEditOnly"));
#endif
                }
            }
            if (!Found && HasExplainedConditionalSkip(Case, 0)) continue;
            Unexplained += Found ? 0 : 1;
            TestTrue(*Case->GetStringField(TEXT("id")), Found);
            continue;
        }
        if (Expected->HasField(TEXT("engineNativeConstructor"))) {
            auto* Type = ScriptEngine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*ExpectedScope));
            TestNotNull(TEXT("native constructor owner registered"), Type);
            int32 Exact = 0;
            if (Type) for (asUINT I = 0; I < Type->GetBehaviourCount(); ++I) {
                asEBehaviours Kind = asBEHAVE_CONSTRUCT;
                auto* Function = Type->GetBehaviourByIndex(I, &Kind);
                const auto& Parameters = Expected->GetArrayField(TEXT("parameters"));
                if (!Function || Kind != asBEHAVE_CONSTRUCT || Function->GetParamCount() != Parameters.Num()) continue;
                bool Match = true;
                for (int32 P = 0; P < Parameters.Num(); ++P) {
                    auto Parameter = Parameters[P]->AsObject();
                    int Id = -1; asDWORD Flags = 0;
                    Function->GetParam(P, &Id, &Flags);
                    Match &= Id == ScriptEngine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Parameter->GetStringField(TEXT("type"))))
                        && Flags == (asDWORD)Parameter->GetIntegerField(TEXT("flags"));
                }
                Exact += Match ? 1 : 0;
            }
            if (Exact == 0 && HasExplainedConditionalSkip(Case, 0)) continue;
            Unexplained += Exact == 1 ? 0 : 1;
            TestEqual(*Case->GetStringField(TEXT("id")), Exact, 1);
            continue;
        }
        if (Expected->HasField(TEXT("engineNativeEquality"))) {
            auto* Type = ScriptEngine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*ExpectedScope));
            TestNotNull(TEXT("native equality owner registered"), Type);
            int32 NamedMethods = 0, ExactMethods = 0;
            const FString* EqualitySkip = RuntimeSkips.Find(Case->GetStringField(TEXT("id")));
            const bool ManualEqualityOwner = EqualitySkip && *EqualitySkip == TEXT("existing-native-method-signature")
                && HasExplainedConditionalSkip(Case, 0);
            if (Type) for (asUINT M = 0; M < Type->GetMethodCount(); ++M) {
                auto* Method = Type->GetMethodByIndex(M);
                if (!Method || FCStringAnsi::Strcmp(Method->GetName(), "opEquals") != 0) continue;
                ++NamedMethods;
                int ParameterType = -1; asDWORD ParameterFlags = 0, ReturnFlags = 0;
                ExactMethods += Method->IsReadOnly() && Method->GetParamCount() == 1
                    && Method->GetReturnTypeId(&ReturnFlags) == asTYPEID_BOOL && ReturnFlags == 0
                    && Method->GetParam(0, &ParameterType, &ParameterFlags) >= 0
                    && ParameterType == Type->GetTypeId()
                    && (ParameterFlags == (asTM_INREF | asTM_CONST)
                        || (ManualEqualityOwner && ParameterFlags == (asTM_INOUTREF | asTM_CONST))) ? 1 : 0;
            }
            if (NamedMethods == 0 && EqualitySkip && *EqualitySkip == TEXT("native-struct-copy-disabled")
                && HasExplainedConditionalSkip(Case, 0)) continue;
            TestEqual(TEXT("one native equality method"), NamedMethods, 1);
            TestEqual(TEXT("exact native equality signature and flags"), ExactMethods, 1);
        }
        Index.MultiFind(Key(CatalogKind, ExpectedScope, ExpectedName), Candidates);
        if (Candidates.IsEmpty() && CatalogKind == TEXT("method")) {
            asITypeInfo* Type = ScriptEngine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*ExpectedScope));
            UStruct* NativeOwner = nullptr;
            if (Type) {
                if (UStruct* const* Native = NativeTypes.Find(Type->GetUserData())) NativeOwner = *Native;
            }
            FString CaseId = Case->GetStringField(TEXT("id"));
            int32 ModuleSeparator = INDEX_NONE;
            if (!NativeOwner && CaseId.FindChar(TEXT('|'), ModuleSeparator)) {
                const FString NativePath = TEXT("/Script/") + CaseId.Left(ModuleSeparator) + TEXT("/") + ExpectedScope;
                NativeOwner = FindObject<UStruct>(nullptr, *NativePath);
            }
            for (UStruct* Super = NativeOwner ? NativeOwner->GetSuperStruct() : nullptr;
                 Super && Candidates.IsEmpty(); Super = Super->GetSuperStruct()) {
                const FString SuperName = Super->GetName();
                Index.MultiFind(Key(CatalogKind, SuperName, ExpectedName), Candidates);
                if (Candidates.IsEmpty()) Index.MultiFind(Key(CatalogKind, TEXT("U") + SuperName, ExpectedName), Candidates);
                if (Candidates.IsEmpty()) Index.MultiFind(Key(CatalogKind, TEXT("A") + SuperName, ExpectedName), Candidates);
                if (Candidates.IsEmpty()) Index.MultiFind(Key(CatalogKind, TEXT("F") + SuperName, ExpectedName), Candidates);
            }
            if (Candidates.IsEmpty() && !HasExplainedConditionalSkip(Case, 0)) {
                TArray<FString> SuperNames;
                for (UStruct* Super = NativeOwner ? NativeOwner->GetSuperStruct() : nullptr;
                     Super; Super = Super->GetSuperStruct()) SuperNames.Add(Super->GetName());
                AddError(FString::Printf(TEXT("No inherited catalog candidate: owner=%s native=%s super_chain=[%s]"),
                    *ExpectedScope, NativeOwner ? *NativeOwner->GetPathName() : TEXT("<unresolved>"),
                    *FString::Join(SuperNames, TEXT(", "))));
            }
        }
        int32 ExactMatches = 0;
        for (const auto* Symbol : Candidates) {
            if (Expected->HasTypedField<EJson::Null>(TEXT("returnType"))) { ++ExactMatches; continue; }
            if (!Symbol->CallableMetadata.IsSet()) continue;
            const auto& Metadata = Symbol->CallableMetadata.GetValue();
            const auto& Parameters = Expected->GetArrayField(TEXT("parameters"));
            bool Matches = Metadata.Parameters.Num() == Parameters.Num()
                && Metadata.bReadOnly == Expected->GetBoolField(TEXT("readOnly"))
                && MatchType(Metadata.ReturnType, Expected->GetStringField(TEXT("returnType")));
            if (Expected->HasField(TEXT("returnFlags")))
                Matches &= Metadata.ReturnType.Flags == uint32(Expected->GetIntegerField(TEXT("returnFlags")));
            FString Handle;
            if (Expected->TryGetStringField(TEXT("returnObjectHandle"), Handle)) {
                const int32 Mask = asTYPEID_OBJHANDLE | asTYPEID_HANDLETOCONST;
                Matches &= (Metadata.ReturnType.TypeId & Mask) == (asTYPEID_OBJHANDLE
                    | (Handle == TEXT("const") ? asTYPEID_HANDLETOCONST : 0));
            }
            bool bExactNativeSignature = false;
            Expected->TryGetBoolField(TEXT("exactNativeSignature"), bExactNativeSignature);
            for (int32 P = 0; Matches && P < Parameters.Num(); ++P) {
                const auto Parameter = Parameters[P]->AsObject();
                const uint32 ExpectedFlags = uint32(Parameter->GetIntegerField(TEXT("flags")));
                const uint32 ActualFlags = Metadata.Parameters[P].Flags;
                const bool bReferenceMatches = bExactNativeSignature ? ActualFlags == ExpectedFlags
                    : ExpectedFlags == uint32(asTM_OUTREF)
                    ? ActualFlags == uint32(asTM_OUTREF) : ExpectedFlags == 0
                    ? ActualFlags == 0 || (ActualFlags & 4u) != 0
                    : (ActualFlags & 3u) != 0
                        && (ExpectedFlags & 4u) == (ActualFlags & 4u)
                        && ((ExpectedFlags & 4u) != 0 || (ExpectedFlags & 3u) == (ActualFlags & 3u));
                Matches &= MatchType(Metadata.Parameters[P], Parameter->GetStringField(TEXT("type")))
                    && bReferenceMatches;
            }
            ExactMatches += Matches ? 1 : 0;
        }
        if (ExactMatches == 0 && HasExplainedConditionalSkip(Case, ExactMatches)) {
            const FString* ActualReason = RuntimeSkips.Find(Case->GetStringField(TEXT("id")));
            AddInfo(FString::Printf(TEXT("Conditional registration %s skipped: %s"),
                *Case->GetStringField(TEXT("id")), **ActualReason));
            continue;
        }
        if (ExactMatches != 1) {
            ++Unexplained;
            for (const auto* Symbol : Candidates) {
                if (!Symbol->CallableMetadata.IsSet()) continue;
                const auto& Metadata = Symbol->CallableMetadata.GetValue();
                TArray<FString> ActualParameters;
                for (const auto& Parameter : Metadata.Parameters) {
                    ActualParameters.Add(FString::Printf(TEXT("%s type_id=%d flags=%u"),
                        *Parameter.Declaration, Parameter.TypeId, Parameter.Flags));
                }
                AddError(FString::Printf(TEXT("Catalog candidate: %s; return=%s type_id=%d flags=%u; params=[%s]; read_only=%d"),
                    *Symbol->Declaration, *Metadata.ReturnType.Declaration, Metadata.ReturnType.TypeId,
                    Metadata.ReturnType.Flags, *FString::Join(ActualParameters, TEXT(", ")), Metadata.bReadOnly));
            }
        }
        TestEqual(*Case->GetStringField(TEXT("id")), ExactMatches, 1);
    }
    TestEqual(TEXT("unexplained registration entries"), Unexplained, 0);
    return !HasAnyErrors();
}
"""


def symbol_scope(symbol):
    return symbol.get('owner') or symbol.get('namespace') or symbol['canonicalName'].rpartition('::')[0]


class UnsupportedScriptType(ValueError):
    def __init__(self, reason, spelling):
        super().__init__(reason + ': ' + spelling)
        self.reason = reason
        self.spelling = spelling


def script_type(value, scope='', runtime_types=frozenset()):
    canonical = value.get('canonicalName', '')
    source_spelling = value.get('sourceSpelling') or canonical
    raw_template = mc._template_parts(mc.strip_top_level_cv(source_spelling))
    if raw_template and raw_template[0] == 'TWeakObjectPtr' \
            and not mc.weak_object_pointer_shape_supported(source_spelling, runtime_types):
        raise ValueError('TWeakObjectPtr requires a registered, non-const UObject class subtype: ' + source_spelling)
    source_name = mc.base_type({'canonicalName': source_spelling, 'sourceSpelling': source_spelling})
    canonical_name = mc.base_type({'canonicalName': canonical or source_spelling,
                                   'sourceSpelling': canonical or source_spelling})
    source_template = mc._template_parts(source_name)
    source_is_script_type = (source_name in mc.SCALARS or source_name in runtime_types
                             or (source_template and source_template[0] in SCRIPT_TEMPLATE_FAMILIES)
                             or value.get('pointer') or source_name in getattr(runtime_types, 'object_types', frozenset()))
    name = source_name if source_is_script_type else canonical_name
    template = mc._template_parts(name)
    if template and template[0] not in SCRIPT_TEMPLATE_FAMILIES:
        if name in runtime_types:
            return name
    if template:
        family, arguments = template
        if (family in mc.CONTAINER_SCRIPT_TEMPLATES
                and any(mc.contains_script_container(argument) for argument in arguments)):
            raise ValueError('AngelScript containers cannot be nested: ' + name)
        if family in {'TDelegate', 'TMulticastDelegate'}:
            if len(arguments) != 1:
                raise ValueError('native delegate signature is malformed: ' + name)
            signature = arguments[0]
            if any(token in signature for token in ('*', '&', '<')):
                raise ValueError('native delegate argument lifetime is not mapped: ' + name)
            opening = signature.find('(')
            if opening <= 0 or not signature.endswith(')'):
                raise ValueError('native delegate signature is malformed: ' + name)
            result = ALIASES.get(signature[:opening].strip(), signature[:opening].strip())
            raw_params = signature[opening + 1:-1].strip()
            parameters = [] if not raw_params else [ALIASES.get(item.strip(), item.strip())
                                                       for item in raw_params.split(',')]
            mapped = result + '(' + ','.join(parameters) + ')'
            descriptors = {
                ('TDelegate', 'void()'): 'NativeDelegateVoid0_Native',
                ('TDelegate', 'void(int)'): 'NativeDelegateVoid1_Native',
                ('TDelegate', 'int(int)'): 'NativeDelegateInt1_Native',
                ('TMulticastDelegate', 'void()'): 'NativeDelegateVoid0_NativeMulticast',
                ('TMulticastDelegate', 'void(int)'): 'NativeDelegateVoid1_NativeMulticast',
            }
            if (family, mapped) not in descriptors:
                raise ValueError('native delegate signature has no Foundation descriptor: ' + name)
            return descriptors[(family, mapped)]
        reason = mc.script_template_type_failure({'canonicalName': name}, runtime_types, scope)
        if reason:
            raise UnsupportedScriptType(reason, name)
        mapped = [script_type({'canonicalName': arg, 'sourceSpelling': arg}, scope, runtime_types)
                  for arg in arguments]
        return family + '<' + ', '.join(mapped) + '>'
    if value.get('pointer') or canonical.rstrip().endswith('*'):
        if name == 'TCHAR':
            return 'FString'
        if name.startswith(('U', 'A')):
            return name
        raise ValueError('raw pointer has no proven lease owner mapping: ' + name)
    # An enum whose registered script name differs from its native spelling (for
    # example the scoped EFoo::Type bound as EFoo) must be declared with the name
    # the runtime actually registered. The native thunk keeps the source spelling.
    resolved_enum = mc.resolved_enum_script_name(value, runtime_types)
    if resolved_enum is not None:
        name = resolved_enum
    if scope and scope + '::' + name in runtime_types:
        name = scope + '::' + name
    return ALIASES.get(name, name)


def script_parameter_types(symbol, scope, runtime_types, *, identity=False):
    plan = symbol.get('nativeSignature', {}).get('arguments', {})
    for index, parameter in enumerate(symbol['parameters']):
        argument = plan.get(str(index))
        if argument is None:
            yield script_type(parameter['type'], scope, runtime_types)
        else:
            name = script_type({'canonicalName': argument['native']}, scope, runtime_types)
            if argument['storage'] == 'raw-borrow':
                name = 'TRawPtr<' + name + '>'
            if identity:
                yield name
            else:
                yield (('const ' + name + '&in') if argument['abi'] == 'in'
                       else name + ('&out' if argument['abi'] == 'out' else '&inout'))


# Contextual AngelScript keywords and type names that cannot be a declared parameter name.
AS_RESERVED_PARAMETER_NAMES = {
    'abstract', 'and', 'auto', 'bool', 'cast', 'double', 'explicit', 'external', 'false', 'final', 'float',
    'from', 'funcdef', 'function', 'get', 'import', 'in', 'inout', 'int', 'int8', 'int16', 'int32', 'int64',
    'interface', 'is', 'mixin', 'not', 'null', 'or', 'out', 'override', 'property', 'set', 'shared', 'super',
    'this', 'true', 'uint', 'uint8', 'uint16', 'uint32', 'uint64', 'void', 'xor',
}


def script_parameter_names(symbol):
    """Declared parameter names. Rows of the extended signature routes never reuse a name that AngelScript
    cannot declare or that repeats; the published routes keep the native spelling."""
    names = [p.get('name') or 'Arg' + str(index) for index, p in enumerate(symbol.get('parameters', []))]
    if symbol.get('reason') != mc.KNOWN_VALUE_REFERENCE_REASON and not symbol.get('nativeVirtualExtended'):
        return names
    seen = set()
    for index, name in enumerate(names):
        if (not re.fullmatch(r'[A-Za-z_]\w*', name) or name in AS_RESERVED_PARAMETER_NAMES
                or name.casefold() in seen):
            names[index] = name = 'Arg' + str(index)
        seen.add(name.casefold())
    return names


def reference_storage_check(position, argument, identity_name, indent):
    """Registration-time proof that the script storage of a by-address reference matches the native type."""
    native = argument['native']
    usage = 'AutoBindArgument' + position
    identity_check = ''
    if argument['storage'] == 'ustruct':
        identity_check = usage + '.GetUnrealStruct() == TBaseStructure<' + native + '>::Get() && '
    elif argument['storage'] == 'tchar-nul':
        identity_check = usage + '.Type == FAngelscriptType::GetByAngelscriptTypeName(TEXT("FString")) && '
    elif argument['storage'] in {'native-string', 'registered-value'}:
        identity_check = usage + '.Type == FAngelscriptType::GetByAngelscriptTypeName(TEXT("' + identity_name + '")) && '
    elif argument['storage'] == 'array':
        identity_check = usage + '.SubTypes.Num() == 1 && '
    elif argument['storage'] == 'object-handle-template':
        # One template subtype (the registered object class); the declaration resolves the family and
        # the size/alignment guard below re-proves the native handle layout before the row can bind.
        identity_check = usage + '.SubTypes.Num() == 1 && '
    return [indent + 'const auto ' + usage + ' = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("'
            + identity_name + '"));',
            indent + 'checkf(' + usage + '.IsValid() && ' + identity_check
            + usage + '.GetValueSize() == sizeof(' + native + ') && '
            + usage + '.GetValueAlignment() == alignof(' + native
            + '), TEXT("AutoBind reference argument storage mismatch"));']


def script_return_type(symbol, scope='', runtime_types=frozenset()):
    if result := symbol.get('nativeSignature', {}).get('result'):
        if result['abi'] == 'tchar-copy-null-empty':
            return 'FString'
        if result['abi'] == 'native-shared-owner':
            return 'TSharedPtr<' + result['native'] + '>'
        if result['abi'] == 'raw-lease':
            return 'TRawPtr<' + result['native'] + '>'
        if result['abi'] == 'stable-lvalue':
            return ('const ' if result['readonly'] else '') + script_type({'canonicalName': result['native']}, scope, runtime_types) + '&'
        return ('const ' if result['readonly'] else '') + result['native']
    # These existing copy/handle recipes expose the detached AS value, rather
    # than the native wrapper spelling that the C++ thunk consumes.
    reason = symbol.get('reason')
    mapped = None
    if reason == 'registered-owned-array-query':
        mapped = 'TArray<' + mc.owned_array_element(symbol).rstrip('*') + '>'
    elif reason == 'audited-action-instance-object-array-copy':
        mapped = 'TArray<' + mc.ACTION_INSTANCE_ARRAY_GETTERS[symbol['canonicalName'].rsplit('::', 1)[-1]] + '>'
    elif reason == 'audited-enhancedinput-mapping-array-copy':
        mapped = 'TArray<FEnhancedActionKeyMapping>'
    elif reason == 'audited-input-action-settings-object-handle':
        mapped = 'UPlayerMappableKeySettings'
    if mapped:
        return script_type({'canonicalName': mapped}, scope, runtime_types)

    if symbol.get('reason') == 'registered-object-native-virtual-call':
        return virtual_call_script_type(symbol['returnType'], scope, runtime_types)
    # Preserve const only for this getter family and the existing audited peer.
    if (symbol.get('reason') == 'registered-const-object-handle-query'
            or symbol.get('canonicalName') == 'FPlayerKeyMapping::GetAssociatedInputAction'):
        result = mc.const_object_handle_result(symbol['returnType'])
        if result and result in runtime_types:
            return 'const ' + result
    return script_type(symbol['returnType'], scope, runtime_types)



def virtual_call_script_type(value, owner, runtime_types):
    result = mc.const_object_handle_result(value) if value.get('pointer') else None
    return 'const ' + result if result else script_type(value, owner, runtime_types)


def virtual_call_cpp_type(value, owner, type_names):
    if value.get('pointer'):
        return native_cpp_type(value, owner, type_names)
    name = mc.base_type(value)
    return native_cpp_type(dict(canonicalName=name, sourceSpelling=name), owner, type_names)


# Extended virtual-call rows (nativeVirtualExtended) keep value-type references as references: the lambda
# receives the caller's address instead of an owned copy.
VIRTUAL_REFERENCE_FLAGS = {'': 0, 'in': 5, 'out': 2, 'inout': 3}


def virtual_reference_arguments(symbol):
    return (symbol.get('nativeVirtualExtended') or {}).get('arguments', {})


def virtual_parameter_flags(symbol, index):
    return VIRTUAL_REFERENCE_FLAGS[virtual_reference_arguments(symbol).get(str(index), {}).get('abi', '')]


def extended_virtual_script_parameter(index, parameter, arguments, owner, runtime_types):
    argument = arguments.get(str(index))
    if argument is None:
        return virtual_call_script_type(parameter['type'], owner, runtime_types)
    name = script_type({'canonicalName': argument['native']}, owner, runtime_types)
    return (('const ' + name + '&in') if argument['abi'] == 'in'
            else name + ('&out' if argument['abi'] == 'out' else '&inout'))


def extended_virtual_cpp_type(value, owner, type_names):
    """By-value script templates keep their spelling (base_type would drop pointer element stars)."""
    if not value.get('pointer') and '<' in (value.get('sourceSpelling') or value.get('canonicalName', '')):
        return mc.strip_top_level_cv(native_cpp_type(value, owner, type_names))
    return virtual_call_cpp_type(value, owner, type_names)


def parameter_flags(value):
    reference = value.get('reference', False)
    const = bool(re.search(r'\bconst\b', value['canonicalName']))
    return ((1 if const else 3) | (4 if const else 0)) if reference else 0


def public_header_include(path):
    normalized = path.replace('\\', '/')
    if normalized == 'Engine/Source/Runtime/Engine/Public/Animation/AnimMTStats.h':
        return 'Animation/AnimStats.h'
    for marker in ('/Public/', '/Classes/'):
        if marker in normalized:
            include = normalized.split(marker, 1)[1]
            if include and '"' not in include:
                return include
    raise ValueError('public header has no include-root marker: ' + path)


def native_cpp_type(value, scope='', type_names=frozenset()):
    spelling = value.get('sourceSpelling') or value['canonicalName']
    canonical = value.get('canonicalName', '')
    # Source aliases can belong to an owner or its base, outside generated scope.
    # Match the proven scalar shape used by plain-value admission.
    if canonical and mc.base_type({'canonicalName': canonical}) in mc.SCALARS:
        spelling = canonical
    elif ('::' in canonical and re.fullmatch(r'[A-Za-z_]\w*', mc.base_type({'canonicalName': spelling}))
          and mc.base_type({'canonicalName': spelling}) not in type_names
          and canonical != spelling and scope + '::' + spelling not in type_names):
        spelling = canonical
    spelling = re.sub(r'\b(class|struct|enum)\s+', '', spelling).strip()
    prefix = ''
    for qualifier in ('const', 'volatile'):
        token = qualifier + ' '
        if spelling.startswith(token):
            prefix += token
            spelling = spelling[len(token):].lstrip()
    suffix = ''
    while spelling.rstrip().endswith(('&&', '&', '*')):
        spelling = spelling.rstrip()
        if spelling.endswith('&&'):
            suffix = '&&' + suffix
            spelling = spelling[:-2].rstrip()
        elif spelling.endswith('&'):
            suffix = '&' + suffix
            spelling = spelling[:-1].rstrip()
        else:
            suffix = '*' + suffix
            spelling = spelling[:-1].rstrip()
    template = mc._template_parts(spelling)
    if template:
        _, arguments = template
        family = spelling[:spelling.index('<')].strip()
        canonical_template = mc._template_parts(re.sub(
            r'\s*[&*]+\s*$', '', re.sub(r'^(?:(?:const|volatile)\s+)+', '', canonical))) if canonical else None
        canonical_arguments = (canonical_template[1] if canonical_template
                               and len(canonical_template[1]) == len(arguments) else arguments)
        arguments = [native_cpp_type({'canonicalName': canonical_argument, 'sourceSpelling': argument}, scope, type_names)
                     for argument, canonical_argument in zip(arguments, canonical_arguments)]
        spelling = family + '<' + ', '.join(arguments) + '>'
    elif scope and scope + '::' + spelling in type_names:
        spelling = scope + '::' + spelling
    return prefix + spelling + suffix


def validate_behavior_dependencies(script, report, oracle):
    visible = {s['canonicalName'] for s in report['symbols']
               if s.get('disposition') == 'direct' and s.get('access') == 'public'
               and ((s.get('kind') == 'method' and s.get('static')) or s.get('kind') == 'function')}
    visible.update('UAutoBindCoverageOracle::' + name for name in re.findall(
        r'\bstatic\s+[^;{}]+?\b(\w+)\s*\(', oracle))
    for name in sorted(set(re.findall(r'\b([A-Za-z_]\w*(?:::[A-Za-z_]\w*)+)\s*\(', script))):
        if name not in visible:
            raise ValueError('behavior-script-dependency-not-registered: ' + name)


def registered_value_comparator(result, equality_types, report):
    if result in mc.SCALARS or result in equality_types:
        return 'opEquals'
    for method in report.get('runtimeTypeDirectory', {}).get('nativeVirtualMethods', []):
        if method.get('owner') != result or method.get('name') != 'EqualTo' or method.get('available') is False:
            continue
        match = re.fullmatch(r'bool\s+(?:' + re.escape(result) + r'::)?EqualTo\(\s*(?:const\s+)?'
            + re.escape(result) + r'(?:\s*&(?:in)?)?(?:\s+\w+)?(?P<defaults>[^()]*)\)\s*const',
            method.get('declaration', '').strip())
        if match and all('=' in argument for argument in match['defaults'].split(',')[1:]):
            return 'EqualTo'
    return None


def registration_exclusion(symbol, report):
    enabled = report.get('enabledBindingModules')
    return ('project-module-mode-disabled' if enabled is not None
        and symbol['declaringModule'] not in enabled
        and mc.identity(symbol) not in report.get('manualDefaultBindings', {}) else None)


def conditional_skip_statement(symbol, reason):
    return ('AngelscriptAutoBind::RecordGeneratedBindingSkip(TEXT(' + json.dumps(mc.identity(symbol))
            + '), TEXT(' + json.dumps(reason) + '));')


def generated_cpp_include_dependencies(sources):
    """Resolve this product's emitted public includes through their actual module rules."""
    owners = {}
    product = mc.HERE.parents[1]
    rules = [rule for owner in (product, product.parent / 'AngelscriptManualBindCore')
             for rule in (owner / 'Source').rglob('*.Build.cs')]
    for rule in sorted(rules):
        exported = [rule.parent / path.lstrip('/') for path in re.findall(
            r'PublicIncludePaths\.Add\(ModuleDirectory\s*\+\s*"(/[^"\n]+)"\)', rule.read_text())]
        for public in dict.fromkeys([rule.parent / 'Public', rule.parent / 'Classes', *exported]):
            if not public.is_dir():
                continue
            for header in public.rglob('*'):
                if header.is_file() and header.suffix in {'.h', '.hpp', '.inl'}:
                    owners.setdefault(header.relative_to(public).as_posix(), set()).add(rule.name.removesuffix('.Build.cs'))
    includes = {header for source in sources for header in re.findall(r'^#include "([^"]+)"', source, re.M)}
    facts = []
    for header in sorted(includes & owners.keys()):
        if len(owners[header]) != 1:
            raise ValueError('ambiguous-fixture-header-owner: ' + header)
        facts.append({'header': header, 'module': next(iter(owners[header]))})
    return facts


def generate(args):
    report = mc.read(args.report)
    expectation_path = getattr(args, 'expectations', None) or pathlib.Path(args.report).with_name('registration-expectations.json')
    ledger = mc.read(expectation_path) if pathlib.Path(expectation_path).is_file() else None
    ledger_entries = {entry['id']: entry for entry in ledger['registrations']
                      if 'Editor' in (entry.get('targetAvailability') or [])} if ledger else None
    runtime_types = mc.registered_runtime_types(report)
    equality_types = set(report.get('runtimeTypeDirectory', {}).get('equalityTypeNames', []))
    equality_types.update(report.get('nativeEnumTypes', []))
    output = pathlib.Path(args.output_dir)
    output.mkdir(parents=True, exist_ok=True)
    cases, behavioral, registration_only, as_tests, oracles, includes = [], [], [], [], [], set()
    rejected = []
    native_modules, binding_modules = set(), set()
    cpp = REGISTRATION_SOURCE
    for symbol in report['symbols']:
        if ((ledger_entries is not None and mc.identity(symbol) not in ledger_entries)
                or symbol.get('targetAvailability') == ['Game']):
            continue
        availability_reason = unknown_enum_target_reason(symbol)
        if availability_reason and (symbol.get('disposition') == 'direct'
                or (symbol.get('kind') == 'type' and symbol.get('declarationKind') == 'EnumDecl')):
            rejected.append({'id': symbol.get('id', mc.identity(symbol)),
                             'module': symbol.get('declaringModule', ''),
                             'canonicalName': symbol.get('canonicalName', ''),
                             'reason': availability_reason})
            if symbol.get('disposition') == 'direct':
                continue
        adapter = symbol.get('reason') == 'audited-center-extents-alias-out-adapter'
        if (symbol['disposition'] != 'direct' and not (symbol['disposition'] == 'curated' and adapter)) or symbol['access'] != 'public' or symbol.get('generated'):
            continue
        token = hashlib.sha256(symbol['id'].encode()).hexdigest()[:16]
        owner, _, name = symbol['canonicalName'].rpartition('::')
        scope = symbol_scope(symbol)
        callable_ = symbol['kind'] in {'function', 'method'}
        if callable_ and not adapter:
            binding_modules.add(symbol['declaringModule'])
        expected = {'name': name, 'scope': owner, 'kind': symbol['family'],
                    'catalogKind': ('method' if symbol['kind'] == 'method' and not symbol['static'] else 'global_function') if callable_ else ('enum_value' if symbol['family'] == 'enum-value' else 'enum'),
                    'returnType': script_return_type(symbol, scope, runtime_types) if callable_ else None,
                    'parameters': [{'type': script_type(p['type'], scope, runtime_types), 'flags': parameter_flags(p['type'])}
                                   for p in symbol['parameters']] if callable_ and not adapter else [],
                    'readOnly': symbol.get('constMethod', False)}
        if symbol.get('reason') == 'registered-value-constructor':
            expected.update(engineNativeConstructor=True, catalogKind='behaviour')
        for position, argument in symbol.get('nativeSignature', {}).get('arguments', {}).items():
            if argument.get('abi') == 'out' and callable_ and not adapter:
                expected['parameters'][int(position)]['flags'] = 2
        if symbol.get('reason') == 'registered-object-native-virtual-call':
            expected.update(returnFlags=0, parameters=[{'type': virtual_call_script_type(p['type'], scope, runtime_types), 'flags': virtual_parameter_flags(symbol, index)} for index, p in enumerate(symbol['parameters'])])
        if symbol.get('reason') == 'registered-owned-value-const-bool-query':
            expected.update(returnFlags=0, parameters=[{'type': mc.owned_value_const_bool_input(symbol), 'flags': 0}])
        if symbol.get('reason') == 'audited-gas-owned-query-factory':
            expected.update(returnFlags=0, parameters=[{'type': 'FGameplayTagContainer', 'flags': 0}])
        if symbol.get('reason') == 'registered-value-native-operator':
            shape = mc.registered_value_operator(symbol, runtime_types,
                set(report.get('runtimeTypeDirectory', {}).get('ownedValueTypeNames', [])))
            if not shape:
                raise ValueError('invalid native operator fixture: ' + mc.identity(symbol))
            owner, name = shape['owner'], shape['name']
            expected.update(name=name, scope=owner, catalogKind='method', returnFlags=0,
                parameters=[{'type': script_type(p['type'], owner, runtime_types),
                             'flags': parameter_flags(p['type'])} for p in shape['parameters']], readOnly=True)
        if symbol.get('reason') == 'registered-value-native-equality':
            expected.update(name='opEquals', returnType='bool', returnFlags=0, engineNativeEquality=True,
                            parameters=[{'type': owner, 'flags': 5}], readOnly=True)
        if adapter:
            owner, output_type, _, _, _ = mc.CENTER_EXTENTS_ALIAS_ADAPTERS[symbol['canonicalName']]
            expected.update(scope=owner, returnType='void', returnFlags=0,
                            parameters=[{'type': output_type, 'flags': 2}] * 2)
        if symbol.get('reason') == 'audited-mapping-value-detached-copy':
            expected['returnType'] = mc.MAPPING_VALUE_COPY_GETTERS[symbol['canonicalName']][0]
            expected['returnFlags'] = 0
        if (symbol.get('reason') == 'registered-const-object-handle-query'
                or symbol.get('canonicalName') == 'FPlayerKeyMapping::GetAssociatedInputAction'):
            expected['returnType'] = 'const ' + mc.const_object_handle_result(symbol['returnType'])
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-input-action-settings-object-handle':
            expected['returnType'] = 'UPlayerMappableKeySettings'
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-action-instance-object-array-copy':
            expected['returnType'] = 'TArray<' + mc.ACTION_INSTANCE_ARRAY_GETTERS[name] + '>'
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'registered-owned-value-copy-query':
            expected['returnType'] = mc.base_type(symbol['returnType'])
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'registered-owned-array-query':
            element = mc.owned_array_element(symbol).rstrip('*')
            expected['returnType'] = 'TArray<' + element + '>'
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-enhancedinput-mapping-array-copy':
            expected['returnType'] = 'TArray<FEnhancedActionKeyMapping>'
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-motion-vector-detached-copy':
            expected['returnType'] = 'FVector'
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-slate-icon-detached-copy':
            expected['returnType'] = 'FName'
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-player-mapping-detached-copy':
            expected['returnType'] = mc.PLAYER_MAPPING_GETTERS[name]
            expected['returnFlags'] = 0
        if symbol.get('reason') == 'audited-constraint-target-detached-copy':
            expected['returnType'] = mc.CONSTRAINT_TARGET_GETTERS[name][0]
            expected['returnFlags'] = 0
        if ledger_entries is not None:
            expected = ledger_entries[mc.identity(symbol)]['expected']
        case = {'id': symbol['id'], 'token': token, 'expected': expected,
                'module': symbol['declaringModule'],
                'golden': 'AngelscriptAutoBind.Mcp.Runtime.PublicCatalog', 'registration': 'generated'}
        exclusion = registration_exclusion(symbol, report)
        if exclusion:
            case['registrationExclusion'] = exclusion
        if ledger_entries is not None and ledger_entries[mc.identity(symbol)].get('conditional'):
            case['conditional'] = ledger_entries[mc.identity(symbol)]['conditional']
        cases.append(case)
        if (symbol.get('reason') == 'registered-value-scalar-field' and owner == 'FPredictionKey'
                and name in {'Current', 'Base', 'bIsServerInitiated'} and not exclusion):
            includes.add('GameplayPrediction.h')
            native_modules.add('GameplayAbilities')
            create, check = 'CreatePredictionField_' + token, 'CheckPredictionField_' + token
            changed = {'Current': '-29', 'Base': '-13', 'bIsServerInitiated': 'false'}[name]
            result = symbol['returnType'].get('sourceSpelling') or mc.base_type(symbol['returnType'])
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FPredictionKey ' + create + '() {',
                        '        FPredictionKey Value; Value.Current = 17; Value.Base = 11; Value.bIsServerInitiated = true; return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FPredictionKey& Original, const FPredictionKey& Copy, ' + result + ' ReadBack) {',
                        '        auto Expected = ' + create + '(); Expected.' + name + ' = ' + changed + ';',
                        '        return Original.Current == 17 && Original.Base == 11 && Original.bIsServerInitiated',
                        '            && Copy.Current == Expected.Current && Copy.Base == Expected.Base',
                        '            && Copy.bIsServerInitiated == Expected.bIsServerInitiated && ReadBack == Expected.' + name + ';', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FPredictionKey Original = UAutoBindCoverageOracle::' + create + '();',
                         '    FPredictionKey Copy = Original;', '    Copy.' + name + ' = ' + changed + ';']
            for unused in range(2):
                as_tests += ['    T.ForceGarbageCollectionNow();',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Original, Copy, Copy.' + name + '));']
            as_tests += ['}']
            case['behavior'] = 'native-prediction-key-scalar-field-independent-copy-two-gc'
            behavioral.append(symbol['id'])
            continue
        if not callable_:
            case['behavior'] = 'registration-only-non-callable'
            case['behaviorReason'] = 'enum value/type layout needs the enum or type recipe introduced by its own rule.'
            registration_only.append(symbol['id'])
            continue
        if exclusion:
            case['behavior'] = 'registration-only-project-module-disabled'
            case['behaviorReason'] = 'the project does not enable this generated binding module in Direct mode.'
            registration_only.append(symbol['id'])
            continue
        # The prototype deliberately reuses the accepted pure value-receiver
        # recipe only for a default-constructible reflected value and comparable
        # result. Arbitrary static/global functions stay registration-only until
        # an owned state-reset recipe exists.
        if symbol.get('reason') == 'audited-gas-spec-float-output-query':
            includes.update({'GameplayEffect.h', 'AbilitySystemComponent.h'})
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            create, check = 'CreateDurationDef_' + token, 'CheckDuration_' + token
            magnitude = 'MaxDurationMagnitude' if name == 'AttemptCalculateMaxDurationFromDef' else 'DurationMagnitude'
            value = '91.25f' if magnitude == 'MaxDurationMagnitude' else '37.5f'
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static UGameplayEffect* ' + create + '(int32 Variant) {',
                        '        auto* Def = NewObject<UGameplayEffect>();',
                        '        Def->DurationPolicy = Variant == 1 ? EGameplayEffectDurationType::Infinite : Variant == 2 ? EGameplayEffectDurationType::Instant : EGameplayEffectDurationType::HasDuration;',
                        '        Def->DurationMagnitude = FScalableFloat(37.5f);',
                        '        Def->MaxDurationMagnitude = FScalableFloat(91.25f);',
                        '        if (Variant == 3) {',
                        '            FAttributeBasedFloat MissingCapture;',
                        '            MissingCapture.BackingAttribute = UAbilitySystemComponent::GetOutgoingDurationCapture();',
                        '            Def->' + magnitude + ' = FGameplayEffectModifierMagnitude(MissingCapture);',
                        '        }', '        return Def;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static FGameplayEffectSpec CreateSpec_' + token + '(UGameplayEffect* Def) {',
                        '        return FGameplayEffectSpec(Def, FGameplayEffectContextHandle(), 1.f);', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FGameplayEffectSpec& Spec, bool Actual, float Output, int32 Variant) {',
                        '        float NativeOutput = 713.f;',
                        '        const bool Native = Spec.' + name + '(NativeOutput);',
                        '        const float Expected = Variant == 1 ? UGameplayEffect::INFINITE_DURATION : Variant == 2 ? UGameplayEffect::INSTANT_APPLICATION : Variant == 3 ? 0.f : ' + value + ';',
                        '        return Actual == Native && Native == (Variant != 3) && Output == NativeOutput && Output == Expected;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    for (int Variant = 0; Variant < 4; ++Variant) {',
                         '        UGameplayEffect Def = UAutoBindCoverageOracle::' + create + '(Variant);',
                         '        FGameplayEffectSpec Spec = UAutoBindCoverageOracle::CreateSpec_' + token + '(Def);',
                         '        float32 Output = 713.0f;',
                         '        bool Actual = Spec.' + name + '(Output);',
                         '        T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Spec, Actual, Output, Variant));',
                         '        T.ForceGarbageCollectionNow();',
                         '        Output = 919.0f;',
                         '        Actual = Spec.' + name + '(Output);',
                         '        T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Spec, Actual, Output, Variant));',
                         '        T.AssertTrue(Def != nullptr);', '    }', '}']
            case['behavior'] = 'generated-gas-spec-float-output-native-success-failure-gc'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'registered-owned-value-const-bool-query'
              and symbol['canonicalName'] == 'FActiveGameplayCueContainer::HasCue'
              and mc.owned_value_const_bool_input(symbol) == 'FGameplayTag'):
            includes.update({'GameplayCueInterface.h', 'NativeGameplayTags.h'})
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks', 'NetCore'})
            create, tag, check = 'CreateCueContainer_' + token, 'CreateCueTag_' + token, 'CheckCue_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FActiveGameplayCueContainer ' + create + '() {',
                        '        FActiveGameplayCueContainer Value;',
                        '        Value.GameplayCues.AddDefaulted_GetRef().GameplayCueTag = TAG_AutoBindQueryFactoryA;',
                        '        return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static FGameplayTag ' + tag + '(bool Present) {',
                        '        return Present ? TAG_AutoBindQueryFactoryA.GetTag() : TAG_AutoBindQueryFactoryB.GetTag();',
                        '    }', '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FActiveGameplayCueContainer& Value, const FGameplayTag& Input, bool Actual, bool Present) {',
                        '        return Actual == Value.HasCue(Input) && Actual == Present',
                        '            && Input == ' + tag + '(Present) && Value.GameplayCues.Num() == 1',
                        '            && Value.GameplayCues[0].GameplayCueTag == TAG_AutoBindQueryFactoryA;',
                        '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FActiveGameplayCueContainer Value = UAutoBindCoverageOracle::' + create + '();',
                         '    FActiveGameplayCueContainer Copy = Value;',
                         '    FGameplayTag Present = UAutoBindCoverageOracle::' + tag + '(true);',
                         '    FGameplayTag Missing = UAutoBindCoverageOracle::' + tag + '(false);',
                         '    for (int Pass = 0; Pass < 2; ++Pass) {']
            for value in ('Value', 'Copy'):
                for present in ('Present', 'Missing'):
                    as_tests += ['        T.AssertTrue(UAutoBindCoverageOracle::' + check + '(' + value + ', '
                                 + present + ', ' + value + '.HasCue(' + present + '), '
                                 + ('true' if present == 'Present' else 'false') + '));']
            as_tests += ['        T.ForceGarbageCollectionNow();', '    }', '}']
            case['behavior'] = 'generated-owned-value-cue-predicate-native-copy-gc'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'registered-owned-value-const-bool-query'
              and (symbol['canonicalName'], mc.owned_value_const_bool_input(symbol)) in {
                  ('FGameplayEffectQuery::Matches', 'FGameplayEffectSpec'),
                  ('FGameplayTagRequirements::RequirementsMet', 'FGameplayTagContainer')}):
            includes.update({'GameplayEffect.h', 'GameplayEffectTypes.h', 'NativeGameplayTags.h'})
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            tags = 'CreatePredicateTags_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FGameplayTagContainer ' + tags + '(int32 Variant) {',
                        '        FGameplayTagContainer Tags;',
                        '        if (Variant != 1) Tags.AddTag(TAG_AutoBindQueryFactoryA);',
                        '        if (Variant == 2) Tags.AddTag(TAG_AutoBindQueryFactoryB);',
                        '        if (Variant == 3) Tags.AddTag(TAG_AutoBindQueryFactoryMissing);',
                        '        return Tags;', '    }']
            if owner == 'FGameplayEffectQuery':
                create, spec, check = 'CreatePredicateDef_' + token, 'CreatePredicateSpec_' + token, 'CheckPredicate_' + token
                query = 'CreatePredicateQuery_' + token
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static FGameplayEffectQuery ' + query + '(FGameplayTagContainer Tags) {',
                            '        return FGameplayEffectQuery::MakeQuery_MatchAllEffectTags(Tags);', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static UGameplayEffect* ' + create + '() {',
                            '        return NewObject<UGameplayEffect>();', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static FGameplayEffectSpec ' + spec + '(UGameplayEffect* Def, bool Present) {',
                            '        FGameplayEffectSpec Spec(Def, FGameplayEffectContextHandle(), 1.f);',
                            '        Spec.AddDynamicAssetTag(Present ? TAG_AutoBindQueryFactoryA.GetTag() : TAG_AutoBindQueryFactoryB.GetTag());',
                            '        return Spec;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const FGameplayEffectQuery& Query, const FGameplayEffectSpec& Spec, bool Actual, bool Present) {',
                            '        if (!Spec.Def || !IsInGameThread()) return false;',
                            '        FGameplayTagContainer Before; Spec.GetAllAssetTags(Before);',
                            '        const bool Native = Query.Matches(Spec);',
                            '        FGameplayTagContainer After; Spec.GetAllAssetTags(After);',
                            '        return Native == Present && Actual == Native && Before == After',
                            '            && Before.HasTagExact(Present ? TAG_AutoBindQueryFactoryA.GetTag() : TAG_AutoBindQueryFactoryB.GetTag())',
                            '            && Query.EffectTagQuery.Matches(' + tags + '(0))',
                            '            && !Query.EffectTagQuery.Matches(' + tags + '(1));', '    }']
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    UGameplayEffect Def = UAutoBindCoverageOracle::' + create + '();',
                             '    FGameplayEffectSpec Present = UAutoBindCoverageOracle::' + spec + '(Def, true);',
                             '    FGameplayEffectSpec Missing = UAutoBindCoverageOracle::' + spec + '(Def, false);',
                             '    FGameplayTagContainer Input = UAutoBindCoverageOracle::' + tags + '(0);',
                             '    FGameplayEffectQuery Query = UAutoBindCoverageOracle::' + query + '(Input);',
                             '    FGameplayEffectQuery Copy = Query;',
                             '    Input = UAutoBindCoverageOracle::' + tags + '(1);',
                             '    for (int Pass = 0; Pass < 2; ++Pass) {']
                for value in ('Query', 'Copy'):
                    for present in ('Present', 'Missing'):
                        as_tests += ['        T.AssertTrue(UAutoBindCoverageOracle::' + check + '(' + value + ', ' + present + ', ' + value + '.Matches(' + present + '), ' + ('true' if present == 'Present' else 'false') + '));']
                as_tests += ['        T.ForceGarbageCollectionNow();', '        T.AssertTrue(Def != nullptr);', '    }', '}']
            else:
                create, check = 'CreateRequirements_' + token, 'CheckRequirements_' + token
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static FGameplayTagRequirements ' + create + '(bool WithQuery) {',
                            '        FGameplayTagRequirements Requirements;',
                            '        Requirements.RequireTags.AddTag(TAG_AutoBindQueryFactoryA);',
                            '        Requirements.IgnoreTags.AddTag(TAG_AutoBindQueryFactoryB);',
                            '        if (WithQuery) {',
                            '            FGameplayTagContainer Extra; Extra.AddTag(TAG_AutoBindQueryFactoryMissing);',
                            '            Requirements.TagQuery = FGameplayTagQuery::MakeQuery_MatchAllTags(Extra);',
                            '        }', '        return Requirements;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const FGameplayTagRequirements& Requirements, const FGameplayTagContainer& Input, bool Actual, int32 Variant, bool WithQuery) {',
                            '        const FGameplayTagContainer Before = Input;',
                            '        const bool Native = Requirements.RequirementsMet(Input);',
                            '        const bool Expected = WithQuery ? Variant == 3 : (Variant == 0 || Variant == 3);',
                            '        return Actual == Native && Native == Expected && Input == Before',
                            '            && Requirements.RequireTags == ' + tags + '(0)',
                            '            && Requirements.IgnoreTags.Num() == 1 && Requirements.IgnoreTags.HasTagExact(TAG_AutoBindQueryFactoryB)',
                            '            && Requirements.TagQuery.IsEmpty() == !WithQuery;', '    }']
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    for (int QueryMode = 0; QueryMode < 2; ++QueryMode) {',
                             '        bool WithQuery = QueryMode != 0;',
                             '        FGameplayTagRequirements Requirements = UAutoBindCoverageOracle::' + create + '(WithQuery);',
                             '        FGameplayTagRequirements Copy = Requirements;',
                             '        for (int Pass = 0; Pass < 2; ++Pass) {',
                             '            for (int Variant = 0; Variant < 4; ++Variant) {',
                             '                FGameplayTagContainer Input = UAutoBindCoverageOracle::' + tags + '(Variant);']
                for value in ('Requirements', 'Copy'):
                    as_tests += ['                T.AssertTrue(UAutoBindCoverageOracle::' + check + '(' + value + ', Input, ' + value + '.RequirementsMet(Input), Variant, WithQuery));']
                as_tests += ['            }', '            T.ForceGarbageCollectionNow();', '        }', '    }', '}']
            case['behavior'] = 'generated-gas-owned-value-tag-predicate-native-copy-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-owned-value-const-bool-query':
            case['behaviorReason'] = 'Generated registration; select lifecycle/behavior representatives for this input type.'
            registration_only.append(symbol['id'])
        elif symbol.get('reason') == 'audited-gas-owned-query-factory':
            includes.update({'GameplayEffect.h', 'NativeGameplayTags.h'})
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            field = ('OwningTagQuery' if name.endswith('OwningTags') else
                     'EffectTagQuery' if name.endswith('EffectTags') else 'SourceTagQuery')
            other_fields = [f for f in ('OwningTagQuery', 'EffectTagQuery', 'SourceTagQuery') if f != field]
            mode = re.fullmatch(r'MakeQuery_Match(Any|All|No).+', name)[1]
            positive, negative = {'Any': ('1', '3'), 'All': ('0', '1'), 'No': ('3', '1')}[mode]
            create, check = 'CreateFactoryTags_' + token, 'CheckFactory_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FGameplayTagContainer ' + create + '(int32 Variant) {',
                        '        FGameplayTagContainer Tags;',
                        '        if (Variant == 0 || Variant == 1) Tags.AddTag(TAG_AutoBindQueryFactoryA);',
                        '        if (Variant == 0 || Variant == 2) Tags.AddTag(TAG_AutoBindQueryFactoryB);',
                        '        if (Variant == 3) Tags.AddTag(TAG_AutoBindQueryFactoryMissing);',
                        '        return Tags;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FGameplayEffectQuery& Actual, bool Positive, bool Negative) {',
                        '        const auto Native = FGameplayEffectQuery::' + name + '(' + create + '(0));',
                        '        return Positive && !Negative',
                        '            && Positive == Native.' + field + '.Matches(' + create + '(' + positive + '))',
                        '            && Negative == Native.' + field + '.Matches(' + create + '(' + negative + '))',
                        '            && Actual.' + field + '.Matches(' + create + '(' + positive + '))',
                        '            && !Actual.' + field + '.Matches(' + create + '(' + negative + '))',
                        '            && ' + ' && '.join('Actual.' + f + '.IsEmpty()' for f in other_fields) + ';', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FGameplayTagContainer Input = UAutoBindCoverageOracle::' + create + '(0);',
                         '    FGameplayEffectQuery Query = FGameplayEffectQuery::' + name + '(Input);',
                         '    Input = FGameplayTagContainer();',
                         '    FGameplayEffectQuery Copy = Query;',
                         '    Input = UAutoBindCoverageOracle::' + create + '(3);',
                         '    T.ForceGarbageCollectionNow();']
            for value in ('Query', 'Copy'):
                as_tests += ['    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(' + value + ', '
                             + value + '.' + field + '.Matches(UAutoBindCoverageOracle::' + create + '(' + positive + ')), '
                             + value + '.' + field + '.Matches(UAutoBindCoverageOracle::' + create + '(' + negative + '))));']
            as_tests += ['}']
            case['behavior'] = 'generated-gas-query-factory-owned-tags-copy-gc'
            behavioral.append(symbol['id'])
        elif adapter:
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add('Core')
            create, check = 'CreateBounds_' + token, 'CheckOutputs_' + token
            seed = (owner + '(FVector2D(-7.0, 3.0), FVector2D(12.0, 20.0))' if owner == 'FBox2D'
                    else owner + '(FIntPoint(-8, 3), FIntPoint(11, 20))')
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + owner + ' ' + create + '() { return ' + seed + '; }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const ' + owner + '& Value, const ' + output_type + '& Center, const ' + output_type + '& Extents) {',
                        '        ' + output_type + ' NativeCenter(101, 103), NativeExtents(107, 109);',
                        '        Value.GetCenterAndExtents(NativeCenter, NativeExtents);',
                        '        return Center == NativeCenter && Extents == NativeExtents;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + owner + ' Value = UAutoBindCoverageOracle::' + create + '();',
                         '    ' + output_type + ' Center(211, 223), Extents(227, 229);',
                         '    Value.GetCenterAndExtents(Center, Extents);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Value, Center, Extents));', '}']
            case['behavior'] = 'generated-center-extents-existing-alias-out-adapter'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-value-native-operator' and owner == 'FInputActionValue' and name in {'opAdd', 'opMul'}:
            includes.add('InputActionValue.h')
            native_modules.add('EnhancedInput')
            create, check = 'MakeOperatorValue_' + token, 'CheckOperatorValue_' + token
            operation = 'Left + Right' if name == 'opAdd' else 'Left * -2.0f'
            script_operation = 'Left + Right' if name == 'opAdd' else 'Left * float32(-2.0)'
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                '    static FInputActionValue ' + create + '(bool Other) { return FInputActionValue(Other ? FVector(7.0, -3.0, 2.0) : FVector(2.0, 4.0, -6.0)); }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static bool ' + check + '(const FInputActionValue& Actual) {',
                '        const auto Left = ' + create + '(false);',
                '        const auto Right = ' + create + '(true);',
                '        const auto Native = ' + operation + ';',
                '        return Actual.GetValueType() == Native.GetValueType() && Actual.Get<FVector>() == Native.Get<FVector>();',
                '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                '    FInputActionValue Left = UAutoBindCoverageOracle::' + create + '(false);',
                '    FInputActionValue Right = UAutoBindCoverageOracle::' + create + '(true);',
                '    FInputActionValue Result = ' + script_operation + ';',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Result));',
                '    FInputActionValue Copy = Result;',
                '    Left = FInputActionValue(); Right = FInputActionValue(); Result = FInputActionValue();',
                '    T.ForceGarbageCollectionNow();',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Copy));',
                '    T.ForceGarbageCollectionNow();',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Copy));', '}']
            case['behavior'] = 'native-value-operator-oracle-independent-copy-two-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-value-native-equality' and owner == 'FPredictionKey':
            includes.add('GameplayPrediction.h')
            native_modules.add('GameplayAbilities')
            create, check = 'CreateEqualityValue_' + token, 'CheckEquality_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FPredictionKey ' + create + '(bool Different) { FPredictionKey Value; Value.Current = Different ? 29 : 17; return Value; }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FPredictionKey& Left, const FPredictionKey& Right, bool Equal, bool Expected) { return (Left == Right) == Expected && Equal == (Left == Right); }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FPredictionKey Left = UAutoBindCoverageOracle::' + create + '(false);',
                         '    FPredictionKey Copy = Left;',
                         '    FPredictionKey Different = UAutoBindCoverageOracle::' + create + '(true);',
                         '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Left, Copy, Left == Copy, true));',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Left, Different, Left == Different, false));',
                         '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Left, Copy, Left == Copy, true));', '}']
            case['behavior'] = 'generated-native-equality-nondefault-copy-difference-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-value-native-equality':
            if owner not in {'FEnhancedActionKeyMapping', 'FPlayerKeyMapping'}:
                case['behavior'] = 'registration-only-equality-needs-state-recipe'
                registration_only.append(symbol['id'])
                continue
            includes.update({'EnhancedActionKeyMapping.h', 'UserSettings/EnhancedInputUserSettings.h',
                             'InputAction.h', 'InputCoreTypes.h'})
            native_modules.update({'EnhancedInput', 'InputCore'})
            create, check = 'CreateEqualityValue_' + token, 'CheckEquality_' + token
            holder = 'AAutoBindEqualityHolder_' + token
            seed = 'FEnhancedActionKeyMapping(Action, bDifferent ? EKeys::B : EKeys::A)'
            if owner == 'FPlayerKeyMapping':
                seed = 'FPlayerKeyMapping(' + seed + ')'
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static UInputAction* CreateEqualityAction_' + token + '() { return NewObject<UInputAction>(); }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + owner + ' ' + create + '(const UInputAction* Action, bool bDifferent) { return ' + seed + '; }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const ' + owner + '& Left, const ' + owner + '& Right, bool bEqual, bool bUnequal, bool bExpected) {',
                        '        const bool NativeEqual = Left == Right;',
                        '        return NativeEqual == bExpected && bEqual == NativeEqual && bUnequal == !NativeEqual;', '    }']
            as_tests += ['class ' + holder + ' : AActor {',
                         '    UPROPERTY() const UInputAction Action;',
                         '    UPROPERTY() ' + owner + ' Left;',
                         '    UPROPERTY() ' + owner + ' Copy;',
                         '    UPROPERTY() ' + owner + ' Independent;',
                         '    UPROPERTY() ' + owner + ' Different;', '}',
                         'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                         '    Holder.Action = UAutoBindCoverageOracle::CreateEqualityAction_' + token + '();',
                         '    Holder.Left = UAutoBindCoverageOracle::' + create + '(Holder.Action, false);',
                         '    Holder.Copy = Holder.Left;',
                         '    Holder.Independent = UAutoBindCoverageOracle::' + create + '(Holder.Action, false);',
                         '    Holder.Different = UAutoBindCoverageOracle::' + create + '(Holder.Action, true);',
                         '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(IsValid(Holder.Action));']
            for other, equal in [('Copy', 'true'), ('Independent', 'true'), ('Different', 'false')]:
                as_tests += ['    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Left, Holder.' + other
                             + ', Holder.Left == Holder.' + other + ', Holder.Left != Holder.' + other + ', ' + equal + '));']
            as_tests += ['}']
            case['behavior'] = 'generated-native-equality-nondefault-copy-difference-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-mapping-const-reference-mutation':
            includes.update({'UserSettings/EnhancedInputUserSettings.h', 'EnhancedActionKeyMapping.h',
                             'InputAction.h', 'PlayerMappableKeySettings.h', 'UObject/UnrealType.h',
                             'GameFramework/InputSettings.h', 'InputCoreTypes.h'})
            native_modules.update({'EnhancedInput', 'Engine', 'InputCore'})
            expected['returnFlags'] = 0
            create, argument, check = 'CreateMapping_' + token, 'CreateInput_' + token, 'CheckMutation_' + token
            if name in {'SetCurrentKey', 'SetHardwareDeviceId'}:
                argument_type = mc.MAPPING_CONST_REF_MUTATORS[name]
                seed = (['        return EKeys::B;'] if name == 'SetCurrentKey' else [
                    '        FHardwareDeviceIdentifier Value;',
                    '        Value.InputClassName = FName(TEXT("AutoBindInput"));',
                    '        Value.HardwareDeviceIdentifier = FName(TEXT("AutoBindDevice"));',
                    '        Value.PrimaryDeviceType = EHardwareDevicePrimaryType::Gamepad;',
                    '        Value.SupportedFeaturesMask = 37; return Value;'])
                checks = (['        return Value.GetCurrentKey() == EKeys::B && Value.GetDefaultKey() == EKeys::A',
                           '            && Value.IsCustomized() && Value.IsDirty();'] if name == 'SetCurrentKey' else [
                    '        const auto& Device = Value.GetHardwareDeviceId();',
                    '        return Device.InputClassName == FName(TEXT("AutoBindInput"))',
                    '            && Device.HardwareDeviceIdentifier == FName(TEXT("AutoBindDevice"))',
                    '            && Device.PrimaryDeviceType == EHardwareDevicePrimaryType::Gamepad',
                    '            && Device.SupportedFeaturesMask == 37 && Value.GetCurrentKey() == EKeys::A;'])
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static FPlayerKeyMapping ' + create + '() { return FPlayerKeyMapping(FEnhancedActionKeyMapping(nullptr, EKeys::A)); }',
                            '    UFUNCTION(meta=(ScriptCallable))', '    static ' + argument_type + ' ' + argument + '() {'] + seed + [
                            '    }', '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const FPlayerKeyMapping& Value) {'] + checks + ['    }']
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    FPlayerKeyMapping Value = UAutoBindCoverageOracle::' + create + '();',
                             '    ' + argument_type + ' Input = UAutoBindCoverageOracle::' + argument + '();',
                             '    Value.' + name + '(Input);',
                             '    Input = ' + argument_type + '();',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Value));', '}']
            else:
                action, mapping, before = 'CreateAction_' + token, 'CreateSource_' + token, 'CheckBefore_' + token
                holder = 'AAutoBindMappingHolder_' + token
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static UInputAction* ' + action + '(bool bUpdated) {',
                            '        auto* Action = NewObject<UInputAction>();',
                            '        auto* Settings = NewObject<UPlayerMappableKeySettings>(Action);',
                            '        Settings->Name = FName(TEXT("AutoBindMapping"));',
                            '        Settings->DisplayName = FText::FromString(bUpdated ? TEXT("Updated name") : TEXT("Original name"));',
                            '        Settings->DisplayCategory = FText::FromString(bUpdated ? TEXT("Updated category") : TEXT("Original category"));',
                            '        auto* Property = FindFProperty<FObjectProperty>(UInputAction::StaticClass(), TEXT("PlayerMappableKeySettings"));',
                            '        check(Property); Property->SetObjectPropertyValue_InContainer(Action, Settings);',
                            '        return Action;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                            '    static FPlayerKeyMapping ' + create + '(const UInputAction* Action) { return FPlayerKeyMapping(FEnhancedActionKeyMapping(Action, EKeys::A)); }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static FEnhancedActionKeyMapping ' + mapping + '(const UInputAction* Action) { return FEnhancedActionKeyMapping(Action, EKeys::B); }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + before + '(const FPlayerKeyMapping& Value, const FEnhancedActionKeyMapping& Input) {',
                            '        return Input.IsPlayerMappable() && Input.GetMappingName() == FName(TEXT("AutoBindMapping"))',
                            '            && Input.GetMappingName() == Value.GetMappingName() && Input.Key == EKeys::B',
                            '            && Value.GetDefaultKey() == EKeys::A && Value.GetCurrentKey() == EKeys::A',
                            '            && Value.GetDisplayName().ToString() == TEXT("Original name")',
                            '            && Value.GetDisplayCategory().ToString() == TEXT("Original category");', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const FPlayerKeyMapping& Value, const UInputAction* Original, const UInputAction* Updated) {']
                if name == 'UpdateDefaultKeyFromActionKeyMapping':
                    oracles += ['        return Value.GetDefaultKey() == EKeys::B && Value.GetCurrentKey() == EKeys::A',
                                '            && Value.IsCustomized() && Value.GetAssociatedInputAction() == Original',
                                '            && Value.GetDisplayName().ToString() == TEXT("Original name")',
                                '            && Value.GetDisplayCategory().ToString() == TEXT("Original category");', '    }']
                else:
                    oracles += ['        return Original != Updated && Updated && Value.GetAssociatedInputAction() == Updated',
                                '            && Value.GetDisplayName().ToString() == TEXT("Updated name")',
                                '            && Value.GetDisplayCategory().ToString() == TEXT("Updated category")',
                                '            && Value.GetDefaultKey() == EKeys::A && Value.GetCurrentKey() == EKeys::A;', '    }']
                as_tests += ['class ' + holder + ' : AActor {',
                             '    UPROPERTY() const UInputAction Original;', '    UPROPERTY() const UInputAction Updated;', '}',
                             'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                             '    Holder.Original = UAutoBindCoverageOracle::' + action + '(false);',
                             '    Holder.Updated = UAutoBindCoverageOracle::' + action + '(true);',
                             '    T.ForceGarbageCollectionNow();',
                             '    T.AssertTrue(IsValid(Holder.Original) && IsValid(Holder.Updated));',
                             '    FPlayerKeyMapping Value = UAutoBindCoverageOracle::' + create + '(Holder.Original);',
                             '    FEnhancedActionKeyMapping Input = UAutoBindCoverageOracle::' + mapping + '(Holder.Updated);',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + before + '(Value, Input));',
                             '    Value.' + name + '(Input);',
                             '    Input = FEnhancedActionKeyMapping();',
                             '    T.ForceGarbageCollectionNow();',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Value, Holder.Original, Holder.Updated));', '}']
            case['behavior'] = 'generated-mapping-const-reference-synchronous-copy'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-object-owned-string-bool-query':
            expected['returnFlags'] = 0
            includes.update({'InputMappingContext.h', 'UserSettings/EnhancedInputUserSettings.h', 'UObject/UnrealType.h'})
            native_modules.add('EnhancedInput')
            create, check = 'CreateProfileOwner_' + token, 'CheckProfile_' + token
            if name not in {'HasMappingsForProfile', 'IsKeyProfileAvailable'}:
                case['behavior'] = 'registration-only-string-query-needs-state-recipe'
                registration_only.append(symbol['id'])
                continue
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + owner + '* ' + create + '() {',
                        '        auto* Value = NewObject<' + owner + '>();']
            if name == 'HasMappingsForProfile':
                oracles += ['        auto* Property = FindFProperty<FMapProperty>(UInputMappingContext::StaticClass(), TEXT("MappingProfileOverrides"));',
                            '        check(Property);',
                            '        FScriptMapHelper Map(Property, Property->ContainerPtrToValuePtr<void>(Value));',
                            '        Map.EmptyValues();',
                            '        const int32 Index = Map.AddDefaultValue_Invalid_NeedsRehash();',
                            '        CastFieldChecked<FStrProperty>(Property->KeyProp)->SetPropertyValue(Map.GetKeyPtr(Index), TEXT("AutoBindProfile.NonDefault"));',
                            '        Map.Rehash();']
                seed_check = 'Value->GetProfilesWithOverridenMappings().Contains(TEXT("AutoBindProfile.NonDefault"))'
            else:
                oracles += ['        FPlayerMappableKeyProfileCreationArgs Args;',
                            '        Args.ProfileType = UEnhancedPlayerMappableKeyProfile::StaticClass();',
                            '        Args.ProfileStringIdentifier = TEXT("AutoBindProfile.NonDefault");',
                            '        Args.bSetAsCurrentProfile = false;',
                            '        check(Value->CreateNewKeyProfile(Args));']
                seed_check = 'Value->GetAllAvailableKeyProfiles().Contains(TEXT("AutoBindProfile.NonDefault"))'
            oracles += ['        return Value;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const ' + owner + '* Value, bool Found, bool Missing, bool Empty) {',
                        '        return Value && ' + seed_check,
                        '            && Found && !Missing && !Empty',
                        '            && Found == Value->' + name + '(TEXT("AutoBindProfile.NonDefault"))',
                        '            && Missing == Value->' + name + '(TEXT("AutoBindProfile.Missing"))',
                        '            && Empty == Value->' + name + '(FString());', '    }']
            holder = 'AAutoBindStringQueryHolder_' + token
            as_tests += ['class ' + holder + ' : AActor {', '    UPROPERTY() ' + owner + ' Value;', '}',
                         'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                         '    Holder.Value = UAutoBindCoverageOracle::' + create + '();',
                         '    T.ForceGarbageCollectionNow();', '    T.AssertTrue(IsValid(Holder.Value));',
                         '    FString Profile = "AutoBindProfile.NonDefault";',
                         '    const bool Found = Holder.Value.' + name + '(Profile);',
                         '    T.AssertEquals(Profile, FString("AutoBindProfile.NonDefault"));',
                         '    Profile = "AutoBindProfile.Missing";',
                         '    const bool Missing = Holder.Value.' + name + '(Profile);',
                         '    const bool Empty = Holder.Value.' + name + '(FString());',
                         '    Profile = "";', '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Found, Missing, Empty));', '}']
            case['behavior'] = 'generated-owned-string-query-profile-positive-negative-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-gas-endtime-duration-output-query':
            includes.update({'AbilitySystemComponent.h', 'NativeGameplayTags.h', 'GameplayEffect.h',
                             'Engine/World.h', 'GameFramework/Actor.h'})
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            expected['returnFlags'] = 0
            expected['parameters'] = [{'type': 'FGameplayEffectQuery', 'flags': 0},
                                      {'type': 'float32', 'flags': 3}, {'type': 'float32', 'flags': 3}]
            create, query, check, clear = ('CreateGasEndDuration_' + token, 'InputGasEndDuration_' + token,
                                         'CheckGasEndDuration_' + token, 'ClearGasEndDuration_' + token)
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                '    static UAbilitySystemComponent* ' + create + '(AActor* Owner, bool Infinite) {',
                '        auto* Value = NewObject<UAbilitySystemComponent>(Owner);',
                '        Owner->AddInstanceComponent(Value); Value->RegisterComponent();',
                '        Value->InitAbilityActorInfo(Owner, Owner);',
                '        for (int32 Index = 0; Index < (Infinite ? 1 : 2); ++Index) {',
                '            auto* Effect = NewObject<UGameplayEffect>(Value);',
                '            Effect->DurationPolicy = Infinite ? EGameplayEffectDurationType::Infinite : EGameplayEffectDurationType::HasDuration;',
                '            Effect->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Index == 0 ? 120.0f : 47.0f));',
                '            FGameplayEffectSpec Spec(Effect, Value->MakeEffectContext(), 1.0f);',
                '            Spec.AddDynamicAssetTag(TAG_AutoBindGasOwnedQueryPresent.GetTag());',
                '            Value->ApplyGameplayEffectSpecToSelf(Spec);', '        }',
                '        return Value;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                '    static FGameplayEffectQuery ' + query + '(bool Missing) {',
                '        FGameplayTagContainer Tags;',
                '        Tags.AddTag(Missing ? TAG_AutoBindGasOwnedQueryMissing.GetTag() : TAG_AutoBindGasOwnedQueryPresent.GetTag());',
                '        return FGameplayEffectQuery::MakeQuery_MatchAnyEffectTags(Tags);', '    }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static bool ' + check + '(const UAbilitySystemComponent* Value, bool Actual, float EndTime, float Duration, int32 Variant, bool Active) {',
                '        if (!Value || !Value->GetWorld()) return false;',
                '        const float SeedEnd = Variant == 0 ? 0.0f : Variant == 2 ? 1.0e20f : 713.0f;',
                '        const float SeedDuration = Variant == 0 ? 713.0f : 919.0f;',
                '        float NativeEnd = SeedEnd, NativeDuration = SeedDuration;',
                '        const auto Query = ' + query + '(Variant == 1);',
                '        const bool Native = Value->GetActiveEffectsEndTimeAndDuration(Query, NativeEnd, NativeDuration);',
                '        if (Actual != Native || EndTime != NativeEnd || Duration != NativeDuration) return false;',
                '        const auto Handles = Value->GetActiveEffects(Query);',
                '        if (!Active || Variant == 1) return !Actual && Handles.Num() == 0 && EndTime == SeedEnd && Duration == SeedDuration;',
                '        if (!Actual || Handles.Num() != (Variant == 3 ? 1 : 2)) return false;',
                '        if (Variant == 3) return EndTime == -1.0f && Duration == -1.0f;',
                '        if (Variant == 2) return EndTime == SeedEnd && Duration == SeedDuration;',
                '        float ExpectedEnd = 0.0f, ExpectedDuration = 713.0f;',
                '        for (const auto Handle : Handles) {',
                '            const auto* Effect = Value->GetActiveGameplayEffect(Handle);',
                '            if (!Effect) return false;',
                '            if (Effect->GetEndTime() > ExpectedEnd) { ExpectedEnd = Effect->GetEndTime(); ExpectedDuration = Effect->GetDuration(); }',
                '        }',
                '        return EndTime == ExpectedEnd && Duration == ExpectedDuration && Duration == 120.0f;',
                '    }', '    UFUNCTION(meta=(ScriptCallable))',
                '    static void ' + clear + '(UAbilitySystemComponent* Value) { Value->RemoveActiveEffects(FGameplayEffectQuery()); }']
            holder = 'AAutoBindGasEndDurationHolder_' + token
            as_tests += ['class ' + holder + ' : AActor {', '    UPROPERTY() UAbilitySystemComponent Value;', '}',
                'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                '    for (int Variant = 0; Variant < 4; ++Variant) {',
                '        Holder.Value = UAutoBindCoverageOracle::' + create + '(Holder, Variant == 3);',
                '        FGameplayEffectQuery Query = UAutoBindCoverageOracle::' + query + '(Variant == 1);',
                '        for (int Pass = 0; Pass < 3; ++Pass) {',
                '            if (Pass == 1) T.ForceGarbageCollectionNow();',
                '            if (Pass == 2) UAutoBindCoverageOracle::' + clear + '(Holder.Value);',
                '            float32 EndTime = Variant == 0 ? 0.0f : Variant == 2 ? 1.0e20f : 713.0f;',
                '            float32 Duration = Variant == 0 ? 713.0f : 919.0f;',
                '            bool Actual = Holder.Value.' + name + '(Query, EndTime, Duration);',
                '            T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Actual, EndTime, Duration, Variant, Pass != 2));',
                '        }', '    }', '}']
            case['behavior'] = 'generated-gas-endtime-duration-seed-preserving-two-output-gc-removal'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-gas-active-effect-float-array-query':
            includes.update({'AbilitySystemComponent.h', 'NativeGameplayTags.h', 'GameplayEffect.h',
                             'Engine/World.h', 'GameFramework/Actor.h'})
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            expected['returnFlags'] = 0
            expected['parameters'] = [{'type': 'FGameplayEffectQuery', 'flags': 0}]
            create, query, check, clear = ('CreateGasArrays_' + token, 'InputGasArrays_' + token,
                                         'CheckGasArrays_' + token, 'ClearGasArrays_' + token)
            remaining = name == 'GetActiveEffectsTimeRemaining'
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                '    static UAbilitySystemComponent* ' + create + '(AActor* Owner) {',
                '        auto* Value = NewObject<UAbilitySystemComponent>(Owner);',
                '        Owner->AddInstanceComponent(Value); Value->RegisterComponent();',
                '        Value->InitAbilityActorInfo(Owner, Owner);',
                '        for (int32 Index = 0; Index < 2; ++Index) {',
                '            auto* Effect = NewObject<UGameplayEffect>(Value);',
                '            Effect->DurationPolicy = EGameplayEffectDurationType::HasDuration;',
                '            Effect->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Index == 0 ? 120.0f : 47.0f));',
                '            FGameplayEffectSpec Spec(Effect, Value->MakeEffectContext(), 1.0f);',
                '            Spec.AddDynamicAssetTag(Index == 0 ? TAG_AutoBindGasOwnedQueryPresent.GetTag() : TAG_AutoBindGasArraySecond.GetTag());',
                '            Value->ApplyGameplayEffectSpecToSelf(Spec);', '        }',
                '        return Value;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                '    static FGameplayEffectQuery ' + query + '(int32 Selection) {',
                '        if (Selection == 2) return FGameplayEffectQuery();',
                '        FGameplayTagContainer Tags;',
                '        Tags.AddTag(Selection == 1 ? TAG_AutoBindGasOwnedQueryPresent.GetTag() : TAG_AutoBindGasOwnedQueryMissing.GetTag());',
                '        return FGameplayEffectQuery::MakeQuery_MatchAnyEffectTags(Tags);', '    }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static bool ' + check + '(const UAbilitySystemComponent* Value, const TArray<float>& Result, int32 Selection, bool Active) {',
                '        if (!Value || !Value->GetWorld()) return false;',
                '        const auto Query = ' + query + '(Selection);',
                '        const auto Native = Value->' + name + '(Query);',
                '        const auto Handles = Value->GetActiveEffects(Query);',
                '        const int32 Count = Active ? (Selection == 2 ? 2 : Selection == 1 ? 1 : 0) : 0;',
                '        if (Result.Num() != Count || Native.Num() != Count || Handles.Num() != Count) return false;',
                '        for (int32 Index = 0; Index < Count; ++Index) {',
                '            const auto* Effect = Value->GetActiveGameplayEffect(Handles[Index]);',
                '            if (!Effect || Effect->GetDuration() != (Index == 0 ? 120.0f : 47.0f)) return false;',
                ('            if (!FMath::IsNearlyEqual(Result[Index], Native[Index], 0.01f) || Result[Index] <= 0.0f || Result[Index] > Effect->GetDuration()) return false;'
                 if remaining else '            if (Result[Index] != Native[Index] || Result[Index] != Effect->GetDuration()) return false;'),
                '        }', '        return true;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                '    static void ' + clear + '(UAbilitySystemComponent* Value) { Value->RemoveActiveEffects(FGameplayEffectQuery()); }']
            holder = 'AAutoBindGasArrayHolder_' + token
            as_tests += ['class ' + holder + ' : AActor {',
                '    UPROPERTY() UAbilitySystemComponent Value;', '}',
                'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                '    Holder.Value = UAutoBindCoverageOracle::' + create + '(Holder);',
                '    FGameplayEffectQuery All = UAutoBindCoverageOracle::' + query + '(2);',
                '    TArray<float32> Saved = Holder.Value.' + name + '(All);',
                '    TArray<float32> Original = Saved;',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Saved, 2, true));',
                '    TArray<float32> Copy = Saved; Copy[0] = -713.0f; Copy.Empty();']
            for selection in (1, 2, 0):
                as_tests += ['    T.AssertTrue(UAutoBindCoverageOracle::' + check
                    + '(Holder.Value, Holder.Value.' + name + '(UAutoBindCoverageOracle::' + query
                    + '(' + str(selection) + ')), ' + str(selection) + ', true));']
            as_tests += ['    T.ForceGarbageCollectionNow();',
                '    T.AssertTrue(IsValid(Holder.Value));',
                '    T.AssertEquals(Saved.Num(), 2);',
                '    T.AssertEquals(Saved[0], Original[0]); T.AssertEquals(Saved[1], Original[1]);',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Value.' + name + '(All), 2, true));',
                '    UAutoBindCoverageOracle::' + clear + '(Holder.Value);',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Value.' + name + '(All), 2, false));',
                '    T.AssertEquals(Saved[0], Original[0]); T.AssertEquals(Saved[1], Original[1]);', '}']
            case['behavior'] = 'generated-owned-gas-active-effect-float-array-selection-copy-gc-removal'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-gas-object-value-scalar-query':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            expected['returnFlags'] = 0
            # Input is a script-owned copy even when the native declaration takes const&.
            for parameter in expected['parameters']:
                parameter['flags'] = 0
            if owner == 'UAbilitySystemComponent' and name in {'GetTagCount', 'MatchesGameplayTagQuery'}:
                includes.update({'NativeGameplayTags.h', 'GameplayTagContainer.h'})
                create, check = 'CreateGasTags_' + token, 'CheckGasTags_' + token
                query = name == 'MatchesGameplayTagQuery'
                input_type = 'FGameplayTagQuery' if query else 'FGameplayTag'
                input_fn = 'InputGasTags_' + token
                result_type = 'bool' if query else 'int32'
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                    '    static UAbilitySystemComponent* ' + create + '() {',
                    '        auto* Value = NewObject<UAbilitySystemComponent>();',
                    '        Value->AddLooseGameplayTag(TAG_AutoBindGasOwnedQueryPresent, 3);',
                    '        return Value;', '    }',
                    '    UFUNCTION(meta=(ScriptCallable))',
                    '    static ' + input_type + ' ' + input_fn + '(bool Present) {',
                    '        FGameplayTag Tag = Present ? TAG_AutoBindGasOwnedQueryPresent.GetTag() : TAG_AutoBindGasOwnedQueryMissing.GetTag();']
                if query:
                    oracles += ['        return FGameplayTagQuery::MakeQuery_MatchTag(Tag);']
                else:
                    oracles += ['        return Tag;']
                oracles += ['    }', '    UFUNCTION(meta=(ScriptCallable))',
                    '    static bool ' + check + '(const UAbilitySystemComponent* Value, ' + result_type + ' Present, ' + result_type + ' Missing) {',
                    '        return Value && Present == ' + ('true' if query else '3') + ' && Missing == ' + ('false' if query else '0'),
                    '            && Present == Value->' + name + '(' + input_fn + '(true))',
                    '            && Missing == Value->' + name + '(' + input_fn + '(false));', '    }']
                holder = 'AAutoBindGasTagsHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {', '    UPROPERTY() UAbilitySystemComponent Value;', '}',
                    'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                    '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                    '    Holder.Value = UAutoBindCoverageOracle::' + create + '();',
                    '    T.ForceGarbageCollectionNow();', '    T.AssertTrue(IsValid(Holder.Value));',
                    '    ' + input_type + ' Present = UAutoBindCoverageOracle::' + input_fn + '(true);',
                    '    ' + input_type + ' Missing = UAutoBindCoverageOracle::' + input_fn + '(false);',
                    '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Value.' + name + '(Present), Holder.Value.' + name + '(Missing)));',
                    '    T.ForceGarbageCollectionNow();',
                    '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Value.' + name + '(Present), Holder.Value.' + name + '(Missing)));', '}']
                case['behavior'] = 'generated-owned-gas-value-tag-positive-negative-gc'
                behavioral.append(symbol['id'])
            elif owner == 'UAbilitySystemComponent' and name == 'GetActiveEffectsEndTime':
                includes.update({'NativeGameplayTags.h', 'GameplayEffect.h', 'Engine/World.h', 'GameFramework/Actor.h'})
                create, input_fn, check, clear = ('CreateGasEffects_' + token, 'InputGasEffects_' + token,
                                                 'CheckGasEffects_' + token, 'ClearGasEffects_' + token)
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                    '    static UAbilitySystemComponent* ' + create + '(AActor* Owner) {',
                    '        auto* Value = NewObject<UAbilitySystemComponent>(Owner);',
                    '        Owner->AddInstanceComponent(Value);',
                    '        Value->RegisterComponent();',
                    '        Value->InitAbilityActorInfo(Owner, Owner);',
                    '        auto* Effect = NewObject<UGameplayEffect>(Value);',
                    '        Effect->DurationPolicy = EGameplayEffectDurationType::HasDuration;',
                    '        Effect->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(120.0f));',
                    '        FGameplayEffectSpec Spec(Effect, Value->MakeEffectContext(), 1.0f);',
                    '        Spec.AddDynamicAssetTag(TAG_AutoBindGasOwnedQueryPresent.GetTag());',
                    '        Value->ApplyGameplayEffectSpecToSelf(Spec);',
                    '        return Value;', '    }',
                    '    UFUNCTION(meta=(ScriptCallable))',
                    '    static FGameplayEffectQuery ' + input_fn + '(bool Present) {',
                    '        FGameplayTagContainer Tags;',
                    '        Tags.AddTag(Present ? TAG_AutoBindGasOwnedQueryPresent.GetTag() : TAG_AutoBindGasOwnedQueryMissing.GetTag());',
                    '        return FGameplayEffectQuery::MakeQuery_MatchAnyEffectTags(Tags);', '    }',
                    '    UFUNCTION(meta=(ScriptCallable))',
                    '    static bool ' + check + '(const UAbilitySystemComponent* Value, float Present, float Missing, int32 Count, bool Active) {',
                    '        if (!Value || !Value->GetWorld() || Count != (Active ? 1 : 0)',
                    '            || Count != Value->GetNumActiveGameplayEffects()) return false;',
                    '        const auto Handles = Value->GetActiveEffects(' + input_fn + '(true));',
                    '        if (Handles.Num() != Count || Value->GetActiveEffects(' + input_fn + '(false)).Num() != 0) return false;',
                    '        if (Active) {',
                    '            const auto* Effect = Value->GetActiveGameplayEffect(Handles[0]);',
                    '            if (!Effect || Effect->GetDuration() != 120.0f || Present != Effect->GetEndTime()',
                    '                || Present <= Value->GetWorld()->GetTimeSeconds()) return false;',
                    '        } else if (Present != 0.0f) return false;',
                    '        return Missing == 0.0f && Present == Value->GetActiveEffectsEndTime(' + input_fn + '(true))',
                    '            && Missing == Value->GetActiveEffectsEndTime(' + input_fn + '(false));', '    }',
                    '    UFUNCTION(meta=(ScriptCallable))',
                    '    static void ' + clear + '(UAbilitySystemComponent* Value) {',
                    '        Value->RemoveActiveEffects(FGameplayEffectQuery());', '    }']
                holder = 'AAutoBindGasEffectsHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {', '    UPROPERTY() UAbilitySystemComponent Value;', '}',
                    'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                    '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                    '    Holder.Value = UAutoBindCoverageOracle::' + create + '(Holder);',
                    '    FGameplayEffectQuery Present = UAutoBindCoverageOracle::' + input_fn + '(true);',
                    '    FGameplayEffectQuery Missing = UAutoBindCoverageOracle::' + input_fn + '(false);']
                for after_gc in (False, True):
                    if after_gc:
                        as_tests += ['    T.ForceGarbageCollectionNow();', '    T.AssertTrue(IsValid(Holder.Value));']
                    as_tests += ['    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Value.GetActiveEffectsEndTime(Present), Holder.Value.GetActiveEffectsEndTime(Missing), Holder.Value.GetNumActiveGameplayEffects(), true));']
                as_tests += ['    UAutoBindCoverageOracle::' + clear + '(Holder.Value);',
                    '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Value.GetActiveEffectsEndTime(Present), Holder.Value.GetActiveEffectsEndTime(Missing), Holder.Value.GetNumActiveGameplayEffects(), false));', '}']
                case['behavior'] = 'generated-owned-gas-active-effect-end-time-count-query-gc-removal'
                case['relatedBehavior'] = 'UAbilitySystemComponent::GetNumActiveGameplayEffects'
                behavioral.append(symbol['id'])
            else:
                case['behavior'] = 'registration-only-no-owned-state-recipe'
                case['behaviorReason'] = 'No nondefault effect/async-loading receiver state recipe is generated.'
                registration_only.append(symbol['id'])
        elif symbol.get('reason') == 'registered-gas-object-int-bool-query':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            expected['returnFlags'] = 0
            if owner == 'UAbilitySystemComponent' and name in {'IsGenericConfirmInputBound', 'IsGenericCancelInputBound'}:
                confirm = name == 'IsGenericConfirmInputBound'
                field = 'GenericConfirmInputID' if confirm else 'GenericCancelInputID'
                callback = 'GenericLocalConfirmCallbacks' if confirm else 'GenericLocalCancelCallbacks'
                create, check = 'CreateGasInput_' + token, 'CheckGasInput_' + token
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static UAbilitySystemComponent* ' + create + '(bool Bound) {',
                            '        auto* Value = NewObject<UAutoBindGasInputFixture>();',
                            '        Value->' + field + ' = 37;',
                            '        if (Bound) Value->' + callback + '.AddDynamic(Value, &UAutoBindGasInputFixture::OnInput);',
                            '        return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const UAbilitySystemComponent* Value, bool Match, bool Miss, bool Bound) {',
                            '        return Value && Value->' + field + ' == 37 && Match == Bound && !Miss',
                            '            && Match == Value->' + name + '(37) && Miss == Value->' + name + '(91);', '    }']
                holder = 'AAutoBindGasInputHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {',
                             '    UPROPERTY() UAbilitySystemComponent Bound;',
                             '    UPROPERTY() UAbilitySystemComponent Unbound;', '}',
                             'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                             '    Holder.Bound = UAutoBindCoverageOracle::' + create + '(true);',
                             '    Holder.Unbound = UAutoBindCoverageOracle::' + create + '(false);',
                             '    T.ForceGarbageCollectionNow();',
                             '    T.AssertTrue(IsValid(Holder.Bound));', '    T.AssertTrue(IsValid(Holder.Unbound));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Bound, Holder.Bound.' + name + '(37), Holder.Bound.' + name + '(91), true));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Unbound, Holder.Unbound.' + name + '(37), Holder.Unbound.' + name + '(91), false));', '}']
                case['behavior'] = 'generated-gas-int-bool-nondefault-id-bound-unbound-gc'
                behavioral.append(symbol['id'])
            else:
                case['behavior'] = 'registration-only-no-owned-state-recipe'
                case['behaviorReason'] = 'No nondefault receiver-state recipe is generated for this predicate.'
                registration_only.append(symbol['id'])
        elif symbol.get('reason') == 'registered-gas-object-scalar-query':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.update({'GameplayAbilities', 'GameplayTags', 'GameplayTasks'})
            expected['returnFlags'] = 0
            if owner == 'UAbilitySystemComponent' and name in {'CanPredict', 'GetAbilityLastActivatedTime'}:
                result = 'bool' if name == 'CanPredict' else 'float'
                create, check = 'CreateGasScalar_' + token, 'CheckGasScalar_' + token
                seed = ('        Value->ScopedPredictionKey.Current = Positive ? 17 : 0;' if name == 'CanPredict'
                        else '        Value->SeedActivationTime(Positive ? 17.25f : 42.5f);')
                known = ('Positive' if name == 'CanPredict' else '(Positive ? 17.25f : 42.5f)')
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static UAbilitySystemComponent* ' + create + '(bool Positive) {',
                            '        auto* Value = NewObject<UAutoBindGasScalarFixture>();', seed,
                            '        return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const UAbilitySystemComponent* Value, ' + result + ' Actual, bool Positive) {',
                            '        return Value && Actual == ' + known + ' && Actual == Value->' + name + '();', '    }']
                holder = 'AAutoBindGasScalarHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {',
                             '    UPROPERTY() UAbilitySystemComponent Positive;',
                             '    UPROPERTY() UAbilitySystemComponent Negative;', '}',
                             'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                             '    Holder.Positive = UAutoBindCoverageOracle::' + create + '(true);',
                             '    Holder.Negative = UAutoBindCoverageOracle::' + create + '(false);',
                             '    T.ForceGarbageCollectionNow();',
                             '    T.AssertTrue(IsValid(Holder.Positive));',
                             '    T.AssertTrue(IsValid(Holder.Negative));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Positive, Holder.Positive.' + name + '(), true));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Negative, Holder.Negative.' + name + '(), false));', '}']
                case['behavior'] = 'generated-gas-scalar-nondefault-positive-negative-gc'
                behavioral.append(symbol['id'])
            else:
                case['behavior'] = 'registration-only-no-owned-state-recipe'
                case['behaviorReason'] = 'No nondefault active-effect lifecycle recipe is generated.'
                registration_only.append(symbol['id'])
        elif symbol.get('reason') == 'registered-object-native-virtual-call':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            if owner == 'UAbilitySystemComponent' and name in {'ApplyGameplayEffectSpecToSelf', 'ApplyGameplayEffectSpecToTarget'}:
                includes.add('GameplayEffect.h')
                native_modules.update({'GameplayTags', 'GameplayTasks'})
                create, spec, check = 'CreateApplySpec_' + token, 'CreateEffectSpec_' + token, 'CheckApplySpec_' + token
                target = name.endswith('ToTarget')
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static UAbilitySystemComponent* ' + create + '(AActor* Owner) {',
                            '        auto* Value = NewObject<UAbilitySystemComponent>(Owner);',
                            '        Owner->AddInstanceComponent(Value); Value->RegisterComponent(); Value->InitAbilityActorInfo(Owner, Owner); return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static UGameplayEffect* CreateEffectDefinition_' + token + '(UAbilitySystemComponent* Source) {',
                            '        auto* Effect = NewObject<UGameplayEffect>(Source); Effect->DurationPolicy = EGameplayEffectDurationType::Infinite; return Effect;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static FGameplayEffectSpecHandle ' + spec + '(UAbilitySystemComponent* Source, UGameplayEffect* Effect) {',
                            '        return FGameplayEffectSpecHandle(new FGameplayEffectSpec(Effect, Source->MakeEffectContext(), 1.0f));', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(UAbilitySystemComponent* Actual, UAbilitySystemComponent* NativeSource, UAbilitySystemComponent* NativeTarget, UAbilitySystemComponent* Legacy, const FGameplayEffectSpec& Spec, FPredictionKey Key, FActiveGameplayEffectHandle Handle) {',
                            '        const auto Native = NativeSource->' + name + '(Spec, ' + ('NativeTarget, ' if target else '') + 'Key);',
                            '        const auto* ActualEffect = Actual->GetActiveGameplayEffect(Handle);',
                            '        const auto* NativeEffect = ' + ('NativeTarget' if target else 'NativeSource') + '->GetActiveGameplayEffect(Native);',
                            '        return Actual->IsOwnerActorAuthoritative() && Handle.IsValid() && Native.IsValid()',
                            '            && ActualEffect && NativeEffect && Legacy->GetNumActiveGameplayEffects() == 1',
                            '            && ActualEffect->PredictionKey.Current == NativeEffect->PredictionKey.Current',
                            '            && ActualEffect->PredictionKey.Base == NativeEffect->PredictionKey.Base',
                            '            && ActualEffect->PredictionKey.bIsServerInitiated == NativeEffect->PredictionKey.bIsServerInitiated',
                            '            && Actual->GetNumActiveGameplayEffects() == 1',
                            '            && Actual->GetNumActiveGameplayEffects() == ' + ('NativeTarget' if target else 'NativeSource') + '->GetNumActiveGameplayEffects();', '    }']
                holder = 'AAutoBindApplySpecHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {',
                             '    UPROPERTY() UAbilitySystemComponent Source;', '    UPROPERTY() UAbilitySystemComponent Target;',
                             '    UPROPERTY() UAbilitySystemComponent NativeSource;', '    UPROPERTY() UAbilitySystemComponent NativeTarget;',
                             '    UPROPERTY() UAbilitySystemComponent Legacy;', '    UPROPERTY() UGameplayEffect Definition;', '}',
                             'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + holder + ' Holder = SpawnActor(' + holder + ');']
                for field in ('Source', 'Target', 'NativeSource', 'NativeTarget', 'Legacy'):
                    as_tests += ['    Holder.' + field + ' = UAutoBindCoverageOracle::' + create + '(Holder);']
                as_tests += ['    T.ForceGarbageCollectionNow();',
                             '    Holder.Definition = UAutoBindCoverageOracle::CreateEffectDefinition_' + token + '(Holder.Source);',
                             '    FGameplayEffectSpecHandle SpecHandle = UAutoBindCoverageOracle::' + spec + '(Holder.Source, Holder.Definition);',
                             '    FGameplayEffectSpec Spec = SpecHandle.GetSpec();',
                             '    FPredictionKey Key; Key.Current = 37; Key.Base = 13; Key.bIsServerInitiated = true;',
                             '    T.ForceGarbageCollectionNow();',
                             '    Holder.Legacy.ApplyGameplayEffectSpecToSelf(SpecHandle);',
                             '    FActiveGameplayEffectHandle Handle = Holder.Source.' + name + '(Spec, ' + ('Holder.Target, ' if target else '') + 'Key);',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.' + ('Target' if target else 'Source') + ', Holder.NativeSource, Holder.NativeTarget, Holder.Legacy, Spec, Key, Handle));', '}']
                case['behavior'] = 'native-authority-apply-spec-explicit-key-handle-active-count'
                behavioral.append(symbol['id'])
            elif symbol['canonicalName'] in {'UAbilitySystemComponent::AbilityLocalInputPressed',
                                            'UAbilitySystemComponent::GetGameplayTaskAvatar'}:
                native_modules.update({'GameplayTags', 'GameplayTasks'})
                includes.add('GameplayTask.h')
                create, check = 'CreateVirtualCall_' + token, 'CheckVirtualCall_' + token
                handle = name == 'GetGameplayTaskAvatar'
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static UAbilitySystemComponent* ' + create + '(AActor* Result) {',
                            '        auto* Value = NewObject<UAutoBindNativeVirtualCallFixture>(); Value->NativeResult = Result; return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))']
                if handle:
                    oracles += ['    static UGameplayTask* VirtualTask_' + token + '() { return NewObject<UAutoBindVirtualTaskFixture>(); }',
                                '    UFUNCTION(meta=(ScriptCallable))',
                                '    static bool ' + check + '(const UAbilitySystemComponent* Value, const UGameplayTask* Task, AActor* Actual, AActor* Expected, int32 Calls) {',
                                '        const auto* Derived = Cast<UAutoBindNativeVirtualCallFixture>(Value);',
                                '        if (!Derived || Derived->AvatarCalls != Calls || Derived->LastTask != Task || Actual != Expected) return false;',
                                '        return Value->GetGameplayTaskAvatar(Task) == Actual && Derived->AvatarCalls == Calls + 1;', '    }']
                else:
                    oracles += ['    static bool ' + check + '(UAbilitySystemComponent* Value, int32 Input, int32 Calls) {',
                                '        auto* Derived = Cast<UAutoBindNativeVirtualCallFixture>(Value);',
                                '        if (!Derived || Derived->PressedCalls != Calls || Derived->LastInput != Input) return false;',
                                '        Value->AbilityLocalInputPressed(-Input);',
                                '        return Derived->PressedCalls == Calls + 1 && Derived->LastInput == -Input;', '    }']
                holder = 'AAutoBindVirtualCallHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {', '    UPROPERTY() UAbilitySystemComponent Value;',
                             '    UPROPERTY() UAbilitySystemComponent Empty;', '    UPROPERTY() UGameplayTask Task;', '}',
                             'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                             '    Holder.Value = UAutoBindCoverageOracle::' + create + '(Holder);']
                if handle:
                    as_tests += ['    Holder.Empty = UAutoBindCoverageOracle::' + create + '(nullptr);',
                                 '    Holder.Task = UAutoBindCoverageOracle::VirtualTask_' + token + '();']
                for index, calls in enumerate((1, 3, 5)):
                    if index:
                        as_tests += ['    T.ForceGarbageCollectionNow();']
                    as_tests += ['    T.AssertTrue(IsValid(Holder.Value));',
                                 '    UAbilitySystemComponent Copy' + str(index) + ' = Holder.Value;']
                    if handle:
                        argument = 'Holder.Task' if index == 1 else 'nullptr'
                        as_tests += ['    T.AssertTrue(IsValid(Holder.Task));', '    T.AssertTrue(IsValid(Holder.Empty));',
                                     '    AActor Actual' + str(index) + ' = Copy' + str(index) + '.GetGameplayTaskAvatar(' + argument + ');',
                                     '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Copy' + str(index) + ', ' + argument + ', Actual' + str(index) + ', Holder, ' + str(calls) + '));',
                                     '    AActor Empty' + str(index) + ' = Holder.Empty.GetGameplayTaskAvatar(' + argument + ');',
                                     '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Empty, ' + argument + ', Empty' + str(index) + ', nullptr, ' + str(calls) + '));']
                    else:
                        input_ = (37, -41, 83)[index]
                        as_tests += ['    Copy' + str(index) + '.AbilityLocalInputPressed(' + str(input_) + ');',
                                     '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Copy' + str(index) + ', ' + str(input_) + ', ' + str(calls) + '));']
                as_tests += ['}']
                case['behavior'] = 'generated-native-virtual-call-oracle-inputs-null-two-gc' if handle else 'generated-native-virtual-call-oracle-inputs-two-gc'
                behavioral.append(symbol['id'])
            else:
                case['behavior'] = 'registration-only-native-virtual-call'
                case['behaviorReason'] = 'No owned-state business recipe for this native virtual call.'
                registration_only.append(symbol['id'])
        elif symbol.get('reason') == 'registered-object-native-virtual-bool-query':
            expected['returnFlags'] = 0
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            if symbol['canonicalName'] == 'UAbilitySystemComponent::ShouldDoServerAbilityRPCBatch':
                native_modules.update({'GameplayTags', 'GameplayTasks'})
                create, check = 'CreateVirtualBool_' + token, 'CheckVirtualBool_' + token
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static UAbilitySystemComponent* ' + create + '(bool Positive) {',
                            '        auto* Value = NewObject<UAutoBindNativeVirtualBoolFixture>();',
                            '        Value->Result = Positive; return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const UAbilitySystemComponent* Value, bool Actual, bool Positive, int32 Calls) {',
                            '        const auto* Derived = Cast<UAutoBindNativeVirtualBoolFixture>(Value);',
                            '        if (!Derived || Derived->Calls != Calls || Actual != Positive) return false;',
                            '        const bool Native = Value->ShouldDoServerAbilityRPCBatch();',
                            '        return Native == Actual && Derived->Calls == Calls + 1;', '    }']
                holder = 'AAutoBindVirtualBoolHolder_' + token
                as_tests += ['class ' + holder + ' : AActor {',
                             '    UPROPERTY() UAbilitySystemComponent Positive;',
                             '    UPROPERTY() UAbilitySystemComponent Negative;', '}',
                             'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                             '    Holder.Positive = UAutoBindCoverageOracle::' + create + '(true);',
                             '    Holder.Negative = UAutoBindCoverageOracle::' + create + '(false);']
                for calls in (1, 3, 5):
                    if calls != 1:
                        as_tests += ['    T.ForceGarbageCollectionNow();']
                    as_tests += ['    T.AssertTrue(IsValid(Holder.Positive));',
                                 '    T.AssertTrue(IsValid(Holder.Negative));',
                                 '    UAbilitySystemComponent Copy' + str(calls) + ' = Holder.Positive;',
                                 '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Copy' + str(calls) + ', Copy' + str(calls) + '.' + name + '(), true, ' + str(calls) + '));',
                                 '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Negative, Holder.Negative.' + name + '(), false, ' + str(calls) + '));']
                as_tests += ['}']
                case['behavior'] = 'generated-native-vtable-override-bool-counts-copy-two-gc'
                behavioral.append(symbol['id'])
            else:
                case['behavior'] = 'registration-only-no-owned-state-recipe'
                case['behaviorReason'] = 'Native virtual dispatch requires a legal initialized derived UObject recipe.'
                registration_only.append(symbol['id'])
        elif symbol.get('reason') == 'registered-object-inline-value-query':
            includes.update({public_header_include(symbol['headerPath']), 'UObject/UnrealType.h'})
            native_modules.add('EnhancedInput')
            expected['returnFlags'] = 0
            result = symbol['returnType']['canonicalName']
            field, seed = {
                'GetRegistrationTrackingMode': ('RegistrationTrackingMode', 'EMappingContextRegistrationTrackingMode::CountRegistrations'),
                'GetInputModeFilterOptions': ('InputModeFilterOptions', 'EMappingContextInputModeFilterOptions::UseCustomQuery'),
                'ShouldLogMappingContextRedirects': ('bShouldLogMappingContextRedirects', 'true'),
            }[name]
            create, check = 'CreateObject_' + token, 'CheckObject_' + token
            assignment = (['        auto* Property = FindFProperty<FBoolProperty>(' + owner + '::StaticClass(), TEXT("' + field + '"));',
                           '        check(Property); Property->SetPropertyValue_InContainer(Value, true);'] if result == 'bool' else
                          ['        auto* Property = FindFProperty<FEnumProperty>(' + owner + '::StaticClass(), TEXT("' + field + '"));',
                           '        check(Property); Property->GetUnderlyingProperty()->SetIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Value), static_cast<int64>(' + seed + '));'])
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + owner + '* ' + create + '() {',
                        '        auto* Value = NewObject<' + owner + '>();'] + assignment + [
                        '        return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const ' + owner + '* Value, ' + result + ' Actual) {',
                        '        return Value && Actual == ' + seed + ' && Actual == Value->' + name + '();', '    }']
            holder = 'AAutoBindObjectValueHolder_' + token
            as_tests += ['class ' + holder + ' : AActor {', '    UPROPERTY() ' + owner + ' Value;', '}',
                         'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                         '    Holder.Value = UAutoBindCoverageOracle::' + create + '();',
                         '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(IsValid(Holder.Value));',
                         '    const ' + result + ' Actual = Holder.Value.' + name + '();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Actual));', '}']
            case['behavior'] = 'generated-object-inline-value-nondefault-after-persistent-field-gc'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'registered-const-object-handle-query'
              and symbol['canonicalName'] == 'FInputActionInstance::GetSourceAction'):
            includes.add('InputAction.h')
            native_modules.add('EnhancedInput')
            create, check = 'CreateSource_' + token, 'CheckSource_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FInputActionInstance ' + create + '() { return FInputActionInstance(NewObject<UInputAction>()); }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FInputActionInstance& Instance, const UInputAction* Actual) {',
                        '        return Actual && Actual == Instance.GetSourceAction().Get();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FInputActionInstance Empty;',
                         '    T.AssertTrue(Empty.GetSourceAction() == nullptr);',
                         '    FInputActionInstance Instance = UAutoBindCoverageOracle::' + create + '();',
                         '    AAutoBindConstObjectHolder Holder = SpawnActor(AAutoBindConstObjectHolder);',
                         '    Holder.Action = Instance.GetSourceAction();',
                         '    const FName ActionName = Holder.Action.GetName();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Instance, Holder.Action));',
                         '    Instance = FInputActionInstance();',
                         '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(IsValid(Holder.Action));',
                         '    T.AssertTrue(Holder.Action.GetName() == ActionName);',
                         '    T.AssertTrue(Instance.GetSourceAction() == nullptr);', '}']
            case['behavior'] = 'generated-const-object-handle-retained-after-owner-reset-gc'
            case['mutableNegativeValidation'] = 'not-executed-public-CompileFunction-invalid-configuration'
            behavioral.append(symbol['id'])
        elif symbol['canonicalName'] == 'FPlayerKeyMapping::GetAssociatedInputAction':
            includes.update({'InputAction.h', 'EnhancedActionKeyMapping.h', 'UserSettings/EnhancedInputUserSettings.h',
                             'InputCoreTypes.h'})
            native_modules.update({'EnhancedInput', 'InputCore'})
            create, check = 'CreateAssociated_' + token, 'CheckAssociated_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FPlayerKeyMapping ' + create + '() {',
                        '        return FPlayerKeyMapping(FEnhancedActionKeyMapping(NewObject<UInputAction>(), EKeys::A));', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FPlayerKeyMapping& Mapping, const UInputAction* Actual) {',
                        '        return Actual && Actual == Mapping.GetAssociatedInputAction();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FPlayerKeyMapping Mapping = UAutoBindCoverageOracle::' + create + '();',
                         '    AAutoBindConstObjectHolder Holder = SpawnActor(AAutoBindConstObjectHolder);',
                         '    Holder.Action = Mapping.GetAssociatedInputAction();',
                         '    const FName ActionName = Holder.Action.GetName();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Mapping, Holder.Action));',
                         '    Mapping = FPlayerKeyMapping();',
                         '    T.ForceGarbageCollectionNow();',
                         '    T.AssertTrue(IsValid(Holder.Action));',
                         '    T.AssertTrue(Holder.Action.GetName() == ActionName);',
                         '    T.AssertTrue(Mapping.GetAssociatedInputAction() == nullptr);', '}']
            case['behavior'] = 'generated-existing-const-object-handle-retained-after-owner-reset-gc'
            case['mutableNegativeValidation'] = 'not-executed-public-CompileFunction-invalid-configuration'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-input-action-settings-object-handle':
            includes.update({'InputAction.h', 'PlayerMappableKeySettings.h', 'UObject/UnrealType.h'})
            native_modules.add('EnhancedInput')
            create, check, clear = 'CreateAction_' + token, 'CheckSettings_' + token, 'ClearSettings_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static UInputAction* ' + create + '() {',
                        '        auto* Action = NewObject<UInputAction>();',
                        '        auto* Settings = NewObject<UPlayerMappableKeySettings>(Action);',
                        '        auto* Property = FindFProperty<FObjectProperty>(UInputAction::StaticClass(), TEXT("PlayerMappableKeySettings"));',
                        '        check(Property); Property->SetObjectPropertyValue_InContainer(Action, Settings);',
                        '        return Action;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const UInputAction* Action, const UPlayerMappableKeySettings* Actual, bool Cleared) {',
                        '        const auto* Native = Action->GetPlayerMappableKeySettings().Get();',
                        '        return Cleared ? (!Native && !Actual) : (Native && Actual == Native && Actual->GetOuter() == Action);', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static void ' + clear + '(UInputAction* Action) {',
                        '        auto* Property = FindFProperty<FObjectProperty>(UInputAction::StaticClass(), TEXT("PlayerMappableKeySettings"));',
                        '        check(Property); Property->SetObjectPropertyValue_InContainer(Action, nullptr);', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    UInputAction Action = UAutoBindCoverageOracle::' + create + '();',
                         '    UPlayerMappableKeySettings Settings = Action.GetPlayerMappableKeySettings();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Action, Settings, false));',
                         '    UAutoBindCoverageOracle::' + clear + '(Action);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Action, Action.GetPlayerMappableKeySettings(), true));', '}']
            case['behavior'] = 'generated-input-action-borrowed-object-handle'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'registered-owned-value-copy-query':
            expected['returnFlags'] = 0
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            if symbol['canonicalName'] == 'FGameplayEffectModifierMagnitude::GetSetByCallerFloat':
                native_modules.add('GameplayTags')
                create, check = 'CreateOwnedResult_' + token, 'CheckOwnedResult_' + token
                change = 'ChangeOwnedResult_' + token
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static FGameplayEffectModifierMagnitude ' + create + '() {',
                            '        FSetByCallerFloat Input; Input.DataName = TEXT("OwnedReferenceInput");',
                            '        return FGameplayEffectModifierMagnitude(Input);', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static void ' + change + '(FSetByCallerFloat& Snapshot, FName Name) { Snapshot.DataName = Name; }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + check + '(const FGameplayEffectModifierMagnitude& Owner, const FSetByCallerFloat& Snapshot, FName Expected) {',
                            '        return Owner.GetSetByCallerFloat().DataName == TEXT("OwnedReferenceInput") && Snapshot.DataName == Expected;', '    }']
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    FGameplayEffectModifierMagnitude Owner = UAutoBindCoverageOracle::' + create + '();',
                             '    FSetByCallerFloat Snapshot = Owner.GetSetByCallerFloat();',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Owner, Snapshot, n"OwnedReferenceInput"));',
                             '    UAutoBindCoverageOracle::' + change + '(Snapshot, n"DetachedSnapshot");',
                             '    FSetByCallerFloat Copy = Snapshot;',
                             '    UAutoBindCoverageOracle::' + change + '(Snapshot, n"ChangedAgain");',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Owner, Copy, n"DetachedSnapshot"));']
                for unused in range(2):
                    as_tests += ['    T.ForceGarbageCollectionNow();',
                                 '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Owner, Snapshot, n"ChangedAgain"));',
                                 '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Owner, Copy, n"DetachedSnapshot"));']
                as_tests += ['}']
                case['behavior'] = 'generated-owned-struct-reference-detached-native-copy-two-gc'
                behavioral.append(symbol['id'])
            else:
                case['behavior'] = 'registration-only-no-owned-state-recipe'
                case['behaviorReason'] = 'No independent source-state recipe is generated.'
                registration_only.append(symbol['id'])
        elif (symbol.get('reason') == 'registered-owned-array-query'
              and symbol['canonicalName'] == 'FGameplayEffectCustomExecutionOutput::GetOutputModifiers'):
            includes.update({'GameplayEffectExecutionCalculation.h', 'GameplayEffectTypes.h'})
            native_modules.add('GameplayAbilities')
            create, check, clear = 'Create_' + token, 'Check_' + token, 'Clear_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                '    static FGameplayEffectCustomExecutionOutput ' + create + '() {',
                '        FGameplayEffectCustomExecutionOutput Value;',
                '        Value.AddOutputModifier(FGameplayModifierEvaluatedData(FGameplayAttribute(), EGameplayModOp::Additive, 17.0f));',
                '        Value.AddOutputModifier(FGameplayModifierEvaluatedData(FGameplayAttribute(), EGameplayModOp::Multiplicitive, 29.0f));',
                '        return Value;', '    }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static bool ' + check + '(const FGameplayEffectCustomExecutionOutput& Value, const TArray<FGameplayModifierEvaluatedData>& Saved, bool Cleared) {',
                '        const auto& Native = Value.GetOutputModifiers();',
                '        return Saved.Num() == 2 && Saved[0].Magnitude == 17.0f && Saved[1].Magnitude == 29.0f',
                '            && Saved[0].ModifierOp == EGameplayModOp::Additive && Saved[1].ModifierOp == EGameplayModOp::Multiplicitive',
                '            && (Cleared ? Native.IsEmpty() : Native.Num() == 2 && Native[0].Magnitude == Saved[0].Magnitude && Native[1].Magnitude == Saved[1].Magnitude);', '    }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static void ' + clear + '(FGameplayEffectCustomExecutionOutput& Value) { Value.GetOutputModifiersRef().Empty(); }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                '    FGameplayEffectCustomExecutionOutput Value = UAutoBindCoverageOracle::' + create + '();',
                '    TArray<FGameplayModifierEvaluatedData> Saved = Value.GetOutputModifiers();',
                '    TArray<FGameplayModifierEvaluatedData> Copy = Saved;',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Value, Saved, false));',
                '    Copy.Empty();', '    T.AssertEquals(Copy.Num(), 0);',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Value, Saved, false));',
                '    UAutoBindCoverageOracle::' + clear + '(Value);',
                '    T.ForceGarbageCollectionNow();', '    T.ForceGarbageCollectionNow();',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Value, Saved, true));', '}']
            case['behavior'] = 'generated-owned-native-value-array-copy-independent-two-gc'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'registered-owned-array-query'
              and symbol['canonicalName'] == 'UAbilitySystemComponent::GetSpawnedAttributes'):
            includes.update({'AbilitySystemComponent.h', 'AttributeSet.h'})
            native_modules.add('GameplayAbilities')
            create, check, clear = 'Create_' + token, 'Check_' + token, 'Clear_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                '    static UAbilitySystemComponent* ' + create + '(AActor* Outer) {',
                '        auto* Value = NewObject<UAbilitySystemComponent>(Outer);',
                '        Value->AddSpawnedAttribute(NewObject<UAttributeSet>(Value, TEXT("AutoBindAttributeA")));',
                '        Value->AddSpawnedAttribute(NewObject<UAttributeSet>(Value, TEXT("AutoBindAttributeB")));',
                '        return Value;', '    }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static bool ' + check + '(const UAbilitySystemComponent* Value, const TArray<UAttributeSet*>& Saved, bool Cleared) {',
                '        if (!Value || Saved.Num() != 2 || !IsValid(Saved[0]) || !IsValid(Saved[1]) || Saved[0] == Saved[1]) return false;',
                '        if (Saved[0]->GetFName() != TEXT("AutoBindAttributeA") || Saved[1]->GetFName() != TEXT("AutoBindAttributeB")) return false;',
                '        const auto& Native = Value->GetSpawnedAttributes();',
                '        return Cleared ? Native.IsEmpty() : Native.Num() == 2 && Native[0] == Saved[0] && Native[1] == Saved[1];', '    }',
                '    UFUNCTION(meta=(ScriptCallable))',
                '    static void ' + clear + '(UAbilitySystemComponent* Value) { Value->SetSpawnedAttributes(TArray<UAttributeSet*>()); }']
            holder = 'AAutoBindOwnedArrayHolder_' + token
            as_tests += ['class ' + holder + ' : AActor {',
                '    UPROPERTY() UAbilitySystemComponent Value;',
                '    UPROPERTY() TArray<UAttributeSet> Saved;',
                '    UPROPERTY() TArray<UAttributeSet> Copy;', '}',
                'void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                '    ' + holder + ' Holder = SpawnActor(' + holder + ');',
                '    Holder.Value = UAutoBindCoverageOracle::' + create + '(Holder);',
                '    Holder.Saved = Holder.Value.GetSpawnedAttributes();',
                '    Holder.Copy = Holder.Saved;',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Saved, false));',
                '    Holder.Copy.Empty();',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Saved, false));',
                '    UAutoBindCoverageOracle::' + clear + '(Holder.Value);',
                '    T.ForceGarbageCollectionNow();', '    T.ForceGarbageCollectionNow();',
                '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Holder.Value, Holder.Saved, true));', '}']
            case['behavior'] = 'generated-owned-native-object-array-reference-schema-two-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-action-instance-object-array-copy':
            element = mc.ACTION_INSTANCE_ARRAY_GETTERS[name]
            field = 'Triggers' if name == 'GetTriggers' else 'Modifiers'
            concrete = ('UInputTriggerDown', 'UInputTriggerPressed') if name == 'GetTriggers' else ('UInputModifierNegate', 'UInputModifierSwizzleAxis')
            includes.update({'InputAction.h', 'InputTriggers.h', 'InputModifiers.h'})
            native_modules.add('EnhancedInput')
            create, check = 'CreateInstance_' + token, 'CheckSnapshot_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FInputActionInstance ' + create + '() {',
                        '        auto* Action = NewObject<UInputAction>();',
                        '        Action->' + field + '.Add(NewObject<' + concrete[0] + '>(Action));',
                        '        Action->' + field + '.Add(NewObject<' + concrete[1] + '>(Action));',
                        '        return FInputActionInstance(Action);', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(const FInputActionInstance& Instance, const TArray<' + element + '*>& Snapshot, bool Cleared) {',
                        '        const auto& Native = Instance.' + name + '();',
                        '        if (Native.Num() != 2 || !Native[0] || !Native[1] || Native[0] == Native[1]) return false;',
                        '        if (Cleared) return Snapshot.IsEmpty();',
                        '        return Snapshot.Num() == 2 && Snapshot[0] == Native[0].Get() && Snapshot[1] == Native[1].Get()',
                        '            && Snapshot[0]->IsA<' + concrete[0] + '>() && Snapshot[1]->IsA<' + concrete[1] + '>();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FInputActionInstance Instance = UAutoBindCoverageOracle::' + create + '();',
                         '    TArray<' + element + '> Snapshot = Instance.' + name + '();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Instance, Snapshot, false));',
                         '    Snapshot.Empty();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Instance, Snapshot, true));',
                         '    TArray<' + element + '> Again = Instance.' + name + '();',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Instance, Again, false));', '}']
            case['behavior'] = 'generated-action-instance-shallow-object-array-snapshot'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-enhancedinput-mapping-array-copy':
            includes.update({'InputMappingContext.h', 'InputAction.h', 'InputCoreTypes.h'})
            native_modules.update({'EnhancedInput', 'InputCore'})
            create, check, clear = 'CreateContext_' + token, 'CheckCopy_' + token, 'ClearContext_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static UInputMappingContext* ' + create + '() {',
                        '        auto* Context = NewObject<UInputMappingContext>();',
                        '        Context->MapKey(NewObject<UInputAction>(Context), EKeys::A);',
                        '        Context->MapKey(NewObject<UInputAction>(Context), EKeys::B);',
                        '        return Context;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(UInputMappingContext* Context, const TArray<FEnhancedActionKeyMapping>& Snapshot, bool Cleared) {',
                        '        if (!Context || Snapshot.Num() != 2 || Snapshot[0].Key != EKeys::C || Snapshot[1].Key != EKeys::B',
                        '            || !Snapshot[0].Action || !Snapshot[1].Action || Snapshot[0].Action == Snapshot[1].Action) return false;',
                        '        const auto& OwnerMappings = Context->GetMappings();',
                        '        return Cleared ? OwnerMappings.IsEmpty() : OwnerMappings.Num() == 2',
                        '            && OwnerMappings[0].Key == EKeys::A && OwnerMappings[1].Key == EKeys::B',
                        '            && Snapshot[0].Action == OwnerMappings[0].Action && Snapshot[1].Action == OwnerMappings[1].Action;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static void ' + clear + '(UInputMappingContext* Context) { Context->UnmapAll(); }']
            call = 'FString("AutoBindMissingProfile")' if symbol['parameters'] else ''
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    UInputMappingContext Context = UAutoBindCoverageOracle::' + create + '();',
                         '    TArray<FEnhancedActionKeyMapping> Snapshot = Context.' + name + '(' + call + ');',
                         '    T.AssertEquals(Snapshot.Num(), 2);',
                         '    Snapshot[0].Key = FKey(FName("C"));',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Context, Snapshot, false));',
                         '    UAutoBindCoverageOracle::' + clear + '(Context);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(Context, Snapshot, true));', '}']
            case['behavior'] = 'generated-enhancedinput-owned-array-snapshot'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-slate-icon-detached-copy':
            includes.add('Textures/SlateIcon.h')
            native_modules.add('SlateCore')
            oracle = 'Oracle_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + oracle + '(FName Actual, FName Copied, FName Assigned, FName Temporary, bool DefaultEmpty) {',
                        '        const FSlateIcon Native(FName(TEXT("AutoBindSet")), FName(TEXT("AutoBindStyle")), FName(TEXT("AutoBindSmall")));',
                        '        const FName Expected = Native.' + name + '();',
                        '        return DefaultEmpty && Actual == Expected && Copied == Expected',
                        '            && Assigned == Expected && Temporary == Expected;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FSlateIcon Empty;',
                         '    bool DefaultEmpty = Empty.' + name + '() == FName();',
                         '    FSlateIcon Receiver(FName("AutoBindSet"), FName("AutoBindStyle"), FName("AutoBindSmall"));',
                         '    FSlateIcon Copied(Receiver);', '    FSlateIcon Assigned;', '    Assigned = Receiver;',
                         '    FName Actual = Receiver.' + name + '();', '    FName Temporary;', '    {',
                         '        FSlateIcon TemporaryReceiver(FName("AutoBindSet"), FName("AutoBindStyle"), FName("AutoBindSmall"));',
                         '        Temporary = TemporaryReceiver.' + name + '();', '    }',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + oracle + '(Actual, Copied.' + name
                         + '(), Assigned.' + name + '(), Temporary, DefaultEmpty));', '}']
            case['behavior'] = 'generated-slate-icon-owned-name-copy'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-mapping-value-detached-copy':
            result = mc.MAPPING_VALUE_COPY_GETTERS[symbol['canonicalName']][0]
            includes.update({'UserSettings/EnhancedInputUserSettings.h', 'EnhancedActionKeyMapping.h',
                             'InputAction.h', 'PlayerMappableKeySettings.h', 'UObject/UnrealType.h',
                             'GameFramework/InputSettings.h', 'InputCoreTypes.h'})
            native_modules.update({'EnhancedInput', 'Engine', 'InputCore'})
            create, oracle, mutate, change = ('CreateMapping_' + token, 'Oracle_' + token,
                                               'MutateCopy_' + token, 'ChangeSource_' + token)
            if result == 'FText':
                field = 'DisplayName' if name == 'GetDisplayName' else 'DisplayCategory'
                seed = 'AutoBind ' + field
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static FEnhancedActionKeyMapping ' + create + '() {',
                            '        auto* Action = NewObject<UInputAction>();',
                            '        auto* Settings = NewObject<UPlayerMappableKeySettings>(Action);',
                            '        Settings->DisplayName = FText::FromString(TEXT("AutoBind DisplayName"));',
                            '        Settings->DisplayCategory = FText::FromString(TEXT("AutoBind DisplayCategory"));',
                            '        auto* Property = FindFProperty<FObjectProperty>(UInputAction::StaticClass(), TEXT("PlayerMappableKeySettings"));',
                            '        check(Property); Property->SetObjectPropertyValue_InContainer(Action, Settings);',
                            '        return FEnhancedActionKeyMapping(Action, EKeys::A);', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static FText ' + mutate + '(FText Value) { Value = FText::FromString(TEXT("Copy changed")); return Value; }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static void ' + change + '(const FEnhancedActionKeyMapping& Receiver) {',
                            '        Receiver.GetPlayerMappableKeySettings()->' + field + ' = FText::FromString(TEXT("Source changed"));', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + oracle + '(const FEnhancedActionKeyMapping& Receiver, const FText& Original, const FText& Changed, const FText& After, const FText& Temporary) {',
                            '        return Original.ToString() == TEXT("' + seed + '") && Temporary.EqualTo(Original)',
                            '            && Changed.ToString() == TEXT("Copy changed") && After.EqualTo(Original)',
                            '            && Receiver.' + name + '().ToString() == TEXT("Source changed");', '    }']
            else:
                oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                            '    static FPlayerKeyMapping ' + create + '() {',
                            '        FPlayerKeyMapping Value(FEnhancedActionKeyMapping(nullptr, EKeys::A));',
                            '        FHardwareDeviceIdentifier Device;',
                            '        Device.InputClassName = FName(TEXT("AutoBindInput"));',
                            '        Device.HardwareDeviceIdentifier = FName(TEXT("AutoBindDevice"));',
                            '        Device.PrimaryDeviceType = EHardwareDevicePrimaryType::Gamepad;',
                            '        Device.SupportedFeaturesMask = 37;',
                            '        Value.SetHardwareDeviceId(Device); return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static FHardwareDeviceIdentifier ' + mutate + '(FHardwareDeviceIdentifier Value) {',
                            '        Value.HardwareDeviceIdentifier = FName(TEXT("CopyChanged")); return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static void ' + change + '(FPlayerKeyMapping& Receiver) { Receiver.SetHardwareDeviceId(FHardwareDeviceIdentifier()); }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + oracle + '(const FPlayerKeyMapping& Receiver, const FHardwareDeviceIdentifier& Original, const FHardwareDeviceIdentifier& Changed, const FHardwareDeviceIdentifier& After, const FHardwareDeviceIdentifier& Temporary) {',
                            '        return Original.InputClassName == FName(TEXT("AutoBindInput"))',
                            '            && Original.HardwareDeviceIdentifier == FName(TEXT("AutoBindDevice"))',
                            '            && Original.PrimaryDeviceType == EHardwareDevicePrimaryType::Gamepad && Original.SupportedFeaturesMask == 37',
                            '            && After == Original && Temporary == Original',
                            '            && Changed.InputClassName == Original.InputClassName && Changed.HardwareDeviceIdentifier == FName(TEXT("CopyChanged"))',
                            '            && Changed.PrimaryDeviceType == Original.PrimaryDeviceType && Changed.SupportedFeaturesMask == Original.SupportedFeaturesMask',
                            '            && Receiver.GetHardwareDeviceId() == FHardwareDeviceIdentifier();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + owner + ' Receiver = UAutoBindCoverageOracle::' + create + '();',
                         '    ' + result + ' Actual = Receiver.' + name + '();',
                         '    ' + result + ' Original = Actual;',
                         '    Actual = UAutoBindCoverageOracle::' + mutate + '(Actual);',
                         '    ' + result + ' After = Receiver.' + name + '();',
                         '    ' + result + ' Temporary;', '    {',
                         '        ' + owner + ' Local = UAutoBindCoverageOracle::' + create + '();',
                         '        Temporary = Local.' + name + '();', '    }',
                         '    UAutoBindCoverageOracle::' + change + '(Receiver);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + oracle + '(Receiver, Original, Actual, After, Temporary));', '}']
            case['behavior'] = 'generated-mapping-value-detached-copy'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-player-mapping-detached-copy':
            if mc.PLAYER_MAPPING_GETTERS[name] == 'FText':
                case['behavior'] = 'registration-only-player-mapping-text'
                case['behaviorReason'] = 'No public owned settings initializer for nonempty text; no behavior credit.'
                registration_only.append(symbol['id'])
                continue
            includes.update({'UserSettings/EnhancedInputUserSettings.h', 'EnhancedActionKeyMapping.h', 'InputCoreTypes.h'})
            native_modules.update({'EnhancedInput', 'InputCore'})
            create, oracle, mutate = 'CreateMapping_' + token, 'Oracle_' + token, 'MutateCopy_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))', '    static FPlayerKeyMapping ' + create + '() {',
                        '        FEnhancedActionKeyMapping Original(nullptr, EKeys::A);',
                        '        FPlayerKeyMapping Value(Original);', '        Value.SetCurrentKey(EKeys::B);',
                        '        return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static FKey ' + mutate + '(FKey Value) { Value = EKeys::C; return Value; }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + oracle + '(FPlayerKeyMapping Receiver, FKey Actual, FKey Changed, FKey After, FKey Temporary) {',
                        '        const FKey Expected = Receiver.' + name + '();',
                        '        return Expected == EKeys::' + ('B' if name == 'GetCurrentKey' else 'A'),
                        '            && Actual == Expected && Changed == EKeys::C && After == Expected && Temporary == Expected;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FPlayerKeyMapping Receiver = UAutoBindCoverageOracle::' + create + '();',
                         '    FKey Actual = Receiver.' + name + '();', '    FKey Original = Actual;',
                         '    Actual = UAutoBindCoverageOracle::' + mutate + '(Actual);',
                         '    FKey After = Receiver.' + name + '();',
                         '    FKey Temporary;', '    {',
                         '        FPlayerKeyMapping TemporaryReceiver = UAutoBindCoverageOracle::' + create + '();',
                         '        Temporary = TemporaryReceiver.' + name + '();', '    }',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + oracle + '(Receiver, Original, Actual, After, Temporary));', '}']
            case['behavior'] = 'generated-player-mapping-key-detached-copy'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-constraint-target-detached-copy':
            result = mc.CONSTRAINT_TARGET_GETTERS[name][0]
            includes.add('PhysicsEngine/ConstraintInstance.h')
            native_modules.add('Engine')
            create, oracle, mutate = 'CreateConstraint_' + token, 'Oracle_' + token, 'MutateCopy_' + token
            delta = result + '(100, 200, 300)'
            oracles += ['    UFUNCTION(meta=(ScriptCallable))', '    static FConstraintInstance ' + create + '() {',
                        '        FConstraintInstance Value;',
                        '        Value.ProfileInstance.LinearDrive.PositionTarget = FVector(1, 2, 3);',
                        '        Value.ProfileInstance.LinearDrive.VelocityTarget = FVector(4, 5, 6);',
                        '        Value.ProfileInstance.AngularDrive.OrientationTarget = FRotator(7, 8, 9);',
                        '        Value.ProfileInstance.AngularDrive.AngularVelocityTarget = FVector(10, 11, 12);',
                        '        return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + result + ' ' + mutate + '(' + result + ' Value) { return Value + ' + delta + '; }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + oracle + '(FConstraintInstance Receiver, ' + result + ' Actual, '
                        + result + ' Changed, ' + result + ' After, ' + result + ' Temporary, ' + result + ' Later) {',
                        '        const ' + result + ' Expected = Receiver.' + name + '();',
                        '        return Actual == Expected && Changed == Expected + ' + delta,
                        '            && After == Expected && Temporary == Expected && Later == Changed;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FConstraintInstance Receiver = UAutoBindCoverageOracle::' + create + '();',
                         '    ' + result + ' Actual = Receiver.' + name + '();',
                         '    ' + result + ' Original = Actual;',
                         '    Actual = UAutoBindCoverageOracle::' + mutate + '(Actual);',
                         '    ' + result + ' After = Receiver.' + name + '();']
            if symbol.get('constMethod'):
                as_tests += ['    ' + result + ' Temporary = UAutoBindCoverageOracle::' + create + '().' + name + '();']
            else:
                as_tests += ['    ' + result + ' Temporary;',
                             '    {',
                             '        FConstraintInstance TemporaryReceiver = UAutoBindCoverageOracle::' + create + '();',
                             '        Temporary = TemporaryReceiver.' + name + '();',
                             '    }']
            as_tests += ['    ' + result + ' Later = UAutoBindCoverageOracle::' + mutate + '(Temporary);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + oracle + '(Receiver, Original, Actual, After, Temporary, Later));', '}']
            case['behavior'] = 'generated-constraint-target-detached-copy'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-motion-vector-detached-copy':
            includes.add('Input/Events.h')
            native_modules.add('SlateCore')
            create = 'CreateMotion_' + token
            oracle = 'Oracle_' + token
            mutate = 'MutateCopy_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))', '    static FMotionEvent ' + create + '() {',
                        '        return FMotionEvent(uint32(0), FVector(1, 2, 3), FVector(4, 5, 6), FVector(7, 8, 9), FVector(10, 11, 12));', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))', '    static FVector ' + mutate + '(FVector Value) { return Value + FVector(100, 200, 300); }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + oracle + '(FMotionEvent Receiver, FVector Actual, FVector Changed, FVector After, FVector Temporary) {',
                        '        const FVector Expected = Receiver.' + name + '();',
                        '        return Actual == Expected && Changed == Expected + FVector(100, 200, 300)',
                        '            && After == Expected && Temporary == Expected;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FMotionEvent Receiver = UAutoBindCoverageOracle::' + create + '();',
                         '    FVector Actual = Receiver.' + name + '();',
                         '    FVector Original = Actual;',
                         '    Actual = UAutoBindCoverageOracle::' + mutate + '(Actual);',
                         '    FVector After = Receiver.' + name + '();',
                         '    FVector Temporary = UAutoBindCoverageOracle::' + create + '().' + name + '();',
                         '    FVector Later = UAutoBindCoverageOracle::' + mutate + '(Temporary);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + oracle + '(Receiver, Original, Actual, After, Temporary));',
                         '    T.AssertTrue(Later == Actual);', '}']
            case['behavior'] = 'generated-motion-vector-detached-copy'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-zero-argument-const-query'
              and symbol['canonicalName'] == 'FSkeletalMeshSourceModel::HasMeshDescription'):
            # SkeletalMeshSourceModel.h requires owner initialization before every
            # bulk-data accessor. SetNumSourceModels owns that unexported setup.
            includes.update({'Engine/SkeletalMesh.h', public_header_include(symbol['headerPath'])})
            native_modules.add('Engine')
            cpp = cpp.replace('#include "AngelscriptManager.h"',
                              '#include "AngelscriptBinds.h"\n#include "AngelscriptManager.h"', 1)
            create, function = 'Create_' + token, 'Oracle_' + token
            getter = 'AutoBindSkeletalSource_' + token
            oracles += ['    UFUNCTION(BlueprintPure)',
                        '    static USkeletalMesh* ' + create + '(bool Populated) {',
                        '        USkeletalMesh* Mesh = NewObject<USkeletalMesh>();',
                        '        Mesh->SetNumSourceModels(1);',
                        '        if (Populated) Mesh->GetSourceModel(0).CreateMeshDescription();',
                        '        return Mesh;', '    }',
                        '    UFUNCTION(BlueprintPure)',
                        '    static bool ' + function + '(bool Populated) {',
                        '        return ' + create + '(Populated)->GetSourceModel(0).HasMeshDescription();', '    }']
            cpp += '\nstatic const FAngelscriptBinds::FBind Bind_' + getter + '(\n'
            cpp += '    (int32)FAngelscriptBinds::EOrder::Late + 19998, [] {\n'
            cpp += '    FAngelscriptBinds::BindGlobalFunction("const FSkeletalMeshSourceModel& ' + getter + '(USkeletalMesh Mesh)",\n'
            cpp += '        +[](USkeletalMesh* Mesh) -> const FSkeletalMeshSourceModel& { return Mesh->GetSourceModel(0); });\n});\n'
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {']
            for populated in ('false', 'true'):
                variable = 'Populated' if populated == 'true' else 'Empty'
                actual = getter + '(' + variable + ').HasMeshDescription()'
                as_tests += ['    USkeletalMesh ' + variable + ' = UAutoBindCoverageOracle::' + create + '(' + populated + ');',
                             '    T.AssertTrue(' + actual + ' == ' + populated + ');',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(' + populated + ') == ' + actual + ');']
            as_tests += ['}']
            case['behavior'] = 'generated-initialized-skeletal-source-query'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-zero-argument-const-query'
              and owner == 'FPredictionKey'):
            includes.add('GameplayPrediction.h')
            native_modules.add('GameplayAbilities')
            create, check = 'CreatePredictionKey_' + token, 'CheckPredictionKey_' + token
            result = symbol['returnType'].get('sourceSpelling') or mc.base_type(symbol['returnType'])
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FPredictionKey ' + create + '(bool NonDefault) {',
                        '        FPredictionKey Value;',
                        '        if (NonDefault) { Value.Current = 17; Value.Base = 11; Value.bIsServerInitiated = true; }',
                        '        return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + check + '(bool NonDefault, ' + result + ' Actual) {',
                        '        return Actual == ' + create + '(NonDefault).' + name + '();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FPredictionKey Default;',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(false, Default.' + name + '()));',
                         '    FPredictionKey Value = UAutoBindCoverageOracle::' + create + '(true);',
                         '    FPredictionKey Copy = Value;',
                         '    ' + script_return_type(symbol, scope, runtime_types) + ' Result = Copy.' + name + '();',
                         '    Value = FPredictionKey();']
            for unused in range(2):
                as_tests += ['    T.ForceGarbageCollectionNow();',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(true, Copy.' + name + '()));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(true, Result));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + check + '(false, Value.' + name + '()));']
            as_tests += ['}']
            case['behavior'] = 'native-prediction-key-query-default-nondefault-copy-two-gc'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'known-value-zero-argument-const-query':
            result = mc.base_type(symbol['returnType'])
            owner_supported = (symbol.get('ownerDeclarationKind') == 'StructDecl'
                               and symbol.get('ownerReflectionKind') == 'USTRUCT'
                               and symbol.get('ownerDefaultConstructible'))
            comparator = registered_value_comparator(result, equality_types, report)
            result_supported = comparator is not None
            result_uht_supported = result in ORACLE_UHT_RESULTS
            construction_exception = VALUE_QUERY_CONSTRUCTION_EXCEPTIONS.get(owner)
            behavior_exception = (VALUE_QUERY_BEHAVIOR_EXCEPTIONS.get(symbol['canonicalName'])
                                 or VALUE_QUERY_OWNER_BEHAVIOR_EXCEPTIONS.get(owner))
            if behavior_exception:
                case['behavior'] = 'registration-only-native-state-recipe-unproven'
                case['behaviorReason'] = behavior_exception
                registration_only.append(symbol['id'])
            elif construction_exception:
                case['behavior'] = 'registration-only-owner-construction-link-unproven'
                case['behaviorReason'] = construction_exception
                registration_only.append(symbol['id'])
            elif not owner_supported:
                case['behavior'] = 'registration-only-owner-construction-unproven'
                case['behaviorReason'] = 'no reflected, public default-value construction recipe is established for this owner.'
                registration_only.append(symbol['id'])
            elif not result_supported:
                case['behavior'] = 'registration-only-result-equality-unproven'
                case['behaviorReason'] = 'the runtime type directory and IR provide no equality comparator for the return value.'
                registration_only.append(symbol['id'])
            elif not result_uht_supported:
                case['behavior'] = 'registration-only-result-transport-unproven'
                case['behaviorReason'] = 'the temporary oracle only transports Blueprint-supported scalar and text return values.'
                registration_only.append(symbol['id'])
            else:
                includes.add(public_header_include(symbol['headerPath']))
                if symbol.get('returnHeaderPath'):
                    includes.add(public_header_include(symbol['returnHeaderPath']))
                native_modules.add(symbol['declaringModule'])
                function = 'Oracle_' + token
                oracles += ['    UFUNCTION(BlueprintPure)', '    static ' + result + ' ' + function + '() {',
                            '        ' + owner + ' Value{};',
                            '        return Value.' + name + '();', '    }']
                expected_call = 'UAutoBindCoverageOracle::' + function + '()'
                actual_call = 'Value.' + name + '()'
                comparison = (expected_call + ' == ' + actual_call if comparator == 'opEquals'
                              else actual_call + '.' + comparator + '(' + expected_call + ')')
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + owner + ' Value;', '    T.AssertTrue(' + comparison + ');', '}']
                case['behavior'] = 'generated-default-value-const-query'
                behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-scalar-argument-const-query'
              and owner == 'FAnimSegment' and name in {'IsInRange', 'IsIncluded'}
              and symbol['headerPath'] == 'Engine/Source/Runtime/Engine/Classes/Animation/AnimCompositeBase.h'
              and expected['returnType'] == 'bool'
              and [p['type'] for p in expected['parameters']] == ['float32'] * (1 if name == 'IsInRange' else 2)):
            # A populated, independent receiver per native/AS call. BlueprintReadOnly
            # fields are seeded in native fixture code, not by widening AS access.
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            function = 'Oracle_' + token
            create = 'Create_' + token
            parameters = 'float Position' if name == 'IsInRange' else 'float Start, float End'
            arguments = 'Position' if name == 'IsInRange' else 'Start, End'
            oracles += ['    UFUNCTION(BlueprintPure)', '    static FAnimSegment ' + create + '() {',
                        '        FAnimSegment Value;', '        Value.StartPos = 2.0f;',
                        '        Value.AnimStartTime = 1.0f;', '        Value.AnimEndTime = 5.0f;',
                        '        Value.AnimPlayRate = -2.0f;', '        Value.LoopingCount = 3;',
                        '        return Value;', '    }', '    UFUNCTION(BlueprintPure)',
                        '    static bool ' + function + '(' + parameters + ') {',
                        '        const FAnimSegment Value = ' + create + '();',
                        '        return Value.' + name + '(' + arguments + ');', '    }']
            inputs = ([('1.5f', False), ('2.0f', True), ('5.0f', True), ('8.0f', True), ('8.5f', False)]
                      if name == 'IsInRange' else [('0.0f, 1.5f', False), ('1.0f, 2.0f', False),
                      ('2.0f, 2.5f', True), ('7.5f, 8.0f', True), ('8.0f, 9.0f', False), ('0.0f, 10.0f', True)])
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FAnimSegment Value = UAutoBindCoverageOracle::' + create + '();']
            for arguments, expected_result in inputs:
                as_tests += ['    T.AssertTrue(Value.' + name + '(' + arguments + ') == '
                             + ('true' if expected_result else 'false') + ');',
                             '    T.AssertTrue(Value.' + name + '(' + arguments + ') == UAutoBindCoverageOracle::'
                             + function + '(' + arguments + '));']
            as_tests += ['}']
            case['behavior'] = 'generated-populated-scalar-argument-const-query'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-zero-argument-mutation'
              and owner == 'FInputActionValue' and name == 'Reset'
              and symbol['headerPath'] == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/InputActionValue.h'
              and expected['returnType'] == 'void' and not expected['parameters']):
            # Seed private native value storage through its public constructor.
            # Each native/AS receiver owns its state; no AS property writes are added.
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            function = 'Oracle_' + token
            create = 'Create_' + token
            oracles += ['    UFUNCTION(BlueprintPure)',
                        '    static FInputActionValue ' + create + '() {',
                        '        return FInputActionValue(FVector(3.0, 4.0, 12.0));', '    }',
                        '    UFUNCTION(BlueprintPure)', '    static float ' + function + '() {',
                        '        FInputActionValue Value = ' + create + '();',
                        '        Value.Reset();', '        return Value.GetMagnitude();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FInputActionValue Value = UAutoBindCoverageOracle::' + create + '();',
                         '    FInputActionValue Other = UAutoBindCoverageOracle::' + create + '();',
                         '    T.AssertTrue(Value.GetMagnitude() == 13.0f);',
                         '    Value.Reset();',
                         '    T.AssertTrue(Value.GetMagnitude() == 0.0f);',
                         '    T.AssertTrue(Value.GetMagnitude() == UAutoBindCoverageOracle::' + function + '());',
                         '    T.AssertTrue(Other.GetMagnitude() == 13.0f);',
                         '    T.AssertTrue(Value.GetValueType() == Other.GetValueType());',
                         '    Value.Reset();',
                         '    T.AssertTrue(Value.GetMagnitude() == 0.0f);', '}']
            case['behavior'] = 'generated-populated-value-zero-argument-mutation'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-scalar-argument-mutation'
              and owner == 'FWalkableSlopeOverride' and name == 'SetWalkableSlopeAngle'
              and symbol['headerPath'] == 'Engine/Source/Runtime/Engine/Classes/Engine/EngineTypes.h'
              and expected['returnType'] == 'void'
              and expected['parameters'] == [{'type': 'float32', 'flags': 0}]):
            # Construct populated native state, then observe mutation and copy isolation.
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            function = 'Oracle_' + token
            create = 'Create_' + token
            oracles += ['    UFUNCTION(BlueprintPure)',
                        '    static FWalkableSlopeOverride ' + create + '() {',
                        '        return FWalkableSlopeOverride(WalkableSlope_Increase, 35.0f);', '    }',
                        '    UFUNCTION(BlueprintPure)', '    static float ' + function + '(float Angle) {',
                        '        FWalkableSlopeOverride Value = ' + create + '();',
                        '        Value.SetWalkableSlopeAngle(Angle);',
                        '        return Value.GetWalkableSlopeAngle();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FWalkableSlopeOverride Value = UAutoBindCoverageOracle::' + create + '();',
                         '    FWalkableSlopeOverride Other = Value;',
                         '    T.AssertTrue(Value.GetWalkableSlopeAngle() == 35.0f);']
            for argument, result in [('60.0f', '60.0f'), ('120.0f', '90.0f'), ('-20.0f', '0.0f')]:
                as_tests += ['    Value.SetWalkableSlopeAngle(' + argument + ');',
                             '    T.AssertTrue(Value.GetWalkableSlopeAngle() == ' + result + ');',
                             '    T.AssertTrue(Value.GetWalkableSlopeAngle() == UAutoBindCoverageOracle::'
                             + function + '(' + argument + '));']
            as_tests += ['    T.AssertTrue(Other.GetWalkableSlopeAngle() == 35.0f);',
                         '    T.AssertTrue(Value.GetWalkableSlopeBehavior() == Other.GetWalkableSlopeBehavior());', '}']
            case['behavior'] = 'generated-populated-value-scalar-argument-mutation'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-scalar-argument-mutable-result'
              and owner == 'FRootMotionMovementParams' and name == 'ConsumeRootMotion'
              and symbol['headerPath'] == 'Engine/Source/Runtime/Engine/Classes/Animation/AnimationAsset.h'
              and expected['returnType'] == owner
              and expected['parameters'] == [{'type': 'float32', 'flags': 0}]):
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            create = 'Create_' + token
            function = 'Oracle_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FRootMotionMovementParams ' + create + '() {',
                        '        FRootMotionMovementParams Seed;',
                        '        Seed.Set(FTransform(FQuat::Identity, FVector(8.0, 4.0, 2.0)));',
                        '        return Seed;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + function + '(FRootMotionMovementParams Seed, FRootMotionMovementParams Receiver, FRootMotionMovementParams Result) {',
                        '        FRootMotionMovementParams Native = ' + create + '();',
                        '        const FRootMotionMovementParams Expected = Native.ConsumeRootMotion(0.25f);',
                        '        return Seed.bHasRootMotion && Seed.BlendWeight == 1.0f',
                        '            && Seed.GetRootMotionTransform().GetTranslation().Equals(FVector(8.0, 4.0, 2.0))',
                        '            && Result.GetRootMotionTransform().GetTranslation().Equals(FVector(2.0, 1.0, 0.5))',
                        '            && Result.GetRootMotionTransform().IsRotationNormalized()',
                        '            && Result.bHasRootMotion == Expected.bHasRootMotion',
                        '            && Result.BlendWeight == Expected.BlendWeight',
                        '            && Result.GetRootMotionTransform().Equals(Expected.GetRootMotionTransform())',
                        '            && Receiver.bHasRootMotion == Native.bHasRootMotion',
                        '            && Receiver.BlendWeight == Native.BlendWeight',
                        '            && Receiver.GetRootMotionTransform().Equals(Native.GetRootMotionTransform());', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FRootMotionMovementParams Seed = UAutoBindCoverageOracle::' + create + '();',
                         '    FRootMotionMovementParams Value = Seed;',
                         '    FRootMotionMovementParams Result = Value.ConsumeRootMotion(0.25f);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value, Result));', '}']
            case['behavior'] = 'generated-populated-value-mutable-result'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-int-enum-argument-mutation'
              and owner == 'FConstraintInstance' and name == 'SetAngularSwing1Limit'
              and symbol['headerPath'] == 'Engine/Source/Runtime/Engine/Classes/PhysicsEngine/ConstraintInstance.h'
              and expected['returnType'] == 'void'
              and expected['parameters'] == [{'type': 'EAngularConstraintMotion', 'flags': 0},
                                             {'type': 'float32', 'flags': 0}]):
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            create = 'Create_' + token
            function = 'Oracle_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FConstraintInstance ' + create + '() {',
                        '        FConstraintInstance Seed;',
                        '        Seed.SetAngularSwing1Limit(ACM_Free, 12.0f);',
                        '        return Seed;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + function + '(FConstraintInstance Seed, FConstraintInstance Receiver) {',
                        '        FConstraintInstance Native = ' + create + '();',
                        '        Native.SetAngularSwing1Limit(ACM_Limited, 37.0f);',
                        '        return !Seed.IsValidConstraintInstance() && !Receiver.IsValidConstraintInstance()',
                        '            && Seed.GetAngularSwing1Motion() == ACM_Free && Seed.GetAngularSwing1Limit() == 12.0f',
                        '            && Receiver.GetAngularSwing1Motion() == ACM_Limited && Receiver.GetAngularSwing1Limit() == 37.0f',
                        '            && Receiver.GetAngularSwing1Motion() == Native.GetAngularSwing1Motion()',
                        '            && Receiver.GetAngularSwing1Limit() == Native.GetAngularSwing1Limit();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FConstraintInstance Seed = UAutoBindCoverageOracle::' + create + '();',
                         '    FConstraintInstance Value = Seed;',
                         '    Value.SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Limited, 37.0f);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value));', '}']
            case['behavior'] = 'generated-detached-value-int-enum-mutation'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-constraint-soft-limit-mutation':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            create, function = 'Create_' + token, 'Oracle_' + token
            field = {'SetSoftLinearLimitParams': 'LinearLimit', 'SetSoftSwingLimitParams': 'ConeLimit',
                     'SetSoftTwistLimitParams': 'TwistLimit'}[name]
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FConstraintInstance ' + create + '() {',
                        '        FConstraintInstance Value; Value.' + name + '(false, 11.0f, 13.0f, 0.25f, 17.0f); return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + function + '(FConstraintInstance Seed, FConstraintInstance Receiver, bool Enabled) {',
                        '        FConstraintInstance Native = ' + create + '();',
                        '        Native.' + name + '(Enabled, 23.0f, 29.0f, 0.75f, 31.0f);',
                        '        const auto& Original = Seed.ProfileInstance.' + field + ';',
                        '        const auto& Actual = Receiver.ProfileInstance.' + field + ';',
                        '        const auto& Expected = Native.ProfileInstance.' + field + ';',
                        '        return !Seed.IsValidConstraintInstance() && !Receiver.IsValidConstraintInstance()',
                        '            && !Original.bSoftConstraint && Original.Stiffness == 11.0f && Original.Damping == 13.0f',
                        '            && Original.Restitution == 0.25f && Original.ContactDistance == 17.0f',
                        '            && Actual.bSoftConstraint == Enabled && Actual.Stiffness == 23.0f && Actual.Damping == 29.0f',
                        '            && Actual.Restitution == 0.75f && Actual.ContactDistance == 31.0f',
                        '            && Actual.bSoftConstraint == Expected.bSoftConstraint && Actual.Stiffness == Expected.Stiffness',
                        '            && Actual.Damping == Expected.Damping && Actual.Restitution == Expected.Restitution',
                        '            && Actual.ContactDistance == Expected.ContactDistance;', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FConstraintInstance Seed = UAutoBindCoverageOracle::' + create + '();',
                         '    FConstraintInstance Value = Seed;',
                         '    Value.' + name + '(true, 23.0f, 29.0f, 0.75f, 31.0f);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value, true));',
                         '    Value.' + name + '(false, 23.0f, 29.0f, 0.75f, 31.0f);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value, false));', '}']
            case['behavior'] = 'generated-detached-constraint-soft-limit-mutation'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-constraint-two-scalar-mutation':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            create, function = 'Create_' + token, 'Oracle_' + token
            flag, threshold = {
                'SetLinearBreakable': ('IsLinearBreakable', 'GetLinearBreakThreshold'),
                'SetAngularBreakable': ('IsAngularBreakable', 'GetAngularBreakThreshold'),
                'SetAngularPlasticity': ('HasAngularPlasticity', 'GetAngularPlasticityThreshold')}[name]
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FConstraintInstance ' + create + '() {',
                        '        FConstraintInstance Value; Value.' + name + '(false, 12.0f); return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + function + '(FConstraintInstance Seed, FConstraintInstance Receiver, bool Enabled) {',
                        '        FConstraintInstance Native = ' + create + '();',
                        '        Native.' + name + '(Enabled, Enabled ? 37.0f : 23.0f);',
                        '        return !Seed.IsValidConstraintInstance() && !Receiver.IsValidConstraintInstance()',
                        '            && !Seed.' + flag + '() && Seed.' + threshold + '() == 12.0f',
                        '            && Receiver.' + flag + '() == Native.' + flag + '()',
                        '            && Receiver.' + threshold + '() == Native.' + threshold + '();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FConstraintInstance Seed = UAutoBindCoverageOracle::' + create + '();',
                         '    FConstraintInstance Value = Seed;',
                         '    Value.' + name + '(false, 23.0f);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value, false));',
                         '    Value.' + name + '(true, 37.0f);',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value, true));', '}']
            case['behavior'] = 'generated-detached-constraint-two-scalar-mutation'
            behavioral.append(symbol['id'])
        elif (symbol.get('reason') == 'known-value-fname-argument-method'
              and (owner, name) in {('FAnimCurveBase', 'SetName'), ('FAnimNode_DeadBlending', 'SetTag'),
                                    ('FAnimNode_Inertialization', 'SetTag'), ('FAnimNode_Root', 'SetName'),
                                    ('FAnimNode_Root', 'SetGroup'), ('FKAggregateGeom', 'GetElementIndexByName'),
                                    ('FSkeletalMeshSamplingInfo', 'IndexOfRegion')}):
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            create, function, input_name = 'Create_' + token, 'Oracle_' + token, 'Input_' + token
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static FName ' + input_name + '(bool bMissing = false) {',
                        '        return bMissing ? FName(TEXT("Missing")) : FName(TEXT("Changed"));', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + owner + ' ' + create + '() {',
                        '        ' + owner + ' Value;']
            if expected['returnType'] == 'void':
                getter = {'SetName': 'GetName', 'SetTag': 'GetTag', 'SetGroup': 'GetGroup'}[name]
                oracles += ['        Value.' + name + '(FName(TEXT("Seed")));', '        return Value;', '    }',
                            '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + function + '(' + owner + ' Seed, ' + owner + ' Receiver, FName Input) {',
                            '        ' + owner + ' Native = ' + create + '();',
                            '        Native.' + name + '(' + input_name + '());',
                            '        return Seed.' + getter + '() == FName(TEXT("Seed"))',
                            '            && Input == ' + input_name + '() && Receiver.' + getter + '() == Native.' + getter + '();', '    }']
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + owner + ' Seed = UAutoBindCoverageOracle::' + create + '();',
                             '    ' + owner + ' Value = Seed;',
                             '    FName Input = UAutoBindCoverageOracle::' + input_name + '(false);',
                             '    Value.' + name + '(Input);',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Value, Input));', '}']
            else:
                if owner == 'FKAggregateGeom':
                    setup = ['        FKSphereElem Sphere; Sphere.SetName(FName(TEXT("Seed"))); Value.SphereElems.Add(Sphere);',
                             '        FKBoxElem Box; Box.SetName(FName(TEXT("Changed"))); Value.BoxElems.Add(Box);']
                    unchanged = ('Receiver.SphereElems.Num() == 1 && Receiver.BoxElems.Num() == 1'
                                 ' && Receiver.SphereElems[0].GetName() == FName(TEXT("Seed"))'
                                 ' && Receiver.BoxElems[0].GetName() == FName(TEXT("Changed"))')
                else:
                    setup = ['        FSkeletalMeshSamplingRegion Region; Region.Name = FName(TEXT("Seed")); Value.Regions.Add(Region);',
                             '        Region.Name = FName(TEXT("Changed")); Value.Regions.Add(Region);']
                    unchanged = ('Receiver.Regions.Num() == 2 && Receiver.Regions[0].Name == FName(TEXT("Seed"))'
                                 ' && Receiver.Regions[1].Name == FName(TEXT("Changed"))')
                oracles += setup + ['        return Value;', '    }', '    UFUNCTION(meta=(ScriptCallable))',
                            '    static bool ' + function + '(' + owner + ' Receiver, FName Input, int32 Hit, int32 Miss) {',
                            '        const ' + owner + ' Native = ' + create + '();',
                            '        return Input == ' + input_name + '() && Hit == 1 && Miss == INDEX_NONE',
                            '            && Hit == Native.' + name + '(Input) && Miss == Native.' + name + '(' + input_name + '(true))',
                            '            && ' + unchanged + ';', '    }']
                as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                             '    ' + owner + ' Value = UAutoBindCoverageOracle::' + create + '();',
                             '    FName Input = UAutoBindCoverageOracle::' + input_name + '(false);',
                             '    int Hit = Value.' + name + '(Input);',
                             '    int Miss = Value.' + name + '(UAutoBindCoverageOracle::' + input_name + '(true));',
                             '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Value, Input, Hit, Miss));', '}']
            case['behavior'] = 'generated-native-fname-value-method'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-builtin-attribute-const-reference-mutation':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            create, function = 'Create_' + token, 'Oracle_' + token
            seed = {'FFloatAnimationAttribute': 'Amount', 'FIntegerAnimationAttribute': '(int32)Amount',
                    'FVectorAnimationAttribute': 'FVector(Amount, Amount * 2, Amount * 3)',
                    'FQuaternionAnimationAttribute': 'FQuat(FVector::UpVector, Amount * 0.05)',
                    'FTransformAnimationAttribute': 'FTransform(FQuat(FVector::UpVector, Amount * 0.05), FVector(Amount, Amount * 2, Amount * 3), FVector(1.0 + Amount * 0.1))'}[owner]
            equal = (lambda a, b: a + '.Value == ' + b + '.Value') if owner in {'FFloatAnimationAttribute', 'FIntegerAnimationAttribute'} else (lambda a, b: a + '.Value.Equals(' + b + '.Value)')
            tail = ', 0.25f' if name == 'Interpolate' else ''
            preparation = ([
                '        Native.MakeAdditive(Base); NativeTemporary.MakeAdditive(Base); NativeSelf.MakeAdditive(Base);'
            ] if name == 'Interpolate' else [])
            oracles += ['    UFUNCTION(meta=(ScriptCallable))',
                        '    static ' + owner + ' ' + create + '(float Amount) {',
                        '        ' + owner + ' Value; Value.Value = ' + seed + '; return Value;', '    }',
                        '    UFUNCTION(meta=(ScriptCallable))',
                        '    static bool ' + function + '(' + owner + ' Seed, ' + owner + ' Input, ' + owner + ' Receiver, ' + owner + ' Temporary, ' + owner + ' Self) {',
                        '        ' + owner + ' Native = ' + create + '(10.0f), Base = ' + create + '(4.0f);',
                        '        ' + owner + ' NativeTemporary = Native, NativeSelf = Native;',
                        *preparation,
                        '        Native.' + name + '(Base' + tail + ');',
                        '        NativeTemporary.' + name + '(' + create + '(4.0f)' + tail + ');',
                        '        NativeSelf.' + name + '(NativeSelf' + tail + ');',
                        '        return ' + equal('Seed', create + '(10.0f)') + ' && ' + equal('Input', 'Base'),
                        '            && ' + equal('Receiver', 'Native') + ' && ' + equal('Temporary', 'NativeTemporary'),
                        '            && ' + equal('Self', 'NativeSelf') + ';', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + owner + ' Seed = UAutoBindCoverageOracle::' + create + '(10.0f);',
                         '    ' + owner + ' Input = UAutoBindCoverageOracle::' + create + '(4.0f);',
                         '    ' + owner + ' Value = Seed, Temporary = Seed, Self = Seed;',
                         *(['    Value.MakeAdditive(Input); Temporary.MakeAdditive(Input); Self.MakeAdditive(Input);']
                           if name == 'Interpolate' else []),
                         '    Value.' + name + '(Input' + tail + ');',
                         '    Temporary.' + name + '(UAutoBindCoverageOracle::' + create + '(4.0f)' + tail + ');',
                         '    Self.' + name + '(Self' + tail + ');',
                         '    T.AssertTrue(UAutoBindCoverageOracle::' + function + '(Seed, Input, Value, Temporary, Self));', '}']
            case['behavior'] = 'generated-native-builtin-attribute-borrow-mutation'
            behavioral.append(symbol['id'])
        elif symbol.get('reason') == 'audited-native-math-const-reference-query':
            includes.add(public_header_include(symbol['headerPath']))
            native_modules.add(symbol['declaringModule'])
            function = 'Oracle_' + token
            result = symbol['returnType']['canonicalName']
            oracles += ['    UFUNCTION(BlueprintPure)',
                        '    static ' + result + ' ' + function + '(const FVector& Scale) {',
                        '        ' + owner + ' Value;',
                        '        return Value.' + name + '(Scale);', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    ' + owner + ' Value;',
                         '    FVector Scale(-2.0, 3.0, 0.5);']
            if symbol['canonicalName'] == 'FKBoxElem::GetScaledVolume':
                as_tests.append('    T.AssertTrue(Value.GetScaledVolume(Scale) == 3.0);')
            temporary = ('FVector(0.0, 3.0, 0.5)' if symbol['canonicalName'] == 'FKBoxElem::GetScaledVolume'
                         else 'FVector(0.0, 0.0, 0.0)')
            as_tests += ['    T.AssertTrue(Value.' + name + '(Scale) == UAutoBindCoverageOracle::' + function + '(Scale));',
                         '    T.AssertTrue(Value.' + name + '(' + temporary + ') == UAutoBindCoverageOracle::'
                         + function + '(' + temporary + '));', '}']
            case['behavior'] = 'generated-native-math-const-reference-query'
            behavioral.append(symbol['id'])
        elif (symbol['canonicalName'] == 'UCanvas::GetReporterGraph'
                and expected['returnType'] == 'TWeakObjectPtr<UReporterGraph>'
                and not expected['parameters']):
            includes.add('Engine/Canvas.h')
            native_modules.add(symbol['declaringModule'])
            create_owner = 'CreateCanvas_' + token
            function = 'Oracle_' + token
            oracles += ['    UFUNCTION(BlueprintPure)', '    static UCanvas* ' + create_owner + '() { return NewObject<UCanvas>(); }',
                        '    UFUNCTION(BlueprintPure)', '    static bool ' + function + '(UCanvas* Value) {',
                        '        return Value && Value->GetReporterGraph().IsValid();', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    UCanvas Value = UAutoBindCoverageOracle::' + create_owner + '();',
                         '    TWeakObjectPtr<UReporterGraph> Actual = Value.GetReporterGraph();',
                         '    T.AssertTrue(Actual.IsValid() == UAutoBindCoverageOracle::' + function + '(Value));', '}']
            case['behavior'] = 'generated-native-weak-object-pointer-return'
            behavioral.append(symbol['id'])
        elif (symbol['canonicalName'] == 'FGameplayTagContainer::IsValidIndex'
                and expected['returnType'] == 'bool' and expected['parameters'] == [{'type': 'int', 'flags': 0}]):
            includes.add('GameplayTagContainer.h')
            native_modules.add(symbol['declaringModule'])
            function = 'Oracle_' + token
            oracles += ['    UFUNCTION(BlueprintPure)', '    static bool ' + function + '(int32 Index) {',
                        '        FGameplayTagContainer Value;', '        return Value.IsValidIndex(Index);', '    }']
            as_tests += ['void Test_AutoBindGenerated_' + token + '(FUnitTest& T) {',
                         '    FGameplayTagContainer Value;',
                         '    T.AssertEquals(UAutoBindCoverageOracle::' + function + '(-1), Value.IsValidIndex(-1));',
                         '    T.AssertEquals(UAutoBindCoverageOracle::' + function + '(0), Value.IsValidIndex(0));', '}']
            case['behavior'] = 'generated-value-receiver'
            behavioral.append(symbol['id'])
        else:
            case['behavior'] = 'registration-only-side-effect-or-shape-unproven'
            case['behaviorReason'] = 'the signature alone does not prove safe state construction and reset for a native call.'
            registration_only.append(symbol['id'])
    if any('mutableNegativeValidation' in case for case in cases):
        as_tests = ['class AAutoBindConstObjectHolder : AActor {',
                    '    UPROPERTY()', '    const UInputAction Action;', '}'] + as_tests
    has_gas_owned_query_tags = any(
        s.get('reason') == 'registered-gas-object-value-scalar-query'
        and s['canonicalName'] in {'UAbilitySystemComponent::GetTagCount', 'UAbilitySystemComponent::MatchesGameplayTagQuery',
                                  'UAbilitySystemComponent::GetActiveEffectsEndTime'}
        for s in report['symbols'])
    has_gas_float_arrays = any(s.get('reason') == 'audited-gas-active-effect-float-array-query' for s in report['symbols'])
    has_gas_owned_query_tags = has_gas_owned_query_tags or has_gas_float_arrays or any(s.get('reason') == 'audited-gas-endtime-duration-output-query' for s in report['symbols'])
    has_query_factory_tags = any(s.get('reason') in {'audited-gas-owned-query-factory', 'registered-owned-value-const-bool-query'} for s in report['symbols'])
    if has_gas_owned_query_tags or has_gas_float_arrays or has_query_factory_tags:
        native_modules.add('GameplayTags')
        includes.add('NativeGameplayTags.h')
    if has_gas_owned_query_tags:
        cpp += '\nUE_DEFINE_GAMEPLAY_TAG(TAG_AutoBindGasOwnedQueryPresent, "AutoBind.OwnedQuery.Present");\n'
        cpp += 'UE_DEFINE_GAMEPLAY_TAG(TAG_AutoBindGasOwnedQueryMissing, "AutoBind.OwnedQuery.Missing");\n'
    if has_gas_float_arrays:
        cpp += '\nUE_DEFINE_GAMEPLAY_TAG(TAG_AutoBindGasArraySecond, "AutoBind.OwnedQuery.Second");\n'
    if has_query_factory_tags:
        for suffix in ('A', 'B', 'Missing'):
            cpp += '\nUE_DEFINE_GAMEPLAY_TAG(TAG_AutoBindQueryFactory' + suffix + ', "AutoBind.QueryFactory.' + suffix + '");\n'
    (output / 'AutoBindGeneratedRegistration.cpp').write_text(cpp, encoding='utf-8')
    header = ['#pragma once', '#include "CoreMinimal.h"', '#include "Kismet/BlueprintFunctionLibrary.h"']
    header += ['#include "' + h + '"' for h in sorted(includes)]
    has_virtual_calls = any(s.get('reason') == 'registered-object-native-virtual-call' and s.get('canonicalName') in {'UAbilitySystemComponent::AbilityLocalInputPressed', 'UAbilitySystemComponent::GetGameplayTaskAvatar'} for s in report['symbols'])
    header += ['#include "AutoBindCoverageOracle.generated.h"']
    if has_virtual_calls:
        header += ['UCLASS()', 'class UAutoBindVirtualTaskFixture : public UGameplayTask {', '    GENERATED_BODY()', '};',
                   'UCLASS()', 'class UAutoBindNativeVirtualCallFixture : public UAbilitySystemComponent {',
                   '    GENERATED_BODY()', 'public:', '    int32 PressedCalls = 0;', '    int32 LastInput = 0;',
                   '    UPROPERTY() TObjectPtr<AActor> NativeResult;', '    mutable int32 AvatarCalls = 0;',
                   '    mutable const UGameplayTask* LastTask = nullptr;',
                   '    virtual void AbilityLocalInputPressed(int32 InputID) override { ++PressedCalls; LastInput = InputID; }',
                   '    virtual AActor* GetGameplayTaskAvatar(const UGameplayTask* Task) const override { ++AvatarCalls; LastTask = Task; return NativeResult.Get(); }', '};']
    if has_gas_owned_query_tags:
        header += ['UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_AutoBindGasOwnedQueryPresent);',
                   'UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_AutoBindGasOwnedQueryMissing);', '']
    if any(s.get('reason') == 'registered-gas-object-scalar-query'
           and s.get('canonicalName') in {'UAbilitySystemComponent::CanPredict', 'UAbilitySystemComponent::GetAbilityLastActivatedTime'}
           for s in report['symbols']):
        header += ['UCLASS()', 'class UAutoBindGasScalarFixture : public UAbilitySystemComponent {',
                   '    GENERATED_BODY()', 'public:',
                   '    void SeedActivationTime(float Value) { AbilityLastActivatedTime = Value; }', '};']
    if any(s.get('reason') == 'registered-gas-object-int-bool-query'
           and s.get('owner') == 'UAbilitySystemComponent' for s in report['symbols']):
        header += ['UCLASS()', 'class UAutoBindGasInputFixture : public UAbilitySystemComponent {',
                   '    GENERATED_BODY()', 'public:', '    UFUNCTION() void OnInput() {}', '};']
    if has_gas_float_arrays:
        header += ['UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_AutoBindGasArraySecond);']
    if has_query_factory_tags:
        header += ['UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_AutoBindQueryFactory' + suffix + ');' for suffix in ('A', 'B', 'Missing')]
    if any(s.get('reason') == 'registered-object-native-virtual-bool-query'
           and s.get('canonicalName') == 'UAbilitySystemComponent::ShouldDoServerAbilityRPCBatch'
           for s in report['symbols']):
        header += ['UCLASS()', 'class UAutoBindNativeVirtualBoolFixture : public UAbilitySystemComponent {',
                   '    GENERATED_BODY()', 'public:', '    bool Result = false;', '    mutable int32 Calls = 0;',
                   '    virtual bool ShouldDoServerAbilityRPCBatch() const override { ++Calls; return Result; }', '};']
    header += ['UCLASS()', 'class UAutoBindCoverageOracle : public UBlueprintFunctionLibrary {', '    GENERATED_BODY()', 'public:']
    header += oracles + ['};']
    (output / 'AutoBindCoverageOracle.h').write_text('\n'.join(header) + '\n', encoding='utf-8')
    validate_behavior_dependencies('\n'.join(as_tests), report, '\n'.join(oracles))
    (output / 'Test_AutoBindGenerated.as').write_text('\n'.join(as_tests) + '\n', encoding='utf-8')
    weak_object_decisions = []
    weak_object_counts = {}
    for symbol in report['symbols']:
        if symbol.get('kind') not in {'function', 'method'}:
            continue
        types = [symbol.get('returnType', {})] + [p.get('type', {}) for p in symbol.get('parameters', [])]
        weak_types = [value.get('sourceSpelling') or value.get('canonicalName', '') for value in types
                      if 'TWeakObjectPtr<' in (value.get('sourceSpelling') or value.get('canonicalName', ''))]
        if not weak_types:
            continue
        disposition = symbol.get('disposition', 'curated')
        status = {'direct': 'callable', 'reflected': 'already-reflected', 'excluded': 'excluded'}.get(disposition, 'rejected')
        weak_object_counts[status] = weak_object_counts.get(status, 0) + 1
        decision = {'id': symbol.get('id', mc.identity(symbol)), 'module': symbol.get('declaringModule', ''),
                    'signature': symbol['canonicalName'], 'typeShapes': weak_types,
                    'status': status, 'reason': symbol.get('reason', '')}
        if disposition == 'direct':
            decision['emitter'] = 'emit-direct:Runtime TWeakObjectPtr<T>'
        weak_object_decisions.append(decision)
    native_modules.update(report.get('projectDependencyClosure', {}).get('Editor', []))
    cpp_include_dependencies = generated_cpp_include_dependencies([cpp, '\n'.join(header)])
    native_modules.update(fact['module'] for fact in cpp_include_dependencies)
    mc.write(output / 'test-plan.json', {'schemaVersion': 1, 'sourceComplete': report['complete'],
        **({'moduleCompleteness': report['moduleCompleteness']} if 'moduleCompleteness' in report else {}),
        'registrationCount': len(cases), 'behaviorCount': len(behavioral),
        'registrationExclusionCount': sum('registrationExclusion' in case for case in cases),
        'conditionalRegistrationCount': sum('conditional' in case for case in cases),
        'registrationOnlyCount': len(registration_only), 'rejectedCount': len(rejected),
        'rejected': rejected, 'cases': cases,
        'notEmitted': ledger.get('notEmitted', []) if ledger else [],
        'signatureFamilyDecisions': {'family': 'TWeakObjectPtr',
            'runtimeBlock': 'AngelscriptRuntime/Source/AngelscriptCode/Private/Binds/Bind_BlueprintType.cpp:Bind_TWeakObjectPtr_Declaration',
            'counts': weak_object_counts, 'signatures': weak_object_decisions},
        'nativeModules': sorted(native_modules), 'bindingModules': sorted(binding_modules),
        'cppIncludeDependencies': cpp_include_dependencies,
        'status': 'generated-not-compiled-or-executed'})
    mc.write(output / 'test-plan-seal.json', {
        'mode': 'batch-registration',
        'planSha256': hashlib.sha256((output / 'test-plan.json').read_bytes()).hexdigest(),
        'expectedCount': len(cases), 'expectedIds': sorted(case['id'] for case in cases)})
    print('Generated %d registration cases, %d behavioral recipes and %d registration-only cases'
          % (len(cases), len(behavioral), len(registration_only)))


def protected_access_name(symbol):
    return 'FProtectedAccess_' + hashlib.sha256(mc.identity(symbol).encode()).hexdigest()[:16]


def protected_access_declarations(symbols, cpp_type_names):
    protected = [s for s in symbols if mc.protected_member(s) and not s.get('bitField')]
    if not any(mc.protected_member(s) for s in symbols):
        return []
    lines = ['#include "StartAngelscriptHeaders.h"', '#include "as_scriptfunction.h"',
             '#include "EndAngelscriptHeaders.h"']
    for symbol in protected:
        guard = target_guard(symbol)
        if guard:
            lines.append('#if ' + guard)
        owner, _, member = symbol['canonicalName'].rpartition('::')
        helper = protected_access_name(symbol)
        lines += ['namespace {', 'struct ' + helper + ' : ' + owner + ' {']
        if not symbol.get('protectedPrivateOverloads'):
            lines.append('    using ' + owner + '::' + member + ';')
        if symbol['kind'] == 'method':
            parameters = ', '.join(native_cpp_type(p['type'], owner, cpp_type_names)
                                   for p in symbol['parameters'])
            pointer = (native_cpp_type(symbol['returnType'], owner, cpp_type_names)
                       + ' (' + owner + '::*)(' + parameters + ')'
                       + (' const' if symbol.get('constMethod') else ''))
            lines += ['    using FMemberPointer = ' + pointer + ';',
                      '    static constexpr FMemberPointer Pointer = static_cast<FMemberPointer>(&'
                      + helper + '::' + member + ');']
        lines += ['};', '}']
        if guard:
            lines.append('#endif')
    return lines


def protect_registration(symbol, lines, runtime_types=frozenset()):
    if not mc.protected_member(symbol):
        return lines
    # Access is legalized through the helper's using declaration. The pointer
    # still names the original native owner; no helper instance or downcast.
    import plugin_coverage
    owner, _, member = symbol['canonicalName'].rpartition('::')
    helper = protected_access_name(symbol)
    text = '\n'.join(lines)
    if not symbol.get('bitField'):
        text = text.replace('&' + owner + '::' + member,
                            helper + '::Pointer' if symbol['kind'] == 'method' else '&' + helper + '::' + member)
        text = text.replace('Value->' + member + '(', '(Value->*' + helper + '::Pointer)(')
        text = text.replace('Value.' + member + '(', '(Value.*' + helper + '::Pointer)(')
        for match in reversed(list(re.finditer(r'METHODPR_NOJIT\(', text))):
            end = plugin_coverage.balanced_end(text, match.end() - 1)
            text = text[:match.start()] + 'FASBindFunctionPointers::GetRaw(' + helper + '::Pointer)' + text[end + 1:]
    # Mark each accessor/method after its successful registration, including
    # multi-line lambdas. Hazelight enforces this flag during script compilation.
    ends = []
    for match in re.finditer(r'\.Method\(', text):
        end = plugin_coverage.balanced_end(text, match.end() - 1)
        if text[end + 1:end + 2] != ';':
            raise ValueError('protected registration is not a statement: ' + mc.identity(symbol))
        ends.append(end + 2)
    for end in reversed(ends):
        text = text[:end] + '\n                static_cast<asCScriptFunction*>(FAngelscriptBinds::GetPreviousBind())->SetProtected(true);' + text[end:]
    rendered = text.splitlines()
    checks = []
    if symbol['kind'] == 'method':
        parameters = ', '.join(json.dumps(script_type(p['type'], owner, runtime_types)) for p in symbol['parameters'])
        checks.append((json.dumps(member), parameters, symbol.get('constMethod', False)))
    else:
        result = 'bool' if symbol.get('bitField') else script_type(symbol['returnType'], owner, runtime_types)
        checks += [(json.dumps('Get' + member), '', True), (json.dumps('Set' + member), json.dumps(result), False)]
    predicates = []
    for name, parameters, readonly in checks:
        args = name + ', "void", {' + parameters + '}, ' + ('true' if readonly else 'false')
        script_owner = 'Engine->GetTypeInfoByDecl("' + owner + '")'
        predicates += ['AutoBindHasMethodIdentity(Engine, ' + script_owner + ', ' + args + ')',
                       'AutoBindHasNativeDescendantMethod(Engine, ' + owner + '::StaticClass(), ' + script_owner + ', ' + args + ', true)']
    guard = target_guard(symbol)
    if guard:
        assert rendered[0] == '#if ' + guard and rendered[-1] == '#endif'
        rendered = rendered[1:-1]
    rendered = ['    if (!(' + ' || '.join(predicates) + ')) {'] + rendered + [
        '    } else {', '        ' + conditional_skip_statement(symbol, 'shadowed-by-script-visible-method'), '    }']
    return (['#if ' + guard] + rendered + ['#endif']) if guard else rendered



def target_guard(symbol):
    availability = symbol.get('targetAvailability')
    if availability == ['Editor', 'Game']:
        return None
    if availability == ['Editor']:
        return 'WITH_EDITOR'
    if availability == ['Game']:
        return '!WITH_EDITOR'
    raise ValueError('unknown target availability: ' + mc.identity(symbol))


def registration_header_lines(symbols, headers, support_headers=None):
    guards = {}
    for symbol in symbols:
        associated = {public_header_include(symbol['headerPath'])}
        associated.update(public_header_include(symbol[key]) for key in
            ('definitionIncludeHeader', 'returnHeaderPath') if symbol.get(key))
        associated.update((support_headers or {}).get(mc.identity(symbol), []))
        for header in associated:
            guards.setdefault(header, set()).add(target_guard(symbol))
    lines = []
    for header in sorted(headers):
        choices = guards.get(header)
        if choices is None:
            choices = {target_guard(symbol) for symbol in symbols}
            if len(choices) > 1:
                raise ValueError('unresolved-header-target-availability: ' + header)
        for guard in ([None] if None in choices or not choices else sorted(choices)):
            if guard:
                lines.append('#if ' + guard)
            lines.append('#include "' + header + '"')
            if guard:
                lines.append('#endif')
    return lines


def unknown_enum_target_reason(symbol):
    if symbol.get('targetAvailability') is not None:
        return None
    return next((entry.get('reason') for entry in symbol.get('targetExclusions', {}).values()
                 if entry.get('reason') == 'enum-target-availability-unknown'), None)


def reject_unknown_enum_bindings(symbols, label):
    result = []
    for symbol in symbols:
        reason = unknown_enum_target_reason(symbol)
        if reason:
            print('Rejected ' + label + ' ' + mc.identity(symbol) + ': ' + reason)
            continue
        result.append(symbol)
    return result


def project_emission_symbol(symbol, args):
    if not hasattr(args, 'project_module'):
        return True
    selected = (symbol['declaringModule'] == args.project_module
                and bool(symbol.get('targetAvailability'))
                and (symbol.get('targetAvailability') == ['Editor']) == (args.project_family == 'Editor'))
    if not selected or not hasattr(args, 'dependency_owners'):
        return selected
    import project_selection
    identity = mc.identity(symbol)
    if identity not in args.dependency_results:
        target = 'Editor' if args.project_family == 'Editor' else 'Game'
        facts, rejection = project_selection.binding_dependencies(
            symbol, args.dependency_headers[target], args.dependency_owners, target)
        if rejection is None and target == 'Game' and 'Editor' in (symbol.get('targetAvailability') or []):
            editor_facts, editor_rejection = project_selection.binding_dependencies(
                symbol, args.dependency_headers['Editor'], args.dependency_owners, 'Editor')
            facts += editor_facts
            rejection = editor_rejection
        if rejection is None:
            args.available_modules.update(f['module'] for f in facts if f.get('requirement') != 'public-transitive')
        args.dependency_results[identity] = (facts, rejection)
    return args.dependency_results[identity][1] is None


def project_support_dependencies(symbol, args, includes):
    if not hasattr(args, 'dependency_owners'):
        return []
    if not symbol.get('targetAvailability'):
        rejection = dict(header=symbol['headerPath'], target='Editor' if args.project_family == 'Editor' else 'Game',
                         reason='target-availability-unknown')
        symbol.setdefault('targetExclusions', {}).setdefault(rejection['target'], rejection)
        if hasattr(args, 'dependency_results'):
            args.dependency_results[mc.identity(symbol)] = ([], rejection)
        return [{'type': rejection['header'], 'reason': rejection['reason']}]
    import project_selection
    identity = mc.identity(symbol)
    facts = []
    targets = ['Editor'] if args.project_family == 'Editor' else [
        t for t in ('Game', 'Editor') if t in symbol.get('targetAvailability', [])]
    for target in targets:
        observed, rejected = project_selection.binding_dependencies(
            symbol, args.dependency_headers[target], args.dependency_owners, target, includes)
        if rejected:
            args.dependency_results[identity] = ([], rejected)
            return [{'type': rejected['header'], 'reason': rejected['reason']}]
        facts.extend(observed)
    args.dependency_results[identity] = (facts, None)
    return []


def complete_type_references(source):
    patterns = (r'\b([A-Za-z_]\w*)\s*::\s*StaticClass\s*\(',
                r'\b([A-Za-z_]\w*)\s*::\s*StaticStruct\s*\(',
                r'\bCast\s*<\s*(?:const\s+)?([A-Za-z_]\w*)\b',
                r'\bsizeof\s*\(\s*(?:const\s+)?([A-Za-z_]\w*)\b',
                r'\bstd::(?:is_[A-Za-z_]+|underlying_type)\s*<\s*(?:const\s+)?([A-Za-z_]\w*)\b')
    return {name for pattern in patterns for name in re.findall(pattern, source)}


def signature_complete_type_references(symbol):
    references = set()

    def add(value):
        if not isinstance(value, dict):
            return
        spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
        if not spelling or value.get('pointer') or '*' in spelling:
            return
        name = mc.base_type({'canonicalName': spelling, 'sourceSpelling': spelling})
        template = mc._template_parts(name)
        if template:
            family, arguments = template
            if re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', family):
                references.add(family)
            for argument in arguments:
                add({'canonicalName': argument, 'sourceSpelling': argument,
                     'pointer': '*' in argument})
        elif re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', name):
            references.add(name)

    if result := symbol.get('nativeSignature', {}).get('result'):
        if 'native' in result:
            references.add(result['native'])
    else:
        add(symbol.get('returnType'))
    for parameter in symbol.get('parameters', []):
        add(parameter.get('type'))
    return references


def complete_type_index(report):
    runtime_types = set(report.get('runtimeTypeDirectory', {}).get('nativeTypeNames', []))
    rows = {}
    supporting = report.get('supportingTypeDefinitions', [])
    supporting_by_name = {}
    for symbol in supporting:
        supporting_by_name.setdefault(symbol.get('canonicalName', ''), []).append(symbol)
    for symbol in [*report.get('symbols', []), *supporting]:
        if symbol.get('kind') != 'type' or symbol.get('declarationKind') not in {'ClassDecl', 'StructDecl', 'EnumDecl'}:
            continue
        rows.setdefault(symbol.get('canonicalName', ''), []).append(symbol)
    return runtime_types, rows, supporting_by_name


def complete_type_headers(source, report, available_modules=None, required_targets=None, required_types=(),
                          type_index=None, required_storage_types=()):
    references = complete_type_references(source) | set(required_types)
    if not references:
        return set(), []
    runtime_types, rows, supporting_by_name = type_index if type_index is not None else complete_type_index(report)
    headers, skipped = set(), []
    for name in sorted(references):
        candidates = [symbol for symbol in rows.get(name, []) if symbol.get('definition')]
        if required_targets:
            candidates = [symbol for symbol in candidates if symbol not in supporting_by_name.get(name, [])
                          or set(required_targets) <= set(symbol.get('targetAvailability') or [])]
        locations = {(symbol.get('declaringModule', ''), symbol.get('headerPath', '')) for symbol in candidates}
        if len(locations) > 1:
            skipped.append({'type': name, 'reason': 'complete-type-definition-ambiguous'})
            continue
        if not candidates:
            # Engine headers forward declare this CoreUObject type. Reference
            # storage checks require the definition for sizeof and alignof.
            if name == 'FDataValidationContext' and name in required_types:
                headers.add('Misc/DataValidation.h')
                continue
            # Runtime-owned types already have the native Runtime surface; only
            # forward-only types outside that surface need a collected definition.
            if rows.get(name) and (name not in runtime_types or name in required_storage_types):
                skipped.append({'type': name, 'reason': 'complete-type-definition-not-collected'})
            continue
        definition = candidates[0]
        module = definition.get('declaringModule', '')
        header = definition.get('definitionIncludeHeader') or definition.get('headerPath', '')
        try:
            include = public_header_include(header)
        except ValueError:
            skipped.append({'type': name, 'reason': 'complete-type-header-not-public'})
            continue
        if available_modules is not None and module not in available_modules:
            skipped.append({'type': name, 'reason': 'complete-type-module-not-in-binding-dependency-closure'})
            continue
        headers.add(include)
    return headers, skipped


def project_available_modules(project_root, contract, family):
    modules = {module['name'] for module in contract['modules']
               if family == 'Editor' or module['type'] not in {'Editor', 'EditorNoCommandlet', 'UncookedOnly'}}
    input_list = pathlib.Path(project_root) / 'Config/AutoBindGeneration.inputs.json'
    if input_list.is_file():
        plan = mc.read(input_list)
        closure = plan.get('dependencyClosure', {})
        values = closure.get(family, [])
        if not isinstance(values, list) or any(not isinstance(value, str) for value in values):
            raise ValueError('invalid project binding dependency closure: ' + family)
        modules.update(values)
    return modules


def noncopyable_native_types(report):
    """Deleted copy operations also make native subclasses non-copyable."""
    blocked = set()
    for symbol in report['symbols']:
        owner = symbol.get('owner')
        parameters = symbol.get('parameters', [])
        name = symbol.get('canonicalName', '').rpartition('::')[2]
        if (owner and symbol.get('deleted') and len(parameters) == 1
                and name in {'operator=', owner.rpartition('::')[2]}):
            value = parameters[0]['type']
            spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
            if (not value.get('pointer') and '&&' not in spelling and mc.base_type(value) == owner
                    and (name == 'operator=' or '&' in spelling)):
                blocked.add(owner)
    edges = [edge for edge in report.get('inheritanceEdges', [])
             if edge.get('resolved') and not edge.get('templateDependent')]
    while True:
        derived = {edge['derivedCanonicalName'] for edge in edges
                   if edge.get('baseCanonicalName') in blocked}
        if derived <= blocked:
            return blocked
        blocked.update(derived)


def exported_template_headers(report, args):
    """A dllimport template definition makes even including its header invalid."""
    if not hasattr(args, 'engine_root'):
        return set()
    result = set()
    texts = {}
    for symbol in report['symbols']:
        if (symbol.get('declarationKind') != 'FunctionTemplate'
                or not re.fullmatch(r'\w+_API', symbol.get('exportMacro', ''))):
            continue
        header = symbol['headerPath']
        if header not in texts:
            path = mc.project_selection.source_path(args.engine_root, getattr(args, 'project_root', None), header)
            texts[header] = path.read_text(encoding='utf-8-sig') if path.is_file() else ''
        source = texts[header]
        qualified = re.escape(symbol['canonicalName'])
        if (symbol.get('definition') or re.search(
                r'template\s*<[^;{}]*>[^;{}]*\b' + qualified + r'\s*\([^;{}]*\)[^;{}]*\{', source)):
            result.add(public_header_include(header))
    return result


def runtime_field_accessor_methods(field, accessors, result):
    """Preserve manual accessors and describe every suppressed direction."""
    owner, _, name = field['canonicalName'].rpartition('::')
    remaining = list(accessors)
    entries = field.get('runtimeFieldAccessors', [])
    override = None
    for entry in entries:
        side = 'get' if entry.get('name') == 'Get' + name else 'set'
        declaration = entry.get('declaration', '').strip()
        qualified_name = re.escape(entry['name'])
        qualified_owner = r'(?:' + re.escape(entry.get('owner') or owner) + r'::)?'
        if side == 'get':
            match = re.fullmatch(r'(.+?)\s+' + qualified_owner + qualified_name + r'\(\s*\)(?:\s+const)?', declaration)
            manual_type = match[1] if match else ''
            normalized = re.sub(r'^const\s+', '', manual_type).rstrip('& ').strip()
        else:
            match = re.fullmatch(r'void\s+' + qualified_owner + qualified_name + r'\(\s*(.+?)\s*\)', declaration)
            manual_type = match[1] if match else ''
            normalized = re.sub(r'\s+\w+$', '', manual_type).strip()
        if entry.get('owner') and entry['owner'] != owner:
            # Inherited overloads only reserve the accessor's callable signature.
            if not match or (side == 'get' and not declaration.endswith(' const')):
                continue
            if side == 'set' and normalized != result:
                continue
        binding = entry.get('nativeReflectionPath') or (entry.get('owner') or owner) + '::' + entry.get('name', '')
        note = {'reason': 'manual-readonly' if side == 'get' else 'manual-accessor',
                'nativeFieldType': result, 'manualType': manual_type, 'manualBinding': binding,
                'manualModule': entry.get('declaringModule', ''), 'manualDeclaration': declaration}
        if side == 'get' and match and '&' in manual_type and not manual_type.startswith('const '):
            note['reason'] = 'manual-ref-accessor'
            return [], note
        if not match or normalized != result:
            note['reason'] = ('manual-readonly' if side == 'get' and match
                              and entry.get('registrationSource') == 'reflection'
                              and not any(item.get('name') == 'Set' + name for item in entries)
                              else 'manual-type-mismatch')
            return [], note
        if side in remaining:
            remaining.remove(side)
        if override is None:
            override = note
    return remaining, override


def emit_values(args):
    report = getattr(args, 'project_report', None) or mc.read(args.report)
    mc.restrict_target_availability(report['symbols'])
    link_rejections = (args.external_link_rejections if hasattr(args, 'external_link_rejections') else
                       mc.external_native_link_rejections(report, args.engine_root, getattr(args, 'project_root', None)) if hasattr(args, 'engine_root') else {})
    # Shard sizing renders each batch repeatedly against the same frozen report.
    type_index = complete_type_index(report)
    noncopyable = (args.noncopyable_types if hasattr(args, 'noncopyable_types')
                   else noncopyable_native_types(report))
    field_method_index = mc.field_accessor_method_index(report['symbols'], report.get('inheritanceEdges', []))
    cpp_type_names = {symbol['canonicalName'] for symbol in report['symbols']
                      if symbol.get('kind') == 'type' and symbol.get('definition')}
    symbols = [s for s in report['symbols'] if (s['disposition'] == 'direct'
               or (s['disposition'] == 'curated' and s.get('reason') == 'audited-center-extents-alias-out-adapter'))
               and s['access'] in {'public', 'protected'} and not s.get('generated')
               and s.get('reason') in {'known-value-zero-argument-const-query', 'audited-native-math-const-reference-query',
                                       'known-value-scalar-argument-const-query', 'known-value-zero-argument-mutation',
                                       'known-value-scalar-argument-mutation', 'known-value-scalar-argument-mutable-result',
                                       'known-value-int-enum-argument-mutation', 'audited-builtin-attribute-const-reference-mutation', 'known-value-fname-argument-method', 'audited-constraint-two-scalar-mutation', 'audited-constraint-soft-limit-mutation', 'audited-motion-vector-detached-copy', 'audited-constraint-target-detached-copy', 'audited-player-mapping-detached-copy', 'audited-slate-icon-detached-copy', 'audited-enhancedinput-mapping-array-copy', 'audited-action-instance-object-array-copy', 'audited-input-action-settings-object-handle', 'audited-center-extents-alias-out-adapter', 'audited-mapping-value-detached-copy', 'registered-const-object-handle-query', 'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-object-native-virtual-call', 'audited-mapping-const-reference-mutation', 'registered-object-owned-string-bool-query', 'registered-value-native-equality', 'registered-gas-object-scalar-query', 'registered-gas-object-int-bool-query', 'registered-gas-object-value-scalar-query', 'audited-gas-spec-float-output-query', 'audited-gas-active-effect-float-array-query', 'audited-gas-endtime-duration-output-query', 'registered-owned-value-const-bool-query', 'registered-value-scalar-field', 'registered-owned-array-query', 'registered-owned-value-copy-query', 'registered-value-constructor', 'registered-value-native-operator'}
               and (s.get('ownerDeclarationKind') == 'StructDecl'
                    or s.get('reason') == 'registered-value-scalar-field'
                    or s.get('reason') in {'audited-enhancedinput-mapping-array-copy', 'audited-input-action-settings-object-handle', 'audited-center-extents-alias-out-adapter', 'audited-mapping-value-detached-copy', 'registered-const-object-handle-query', 'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-object-native-virtual-call', 'audited-mapping-const-reference-mutation', 'registered-object-owned-string-bool-query', 'registered-value-native-equality', 'registered-gas-object-scalar-query', 'registered-gas-object-int-bool-query', 'registered-gas-object-value-scalar-query', 'audited-gas-spec-float-output-query', 'audited-gas-active-effect-float-array-query', 'audited-gas-endtime-duration-output-query', 'registered-owned-value-const-bool-query', 'registered-owned-array-query', 'registered-owned-value-copy-query', 'registered-value-constructor', 'registered-value-native-operator'})]
    runtime_types = mc.registered_runtime_types(report)
    symbols = reject_unknown_enum_bindings(symbols, 'value binding')
    symbols, collision_skips = expectations.reject_case_insensitive_name_collisions(symbols)
    declaration_skips, supported = [], []
    for symbol in symbols:
        try:
            script_return_type(symbol, symbol_scope(symbol), runtime_types)
            if symbol.get('reason') != 'audited-center-extents-alias-out-adapter':
                for parameter in symbol.get('parameters', []):
                    script_type(parameter['type'], symbol_scope(symbol), runtime_types)
        except UnsupportedScriptType as error:
            declaration_skips.append({'symbol': mc.identity(symbol), 'type': error.spelling, 'reason': error.reason})
        else:
            supported.append(symbol)
    symbols = supported

    # Planned ancestor checks use script names, so the complete peer context
    # can be retained without importing an unselected/Editor native header.
    virtual_candidates = symbols
    project_symbols = [s for s in symbols if project_emission_symbol(s, args)]
    unsafe_headers = (args.unsafe_template_headers if hasattr(args, 'unsafe_template_headers')
                      else exported_template_headers(report, args))
    enum_width_skips = []
    symbols = []
    for symbol in project_symbols:
        if mc.identity(symbol) in link_rejections:
            enum_width_skips.append(link_rejections[mc.identity(symbol)])
            continue
        if public_header_include(symbol['headerPath']) in unsafe_headers:
            enum_width_skips.append(dict(symbol=mc.identity(symbol), type='header',
                reason='exported-header-template-external-consumer'))
            continue
        if (symbol.get('reason') == 'registered-value-scalar-field'
                and mc.base_type(symbol['returnType']) in noncopyable):
            enum_width_skips.append({'symbol': mc.identity(symbol),
                'type': mc.base_type(symbol['returnType']), 'reason': 'native-field-type-noncopyable'})
            continue
        if (symbol.get('reason') == 'registered-value-scalar-field'
                and symbol.get('returnDeclarationKind') == 'EnumDecl'):
            return_type = symbol.get('returnType')
            if not isinstance(return_type, dict) or return_type.get('enumUnderlyingBytes') != 1:
                enum_width_skips.append({'symbol': mc.identity(symbol),
                    'type': mc.base_type(return_type) if isinstance(return_type, dict) else 'unknown',
                    'reason': 'enum-underlying-type-not-byte'})
                continue
        symbols.append(symbol)
    ordered = sorted(symbols, key=lambda s: ({'audited-native-math-const-reference-query': 1,
                                             'known-value-scalar-argument-const-query': 2,
                                             'known-value-zero-argument-mutation': 3,
                                             'known-value-scalar-argument-mutation': 4,
                                              'known-value-scalar-argument-mutable-result': 5,
                                              'known-value-int-enum-argument-mutation': 6,
                                              'audited-builtin-attribute-const-reference-mutation': 7,
                                              'known-value-fname-argument-method': 8, 'audited-constraint-two-scalar-mutation': 9, 'audited-motion-vector-detached-copy': 10, 'audited-constraint-target-detached-copy': 11, 'audited-player-mapping-detached-copy': 12, 'audited-slate-icon-detached-copy': 13, 'audited-enhancedinput-mapping-array-copy': 14, 'audited-action-instance-object-array-copy': 15, 'audited-center-extents-alias-out-adapter': 16, 'audited-input-action-settings-object-handle': 17, 'audited-constraint-soft-limit-mutation': 18, 'audited-mapping-value-detached-copy': 19, 'registered-const-object-handle-query': 20, 'registered-object-inline-value-query': 21, 'registered-object-native-virtual-bool-query': 28, 'audited-mapping-const-reference-mutation': 22, 'registered-object-owned-string-bool-query': 23, 'registered-value-native-equality': 24, 'registered-gas-object-scalar-query': 25, 'registered-gas-object-int-bool-query': 26, 'registered-gas-object-value-scalar-query': 27}.get(s.get('reason'), 0),
                                            mc.identity(s)))
    virtual_reasons = {'registered-object-native-virtual-call', 'registered-object-native-virtual-bool-query'}
    def virtual_signature(symbol):
        owner = symbol['owner']
        key = (symbol['canonicalName'].rpartition('::')[2],
               virtual_call_script_type(symbol['returnType'], owner, runtime_types),
               tuple(virtual_call_script_type(p['type'], owner, runtime_types) for p in symbol.get('parameters', [])),
               bool(symbol.get('constMethod')))
        if symbol.get('nativeVirtualExtended'):
            # An override repeats the reference spelling, so the modes belong to the identity of the slot.
            arguments = virtual_reference_arguments(symbol)
            key += (tuple(arguments.get(str(i), {}).get('abi', '') for i in range(len(symbol.get('parameters', [])))),)
        return key
    planned_virtuals = {}
    for symbol in virtual_candidates:
        if symbol.get('reason') in virtual_reasons:
            planned_virtuals.setdefault(virtual_signature(symbol), []).append(symbol)
    # Default availability belongs to the original API source, not its shape.
    manual_defaults = report.get('manualDefaultBindings', {})
    default_symbols = []
    for symbol in report['symbols']:
        origin = manual_defaults.get(mc.identity(symbol))
        if origin is None:
            continue
        if not project_emission_symbol(symbol, args):
            continue
        owner, _, name = symbol['canonicalName'].rpartition('::')
        signature = script_return_type(symbol, owner, runtime_types) + ' ' + name + '() const'
        if (symbol.get('reason') != 'known-value-zero-argument-const-query'
                or symbol.get('disposition') != 'direct' or symbol.get('access') != 'public'
                or symbol.get('ownerDeclarationKind') != 'StructDecl'
                or not mc.value_query(symbol, runtime_types, {owner})
                or origin.get('declaration') != signature
                or not origin.get('source', '').startswith(('Source/AngelscriptAutoBindRuntime/',
                    'Build/AutoBindBuildTool/ProjectTemplates/Manual/'))
                or '..' in pathlib.PurePosixPath(origin.get('source', '')).parts
                or not re.fullmatch(r'[0-9a-f]{40}', origin.get('sourcePin', ''))):
            raise ValueError('invalid default manual binding source: ' + mc.identity(symbol))
        default_symbols.append(symbol)
    default_ids = {mc.identity(s) for s in default_symbols}
    batches = []
    for reasons, order in (({'known-value-zero-argument-const-query', 'audited-native-math-const-reference-query'}, 150),
                           ({'known-value-scalar-argument-const-query'}, 20000),
                           ({'known-value-zero-argument-mutation'}, 20000),
                           ({'known-value-scalar-argument-mutation'}, 20000),
                           ({'known-value-scalar-argument-mutable-result'}, 20000),
                           ({'known-value-int-enum-argument-mutation'}, 20000),
                           ({'audited-builtin-attribute-const-reference-mutation'}, 20000),
                           ({'known-value-fname-argument-method'}, 20000),
                           ({'audited-constraint-two-scalar-mutation'}, 20000),
                           ({'audited-motion-vector-detached-copy'}, 20000),
                           ({'audited-constraint-target-detached-copy'}, 20000),
                           ({'audited-player-mapping-detached-copy'}, 20000),
                           ({'audited-slate-icon-detached-copy'}, 20000),
                           ({'audited-enhancedinput-mapping-array-copy'}, 20000),
                           ({'audited-action-instance-object-array-copy'}, 20000),
                           ({'audited-center-extents-alias-out-adapter'}, 20000),
                           ({'audited-input-action-settings-object-handle'}, 20000),
                           ({'audited-constraint-soft-limit-mutation'}, 20000),
                           ({'audited-mapping-value-detached-copy'}, 20000),
                           ({'registered-const-object-handle-query'}, 20000),
                           ({'registered-object-inline-value-query'}, 20000),
                           ({'audited-mapping-const-reference-mutation'}, 20000),
                           ({'registered-object-owned-string-bool-query'}, 20000),
                           ({'registered-value-native-equality'}, 20000),
                           ({'registered-gas-object-scalar-query'}, 20000),
                           ({'registered-gas-object-int-bool-query'}, 20000),
                           ({'registered-gas-object-value-scalar-query'}, 20000),
                           ({'audited-gas-spec-float-output-query'}, 20000),
                           ({'audited-gas-active-effect-float-array-query'}, 20000),
                           ({'audited-gas-endtime-duration-output-query'}, 20000),
                           ({'registered-owned-value-const-bool-query'}, 20000),
                           ({'registered-value-scalar-field'}, 20000),
                           ({'registered-owned-array-query'}, 20000),
                           ({'registered-object-native-virtual-bool-query'}, 20000),
                           ({'registered-owned-value-copy-query'}, 20000),
                           ({'registered-object-native-virtual-call'}, 20000),
                           ({'registered-value-constructor'}, 20000),
                           ({'registered-value-native-operator'}, 20000)):
        family = [s for s in ordered if s.get('reason') in reasons and mc.identity(s) not in default_ids
                  and not s.get('nativeVirtualExtended')]
        batch_size = max(1, len(family)) if reasons == {dual_backend.RULE} else VALUE_QUERY_BATCH_SIZE
        batches += [(order, family[start:start + batch_size])
                    for start in range(0, len(family), batch_size)]
    if default_symbols:
        batches.append((150, sorted(default_symbols, key=mc.identity)))
    # Extended virtual calls form their own shard family after every published batch, so the published
    # shards keep their bytes; their batches continue the global batch numbering.
    extended_family = [s for s in ordered if s.get('reason') == 'registered-object-native-virtual-call'
                       and s.get('nativeVirtualExtended') and mc.identity(s) not in default_ids]
    extended_batches = [(20001, extended_family[start:start + VALUE_QUERY_BATCH_SIZE])
                        for start in range(0, len(extended_family), VALUE_QUERY_BATCH_SIZE)]
    def render(selected_batches, shard_index=0, collect_skips=False):
        helper = 'AutoBindHasMethod' + ('_Shard%03d' % shard_index if shard_index else '')
        symbols = [s for _, (_, batch) in selected_batches for s in batch]
        required_type_headers, skipped_bindings = {}, []
        registration_ledger = {}
        emitted_batch_helpers = set()
        includes = {public_header_include(s['headerPath']) for s in symbols
                    if s.get('reason') not in {'audited-motion-vector-detached-copy', 'audited-constraint-target-detached-copy', 'audited-player-mapping-detached-copy', 'audited-slate-icon-detached-copy', 'audited-enhancedinput-mapping-array-copy', 'audited-action-instance-object-array-copy', 'audited-input-action-settings-object-handle', 'audited-center-extents-alias-out-adapter', 'audited-mapping-value-detached-copy', 'registered-const-object-handle-query', 'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-object-native-virtual-call', 'audited-mapping-const-reference-mutation', 'registered-object-owned-string-bool-query', 'registered-value-native-equality', 'registered-gas-object-scalar-query', 'registered-gas-object-int-bool-query', 'registered-gas-object-value-scalar-query', 'audited-gas-spec-float-output-query', 'audited-gas-active-effect-float-array-query', 'audited-gas-endtime-duration-output-query', 'registered-owned-value-const-bool-query', 'registered-owned-array-query', 'registered-owned-value-copy-query', 'registered-value-constructor', 'registered-value-native-operator'}}
        lines = ['// Generated by HeaderCollector generate_tests.py emit-values; do not edit.',
                 '#include "AngelscriptManualBindCoreAdapter.h"',
                 '#include "AngelscriptManualBindCoreRegistry.h"', '#include "AngelscriptBinds.h"',
                  '#include "AngelscriptAutoBindRuntime.h"',
                 '#include "AngelscriptManager.h"', '#include "AngelscriptInclude.h"']
        if any(mc.protected_member(s) for s in symbols):
            lines += ['#include "AngelscriptType.h"', '#include "UObject/Package.h"', '#include <initializer_list>']
            lines += product_alias_owner_source(getattr(args, 'product_alias_modules', None)) + METHOD_OWNER_IDENTITY_SOURCE + NATIVE_DESCENDANT_METHOD_SOURCE
        if any(s.get('reason') == 'registered-owned-value-copy-query' for s in symbols):
            lines += ['static bool ' + helper + '_OwnedValueCopyGetter(asITypeInfo* Type, const char* Name) {',
                      '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                      '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                      '            auto* Method = Current->GetMethodByIndex(I);',
                      '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                      '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                      '        }', '    }', '    return false;', '}']
        if any(s.get('reason') == 'registered-value-constructor' for s in symbols):
            lines += ['#include "AngelscriptType.h"', '#include <type_traits>', '#include <initializer_list>',
                      'static bool ' + helper + '_HasConstructor(asIScriptEngine* Engine, asITypeInfo* Type, std::initializer_list<const char*> Parameters) {',
                      '    for (asUINT I = 0; I < Type->GetBehaviourCount(); ++I) {',
                      '        asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;',
                      '        auto* Function = Type->GetBehaviourByIndex(I, &Behaviour);',
                      '        if (!Function || Behaviour != asBEHAVE_CONSTRUCT || Function->GetParamCount() != Parameters.size()) continue;',
                      '        bool Match = true; asUINT Index = 0;',
                      '        for (auto* Parameter : Parameters) {',
                      '            int Actual = -1; Function->GetParam(Index++, &Actual);',
                      '            Match &= Actual == Engine->GetTypeIdByDecl(Parameter);',
                      '        }',
                      '        if (Match) return true;',
                      '    }', '    return false;', '}']
        if any(s.get('reason') in {'known-value-scalar-argument-const-query', 'known-value-zero-argument-mutation',
                                 'known-value-scalar-argument-mutation', 'known-value-scalar-argument-mutable-result',
                                 'known-value-int-enum-argument-mutation', 'audited-builtin-attribute-const-reference-mutation', 'known-value-fname-argument-method', 'audited-constraint-two-scalar-mutation', 'audited-constraint-soft-limit-mutation', 'registered-value-scalar-field'}
               for s in symbols):
            lines += ['#include <initializer_list>'] + [line.replace('AutoBindHasMethod', helper) for line in (REGISTRATION_METHOD_SOURCE
                if any(s.get('reason') == 'registered-value-scalar-field' for s in symbols) else HAS_METHOD_SOURCE)]
        if any(s.get('reason') == 'registered-value-scalar-field' for s in symbols):
            lines += ['static bool AutoBindHasFieldAccessorName(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT Index = 0; Index < Current->GetMethodCount(); ++Index) {',
                          '            auto* Method = Current->GetMethodByIndex(Index);',
                          '            if (Method && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            for line in HAS_METHOD_SOURCE:
                line = line.replace('AutoBindHasMethod', helper + '_FieldSetter')
                line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                    'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                    'ActualParameterTypeId == ExpectedParameterTypeId && ActualFlags == 0;')
                lines.append(line)
        if any(s.get('reason') == 'audited-builtin-attribute-const-reference-mutation' for s in symbols):
            borrowed_helper = helper + '_BorrowedInput'
            for line in HAS_METHOD_SOURCE:
                line = line.replace('AutoBindHasMethod', borrowed_helper)
                line = line.replace('int ActualParameterTypeId = -1;',
                                    'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                    'GetParam(ParameterIndex, &ActualParameterTypeId, &ActualFlags)')
                line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                    'ActualParameterTypeId == ExpectedParameterTypeId && (ActualFlags == 0'
                                    ' || (ParameterIndex == 0 && ActualFlags == (asTM_INREF | asTM_CONST))); ++ParameterIndex;')
                lines.append(line)
        if any(s.get('reason') in {'known-value-fname-argument-method', 'audited-constraint-two-scalar-mutation', 'audited-constraint-soft-limit-mutation'} for s in symbols):
            for line in HAS_METHOD_SOURCE:
                line = line.replace('AutoBindHasMethod', helper + '_NameValue')
                line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                    'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                    'ActualParameterTypeId == ExpectedParameterTypeId && ActualFlags == 0;')
                lines.append(line)
        includes.update(public_header_include(s['headerPath']) for s in symbols
                        if s.get('reason') == 'registered-const-object-handle-query')
        lines += registration_header_lines(symbols, includes)
        enums = sorted({mc.base_type(p['type']) for s in symbols
                        if s.get('reason') == 'known-value-int-enum-argument-mutation' for p in s['parameters']
                        if mc.base_type(p['type']) in mc.INT_ENUM_VALUE_ARGUMENTS})
        if enums:
            lines += ['#include <type_traits>']
            lines += ['static_assert(std::is_same<typename std::underlying_type<' + name
                      + '>::type, int>::value, \"AutoBind enum argument must retain native int width\");' for name in enums]
        lines += ['#include <initializer_list>'] + [
            line.replace('AutoBindHasMethodIdentity', helper + '_Identity')
            for line in METHOD_OWNER_IDENTITY_SOURCE]
        owned_value_helpers_emitted = False
        virtual_families = {}
        for symbol in symbols:
            if symbol.get('reason') in virtual_reasons:
                virtual_families.setdefault((symbol['owner'], symbol['canonicalName'].rpartition('::')[2]), []).append(symbol)
        reserved = {key: helper + '_ReservedVirtual' + str(i) for i, key in enumerate(sorted(virtual_families))}
        if reserved:
            descendant_helper = helper + '_ExistingVirtualDescendant'
            lines += ['#include "AngelscriptType.h"', '#include "UObject/Class.h"']
            for header in sorted({public_header_include(s['headerPath']) for family in virtual_families.values() for s in family}):
                editor_only = all(target_guard(s) == 'WITH_EDITOR' for family in virtual_families.values()
                                  for s in family if public_header_include(s['headerPath']) == header)
                if editor_only:
                    lines.append('#if WITH_EDITOR')
                lines.append('#include "' + header + '"')
                if editor_only:
                    lines.append('#endif')
            lines += [line.replace('AutoBindExistingVirtualDescendant', descendant_helper)
                      for line in EXISTING_VIRTUAL_DESCENDANT_SOURCE]
            for (owner, name), family in sorted(virtual_families.items()):
                guard = 'WITH_EDITOR' if all(target_guard(s) == 'WITH_EDITOR' for s in family) else ''
                if guard:
                    lines.append('#if ' + guard)
                lines.append('static bool ' + reserved[(owner, name)] + ' = false;')
                if guard:
                    lines.append('#endif')
            lines += ['AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_' + helper + '_ReserveVirtualNames(',
                      '    (int32)FAngelscriptBinds::EOrder::Late + 19999, [] {',
                      '    const auto& Registry = AngelscriptAutoBind::FAutoBindRegistry::Get();',
                      '    if (!Registry.IsEnabled()) return;',
                      '    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();']
            for (owner, name), family in sorted(virtual_families.items()):
                guard = 'WITH_EDITOR' if all(target_guard(s) == 'WITH_EDITOR' for s in family) else ''
                if guard:
                    lines.append('#if ' + guard)
                modes = sorted({s['declaringModule'] for s in family})
                lines += ['    if (' + ' || '.join('Registry.GetModuleMode(FName(TEXT("' + module + '"))) == AngelscriptAutoBind::EAutoBindModuleMode::Direct' for module in modes) + ') {',
                          '        ' + reserved[(owner, name)] + ' = ' + descendant_helper + '(Engine, ' + owner + '::StaticClass(), "' + name + '");',
                          '        if (' + reserved[(owner, name)] + ') UE_LOG(LogTemp, Display, TEXT("AutoBind call-only virtual omitted for existing descendant: ' + owner + '::' + name + '"));',
                          '    }']
                if guard:
                    lines.append('#endif')
            lines.append('});')
        for chunk_index, (order, batch) in selected_batches:
            if batch[0].get('reason') == 'registered-value-scalar-field':
                lines += ['#include "UObject/Class.h"', '#include "UObject/UnrealType.h"', '#include "AngelscriptType.h"', '#include <type_traits>',
                          'AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AutoBindValueQueries_' + str(chunk_index) + '(',
                          '    (int32)FAngelscriptBinds::EOrder::Late + ' + str(order) + ', [] {',
                          '    using namespace AngelscriptAutoBind;',
                          '    const auto& Registry = FAutoBindRegistry::Get();',
                          '    if (!Registry.IsEnabled()) return;',
                          '    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();']
                for field in batch:
                    owner, _, name = field['canonicalName'].rpartition('::')
                    protected_bool = mc.protected_member(field) and field.get('bitField')
                    result = 'bool' if protected_bool else script_type(field['returnType'], owner, runtime_types)
                    accessors, manual_override = runtime_field_accessor_methods(
                        field, mc.field_accessor_methods(field, method_index=field_method_index), result)
                    if manual_override and not accessors:
                        skipped_bindings.append(dict(symbol=mc.identity(field), type=result, **manual_override))
                        continue
                    field_start = len(lines)
                    guard = target_guard(field)
                    if guard:
                        lines.append('#if ' + guard)
                    native = mc.strip_top_level_cv(native_cpp_type(field['returnType'], owner, cpp_type_names))
                    if protected_bool:
                        native = 'bool'
                    owner_is_object = field.get('ownerDeclarationKind') == 'ClassDecl'
                    native_identity = owner + ('::StaticClass()' if owner_is_object else '::StaticStruct()')
                    identity_check = ('FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass()' if owner_is_object else 'Type->GetUserData()') + ' == ' + native_identity
                    owner_flag = 'asOBJ_REF' if owner_is_object else 'asOBJ_VALUE'
                    receiver = owner + ('*' if owner_is_object else '&')
                    member = 'Value' + ('->*' if owner_is_object else '.*') + '(&' + owner + '::' + name + ')'
                    if protected_bool:
                        member = 'CastFieldChecked<FBoolProperty>(FindFProperty<FProperty>(' + native_identity + ', TEXT(\"' + name + '\")))'
                    getter = result + ' Get' + name + '() const'
                    setter = 'void Set' + name + '(' + result + ' Input)'
                    lines += ['    if (Registry.GetModuleMode(FName(TEXT("' + field['declaringModule'] + '"))) == EAutoBindModuleMode::Direct) {',
                              '        auto* Type = Engine->GetTypeInfoByDecl("' + owner + '");',
                              '        checkf(Type && (Type->GetFlags() & ' + owner_flag + ') != 0 && ' + identity_check + ', TEXT("AutoBind field native identity mismatch"));',
                              '        bool bExistingProperty = false;',
                              '        for (asUINT Index = 0; Index < Type->GetPropertyCount(); ++Index) {',
                              '            const char* Name = nullptr;',
                              '            if (Type->GetProperty(Index, &Name) >= 0 && Name && FCStringAnsi::Strcmp(Name, "' + name + '") == 0) bExistingProperty = true;',
                              '        }',
                              '        if (!bExistingProperty) {']
                    if field.get('reflectionKind') == 'UPROPERTY':
                        # A catalog can omit generated property accessors. Recheck the
                        # actual AS surface and native flags before adding either side.
                        lines[-1:] = [
                            '        auto* NativeProperty = FindFProperty<FProperty>(' + native_identity + ', TEXT("' + name + '"));',
                            '        checkf(NativeProperty && NativeProperty->GetOwnerStruct() == ' + native_identity + ', TEXT("AutoBind reflected field identity mismatch"));',
                            '        if (NativeProperty->HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintAssignable | CPF_Deprecated)',
                            '            || (NativeProperty->HasAnyPropertyFlags(CPF_Edit) && !NativeProperty->HasAnyPropertyFlags(CPF_EditConst))) bExistingProperty = true;',
                            '#if WITH_METADATA',
                            '        if (NativeProperty->HasMetaData(TEXT("NotInAngelscript")) || NativeProperty->HasMetaData(TEXT("ScriptReadOnly"))',
                            '            || NativeProperty->HasMetaData(TEXT("ScriptReadWrite")) || NativeProperty->HasMetaData(TEXT("ScriptEditOnly"))) bExistingProperty = true;',
                            '#endif',
                            '        if (!bExistingProperty) {']
                    value_type = mc.base_type(field['returnType'])
                    element = mc.owned_array_element(field)
                    owned_types = set(report.get('runtimeTypeDirectory', {}).get('ownedValueTypeNames', []))
                    if value_type not in mc.SCALARS:
                        lines += ['            static_assert(std::is_copy_constructible<' + native + '>::value && std::is_copy_assignable<' + native + '>::value && std::is_destructible<' + native + '>::value, "Native field must own its copy");',
                                  '            const auto FieldUsage = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + result + '"));',
                                  '            checkf(FieldUsage.IsValid() && FieldUsage.CanConstruct() && FieldUsage.CanCopy() && FieldUsage.CanDestruct(), TEXT("AutoBind field requires Runtime lifecycle support"));']
                    if value_type in owned_types:
                        lines.append('            checkf(Engine->GetTypeInfoByDecl("' + result + '")->GetUserData() == ' + native + '::StaticStruct(), TEXT("AutoBind field must match native struct"));')
                    if element:
                        lines.append('            checkf(FieldUsage.SubTypes.Num() == 1, TEXT("AutoBind field requires one array element type"));')
                        if element in owned_types:
                            lines.append('            checkf(Engine->GetTypeInfoByDecl("' + element + '")->GetUserData() == ' + element + '::StaticStruct(), TEXT("AutoBind field element must match native struct"));')
                    if field.get('returnDeclarationKind') == 'EnumDecl':
                        lines.append('            static_assert(sizeof(' + native + ') == 1, "AutoBind enum field must retain Runtime byte width");')
                    if 'get' in accessors:
                        getter_match = helper + '(Engine, Type, "Get' + name + '", "' + result + '", {}, true)'
                        lines += ['            checkf(!AutoBindHasFieldAccessorName(Type, "Get' + name + '") || ' + getter_match + ', TEXT("AutoBind field getter signature conflict: ' + field['canonicalName'] + '"));',
                                  '            if (!' + getter_match + ') {',
                                  '                FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + getter + '", [](const ' + receiver + ' Value) -> ' + native + ' { return ' + member + ('->GetPropertyValue_InContainer(Value)' if protected_bool else '') + '; });',
                                  '                FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);',
                                  '            } else {',
                                  '                ' + conditional_skip_statement(field, 'existing-native-field-accessor-or-write-policy'),
                                  '            }']
                    if 'set' in accessors:
                        writable = ('!NativeProperty->HasAnyPropertyFlags(CPF_EditConst | CPF_BlueprintReadOnly) && '
                                    if field.get('reflectionKind') == 'UPROPERTY' else '')
                        setter_match = helper + '_FieldSetter(Engine, Type, "Set' + name + '", "void", {"' + result + '"}, false)'
                        lines += ['            checkf(!AutoBindHasFieldAccessorName(Type, "Set' + name + '") || ' + setter_match + ', TEXT("AutoBind field setter signature conflict: ' + field['canonicalName'] + '"));',
                                  '            if (' + writable + '!' + setter_match + ') {',
                                  '                FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + setter + '", [](' + receiver + ' Value, ' + native + ' Input) { ' + (member + '->SetPropertyValue_InContainer(Value, Input)' if protected_bool else member + ' = Input') + '; });',
                                  '                FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);',
                                  '            } else {',
                                  '                ' + conditional_skip_statement(field, 'existing-native-field-accessor-or-write-policy'),
                                  '            }']
                    lines += ['        } else {',
                              '            ' + conditional_skip_statement(field, 'existing-native-property-or-accessor'),
                              '        }', '    }']
                    if guard:
                        lines.append('#endif')
                    lines[field_start:] = protect_registration(field, lines[field_start:], runtime_types)
                    entry = expectations.capture(field, lines[field_start:])
                    if entry:
                        if manual_override:
                            entry['manualOverride'] = manual_override
                        registration_ledger[entry['id']] = entry
                lines += ['});']
                continue
            if batch[0].get("reason") == dual_backend.RULE:
                lines += dual_backend.render(batch, report.get("runtimeTypeDirectory", {}).get("fileSha256"), target_guard,
                                             getattr(args, 'project_family', 'Standalone'))
                by_id = {mc.identity(s): s for s in batch}
                for entry in dual_backend.plan(batch)['entries']:
                    registration_ledger[entry['id']] = dict(
                        expectations.declaration(by_id[entry['id']], entry['declaration']), cppFunctionId=entry['id'])
                continue
            if batch[0].get('reason') == 'audited-gas-endtime-duration-output-query':
                lines += ['#include <initializer_list>', '#include "AbilitySystemComponent.h"']
                for line in HAS_METHOD_SOURCE:
                    line = line.replace('AutoBindHasMethod', helper + '_GasEndDuration')
                    line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                    line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                        '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                    line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                    line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                        'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                    line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                        'ActualParameterTypeId == ExpectedParameterTypeId && (ParameterIndex == 1 ? (ActualFlags == 0 || ActualFlags == (asTM_INREF | asTM_CONST)) : ActualFlags == asTM_INOUTREF);')
                    lines.append(line)
            if batch[0].get('reason') == 'audited-gas-spec-float-output-query':
                lines += ['#include \"GameplayEffect.h\"']
            if batch[0].get('reason') == 'audited-mapping-const-reference-mutation':
                lines += ['#include <initializer_list>', '#include "UserSettings/EnhancedInputUserSettings.h"']
                for line in HAS_METHOD_SOURCE:
                    line = line.replace('AutoBindHasMethod', helper + '_MappingInput')
                    line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                    line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                        '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                    line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                    line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                        'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                    line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                        'ActualParameterTypeId == ExpectedParameterTypeId && (ActualFlags == 0 || ActualFlags == (asTM_INREF | asTM_CONST));')
                    lines.append(line)
            if batch[0].get('reason') == 'registered-value-native-equality':
                lines += ['#include <type_traits>', '#include "UObject/Class.h"']
                lines += ['#include "' + h + '"' for h in sorted({public_header_include(s['headerPath']) for s in batch})]
            if batch[0].get('reason') == 'registered-object-owned-string-bool-query':
                lines += ['#include <initializer_list>']
                lines += ['#include "' + h + '"' for h in sorted({public_header_include(s['headerPath']) for s in batch})]
                for line in HAS_METHOD_SOURCE:
                    line = line.replace('AutoBindHasMethod', helper + '_StringInput')
                    line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                    line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                        '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                    line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                    line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                        'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                    line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                        'ActualParameterTypeId == ExpectedParameterTypeId && (ActualFlags == 0 || ActualFlags == (asTM_INREF | asTM_CONST));')
                    lines.append(line)
            if batch[0].get('reason') == 'registered-gas-object-int-bool-query':
                lines += ['#include <initializer_list>']
                lines += ['#include "' + h + '"' for h in sorted({public_header_include(s['headerPath']) for s in batch})]
                for line in HAS_METHOD_SOURCE:
                    line = line.replace('AutoBindHasMethod', helper + '_GasIntBool')
                    line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                    line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                        '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                    line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                    line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                        'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                    line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                        'ActualParameterTypeId == ExpectedParameterTypeId && ActualFlags == 0;')
                    lines.append(line)
            if batch[0].get('reason') == 'registered-owned-value-const-bool-query' and not owned_value_helpers_emitted:
                lines += ['#include <type_traits>',
                          '#include "UObject/Class.h"',
                          'static bool ' + helper + '_OwnedStructLifecycle(asIScriptEngine* Engine, const char* Declaration,',
                          '                                                       const UScriptStruct* NativeStruct, bool bNeedsCopy) {',
                          '    auto* Type = Engine->GetTypeInfoByDecl(Declaration);',
                          '    if (!Type || !NativeStruct || (Type->GetFlags() & asOBJ_VALUE) == 0',
                          '        || (Type->GetFlags() & (asOBJ_REF | asOBJ_SCRIPT_OBJECT)) != 0',
                          '        || Type->GetUserData() != NativeStruct) return false;',
                          '    if (!bNeedsCopy) return true;',
                          '    bool bCanCopy = (Type->GetFlags() & asOBJ_POD) != 0;',
                          '    bool bCanDestruct = bCanCopy;',
                          '    for (asUINT Index = 0; Index < Type->GetBehaviourCount(); ++Index) {',
                          '        asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;',
                          '        auto* Function = Type->GetBehaviourByIndex(Index, &Behaviour);',
                          '        if (!Function || Function->GetReturnTypeId() != asTYPEID_VOID) continue;',
                          '        if (Behaviour == asBEHAVE_DESTRUCT && Function->GetParamCount() == 0) bCanDestruct = true;',
                          '        if (Behaviour != asBEHAVE_CONSTRUCT || Function->GetParamCount() != 1) continue;',
                          '        int ParameterTypeId = -1; asDWORD Flags = 0;',
                          '        if (Function->GetParam(0, &ParameterTypeId, &Flags) >= 0',
                          '            && ParameterTypeId == Type->GetTypeId()',
                          '            && (Flags == (asTM_INREF | asTM_CONST) || Flags == (asTM_INOUTREF | asTM_CONST))) bCanCopy = true;',
                          '    }',
                          '    return bCanCopy && bCanDestruct;',
                          '}']
            if (batch[0].get('reason') in {'registered-gas-object-value-scalar-query', 'audited-gas-active-effect-float-array-query', 'registered-owned-value-const-bool-query'}
                    and (batch[0].get('reason') != 'registered-owned-value-const-bool-query' or not owned_value_helpers_emitted)):
                lines += ['#include <initializer_list>']
                lines += ['#include "' + h + '"' for h in sorted({public_header_include(s['headerPath']) for s in batch})]
                for line in HAS_METHOD_SOURCE:
                    line = line.replace('AutoBindHasMethod', helper + ('_OwnedValuePredicate' if batch[0].get('reason') == 'registered-owned-value-const-bool-query' else '_GasFloatArray' if batch[0].get('reason') == 'audited-gas-active-effect-float-array-query' else '_GasValueScalar'))
                    line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                    line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                        '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                    line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                    line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                        'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                    line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                        'ActualParameterTypeId == ExpectedParameterTypeId && (ActualFlags == 0 || ActualFlags == (asTM_INREF | asTM_CONST));')
                    lines.append(line)
            if batch[0].get('reason') == 'registered-owned-value-const-bool-query':
                owned_value_helpers_emitted = True
            if batch[0].get('reason') in {'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-gas-object-scalar-query'}:
                lines += ['#include <initializer_list>']
                if batch[0].get('reason') == 'registered-object-native-virtual-bool-query':
                    lines += ['#include "AngelscriptType.h"']
                lines += ['#include "' + h + '"' for h in sorted({public_header_include(s['headerPath']) for s in batch})]
                if batch[0].get('reason') not in emitted_batch_helpers:
                    for line in (HAS_METHOD_SOURCE if batch[0].get('reason') == 'registered-gas-object-scalar-query' else REGISTRATION_METHOD_SOURCE):
                        line = line.replace('AutoBindHasMethod', helper + ('_GasScalar' if batch[0].get('reason') == 'registered-gas-object-scalar-query' else '_NativeVirtual' if batch[0].get('reason') == 'registered-object-native-virtual-bool-query' else '_ObjectValue'))
                        line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                        line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                            '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                        lines.append(line)
                    if batch[0].get('reason') == 'registered-object-native-virtual-bool-query':
                        lines += ['static bool ' + helper + '_NativeVirtualInherited(asIScriptEngine* Engine, const UStruct* NativeOwner, const char* Name) {',
                                  '    for (const UStruct* Super = NativeOwner->GetSuperStruct(); Super; Super = Super->GetSuperStruct()) {',
                                  '        const FString NativeName = FString(Super->GetPrefixCPP()) + Super->GetName();',
                                  '        auto* SuperType = Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*NativeName));',
                                  '        if (SuperType && ' + helper + '_NativeVirtual(Engine, SuperType, Name, "bool", {}, true)) return true;',
                                  '    }', '    return false;', '}']
                    emitted_batch_helpers.add(batch[0].get('reason'))
            if batch[0].get('reason') == 'registered-object-native-virtual-call':
                virtual_helper = helper + '_VirtualCall' + str(chunk_index)
                lines += ['#include <initializer_list>', '#include <type_traits>', '#include "AngelscriptType.h"']
                for header in sorted({public_header_include(s['headerPath']) for s in batch}):
                    editor_only = all(target_guard(s) == 'WITH_EDITOR' for s in batch
                                      if public_header_include(s['headerPath']) == header)
                    if editor_only:
                        lines.append('#if WITH_EDITOR')
                    lines.append('#include "' + header + '"')
                    if editor_only:
                        lines.append('#endif')
                for line in REGISTRATION_METHOD_SOURCE:
                    line = line.replace('AutoBindHasMethod', virtual_helper)
                    if batch[0].get('nativeVirtualExtended'):
                        # Reference modifiers never make an already registered same-typed call distinct.
                        lines.append(line)
                        continue
                    line = line.replace('if (!Function ||', 'asDWORD ReturnFlags = 0;\n            if (!Function ||')
                    line = line.replace('Function->GetReturnTypeId() != ExpectedReturnTypeId',
                                        '(Function->GetReturnTypeId(&ReturnFlags) != ExpectedReturnTypeId || ReturnFlags != 0)')
                    line = line.replace('int ActualParameterTypeId = -1;', 'int ActualParameterTypeId = -1; asDWORD ActualFlags = 0;')
                    line = line.replace('GetParam(ParameterIndex++, &ActualParameterTypeId)',
                                        'GetParam(ParameterIndex++, &ActualParameterTypeId, &ActualFlags)')
                    line = line.replace('ActualParameterTypeId == ExpectedParameterTypeId;',
                                        'ActualParameterTypeId == ExpectedParameterTypeId && (ActualFlags == 0 || ActualFlags == asTM_CONST || ActualFlags == (asTM_INREF | asTM_CONST) || ActualFlags == (asTM_INOUTREF | asTM_CONST));')
                    lines.append(line)
                lines += ['static bool ' + virtual_helper + '_Inherited(asIScriptEngine* Engine, const UStruct* NativeOwner, const char* Name,',
                          '    const char* Result, std::initializer_list<const char*> Parameters, bool bReadOnly) {',
                          '    for (const UStruct* Super = NativeOwner->GetSuperStruct(); Super; Super = Super->GetSuperStruct()) {',
                          '        const FString NativeName = FString(Super->GetPrefixCPP()) + Super->GetName();',
                          '        auto* SuperType = Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*NativeName));',
                          '        if (SuperType && ' + virtual_helper + '(Engine, SuperType, Name, Result, Parameters, bReadOnly)) return true;',
                          '    }', '    return false;', '}']
            peer_tables = {}
            if batch[0].get('reason') in virtual_reasons:
                planned_helper = helper + '_PlannedAncestor' + str(chunk_index)
                lines += ['#include "AngelscriptType.h"',
                          'static bool ' + planned_helper + '(asIScriptEngine* Engine, const UStruct* NativeOwner, const char* Candidate) {',
                          '    auto* Type = Engine->GetTypeInfoByDecl(Candidate);',
                          '    const UClass* NativeCandidate = Type ? FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() : nullptr;',
                          '    for (const UStruct* Super = NativeOwner->GetSuperStruct(); Super; Super = Super->GetSuperStruct()) {',
                          '        if (NativeCandidate && Super == NativeCandidate) return true;',
                          '    }', '    return false;', '}']
                if batch[0].get('nativeVirtualExtended'):
                    # The published rows spell every other planned owner of their slot inside each row's guard, which grows
                    # with the square of the owner count and nests one bracket per owner. The extended rows test the same
                    # owners from one table per slot: the same OR over the same checks, in the same order.
                    slot_rows = {}
                    for row in batch:
                        slot_rows.setdefault(virtual_signature(row), []).append(row)
                    for position, (slot, rows) in enumerate(sorted(slot_rows.items(), key=lambda item: mc.identity(item[1][0]))):
                        peers = sorted(planned_virtuals[slot], key=mc.identity)
                        if len({peer['owner'] for peer in peers}) < 2:
                            continue
                        peer_tables[slot] = table_helper = helper + '_PlannedPeers' + str(chunk_index) + '_' + str(position)
                        row_guards = {target_guard(row) for row in rows}
                        table_guard = row_guards.pop() if len(row_guards) == 1 else None
                        if table_guard:
                            lines.append('#if ' + table_guard)
                        lines += ['static bool ' + table_helper + '(const AngelscriptAutoBind::FAutoBindRegistry& Registry, asIScriptEngine* Engine, const UStruct* NativeOwner) {',
                                  '    static const struct { const TCHAR* Module; const char* Owner; } Peers[] = {']
                        for peer in peers:
                            peer_guard = target_guard(peer)
                            if peer_guard:
                                lines.append('#if ' + peer_guard)
                            lines.append('        { TEXT("' + peer['declaringModule'] + '"), "' + peer['owner'] + '" },')
                            if peer_guard:
                                lines.append('#endif')
                        lines += ['    };',
                                  '    for (const auto& Peer : Peers) {',
                                  '        if (Registry.GetModuleMode(FName(Peer.Module)) == AngelscriptAutoBind::EAutoBindModuleMode::Direct',
                                  '            && ' + planned_helper + '(Engine, NativeOwner, Peer.Owner)) return true;',
                                  '    }', '    return false;', '}']
                        if table_guard:
                            lines.append('#endif')
            if batch[0].get('reason') == 'registered-const-object-handle-query':
                lines += ['static bool ' + helper + '_ConstObjectGetter(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') == 'audited-input-action-settings-object-handle':
                lines += ['#include "InputAction.h"', '#include "PlayerMappableKeySettings.h"']
            if batch[0].get('reason') == 'audited-center-extents-alias-out-adapter':
                lines += ['#include "Math/Box2D.h"', '#include "Math/IntRect.h"']
            if batch[0].get('reason') == 'audited-constraint-target-detached-copy':
                lines += ['#include "PhysicsEngine/ConstraintInstance.h"',
                          'static bool ' + helper + '_ConstraintGetter(asITypeInfo* Type, const char* Name, bool bReadOnly) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() == bReadOnly && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') == 'audited-action-instance-object-array-copy':
                lines += ['#include "InputAction.h"', '#include "InputTriggers.h"', '#include "InputModifiers.h"',
                          'static bool ' + helper + '_ActionInstanceArrayGetter(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') in {'registered-owned-array-query', 'registered-owned-value-copy-query', 'registered-value-constructor'}:
                lines += ['#include "AngelscriptType.h"', '#include <type_traits>',
                          '#include "UObject/Class.h"']
                if batch[0].get('reason') != 'registered-value-constructor':
                    lines += ['#include "' + h + '"' for h in sorted({public_header_include(s['headerPath']) for s in batch})]
            if batch[0].get('reason') == 'audited-enhancedinput-mapping-array-copy':
                lines += ['#include "InputMappingContext.h"',
                          'static bool ' + helper + '_MappingArrayGetter(asIScriptEngine* Engine, asITypeInfo* Type, const char* Name, bool bProfile) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (!Method || !Method->IsReadOnly() || Method->GetParamCount() != (bProfile ? 1u : 0u)',
                          '                || FCStringAnsi::Strcmp(Method->GetName(), Name) != 0) continue;',
                          '            if (!bProfile) return true;',
                          '            int TypeId = -1; asDWORD Flags = 0;',
                          '            if (Method->GetParam(0, &TypeId, &Flags) >= 0 && TypeId == Engine->GetTypeIdByDecl("FString")',
                          '                && (Flags == 0 || Flags == (asTM_INREF | asTM_CONST))) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') == 'audited-slate-icon-detached-copy':
                lines += ['#include "Textures/SlateIcon.h"',
                          'static bool ' + helper + '_SlateIconGetter(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') == 'audited-player-mapping-detached-copy':
                lines += ['#include "UserSettings/EnhancedInputUserSettings.h"',
                          'static bool ' + helper + '_PlayerMappingGetter(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') == 'audited-mapping-value-detached-copy':
                lines += ['#include "EnhancedActionKeyMapping.h"', '#include "UserSettings/EnhancedInputUserSettings.h"',
                          'static bool ' + helper + '_MappingValueCopyGetter(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') == 'audited-motion-vector-detached-copy':
                lines += ['#include "Input/Events.h"',
                          'static bool ' + helper + '_MotionGetter(asITypeInfo* Type, const char* Name) {',
                          '    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {',
                          '        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {',
                          '            auto* Method = Current->GetMethodByIndex(I);',
                          '            if (Method && Method->IsReadOnly() && Method->GetParamCount() == 0',
                          '                && FCStringAnsi::Strcmp(Method->GetName(), Name) == 0) return true;',
                          '        }', '    }', '    return false;', '}']
            if batch[0].get('reason') in {'registered-value-constructor', 'registered-value-native-operator'}:
                lines += ['#include "AngelscriptType.h"']
                lines += registration_header_lines(batch, {public_header_include(s['headerPath']) for s in batch})
            always_on = all(mc.identity(s) in default_ids for s in batch)
            lines += ['AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AutoBindValueQueries_' + str(chunk_index) + '(',
                      '    (int32)FAngelscriptBinds::EOrder::Late + ' + str(order) + ', [] {',
                      '    using namespace AngelscriptAutoBind;',
                      '    const auto& Registry = FAutoBindRegistry::Get();',
                      ] + ([] if always_on else ['    if (!Registry.IsEnabled()) return;']) + [
                      '    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();']
            for s in batch:
                binding_start = len(lines)
                guard = target_guard(s)
                if guard:
                    lines.append('#if ' + guard)
                if s.get('reason') == 'registered-value-native-operator':
                    shape = mc.registered_value_operator(s, runtime_types,
                        set(report.get('runtimeTypeDirectory', {}).get('ownedValueTypeNames', [])))
                    if not shape:
                        raise ValueError('invalid native value operator: ' + mc.identity(s))
                    owner, name = shape['owner'], shape['name']
                    result = script_return_type(s, owner, runtime_types)
                    params = shape['parameters']
                    script_params = ', '.join(
                        ('const ' + script_type(p['type'], owner, runtime_types) + '&in '
                         if p['type'].get('reference') else script_type(p['type'], owner, runtime_types) + ' ')
                        + 'Arg' + str(i) for i, p in enumerate(params))
                    signature = result + ' ' + name + '(' + script_params + ') const'
                    native_result = native_cpp_type(s['returnType'], owner, cpp_type_names)
                    native_params = ', '.join(native_cpp_type(p['type'], owner, cpp_type_names)
                                              for p in s['parameters'])
                    pointer = native_result + (' (' + owner + '::*)(' + native_params + ') const'
                                              if shape['member'] else ' (*)(' + native_params + ')')
                    address = 'static_cast<FAutoBindOperatorPointer>(&' + s['canonicalName'] + ')'
                    inputs = ['const ' + owner + '& Value'] + [
                        native_cpp_type(p['type'], owner, cpp_type_names) + ' Arg' + str(i)
                        for i, p in enumerate(params)]
                    call_args = ', '.join('Arg' + str(i) for i in range(len(params)))
                    call = ('(Value.*Native)(' + call_args + ')' if shape['member']
                            else 'Value ' + s['canonicalName'].rsplit('::', 1)[-1].removeprefix('operator') + ' Arg0')
                    lines += ['    if (Registry.GetModuleMode(FName(TEXT("' + s['declaringModule'] + '"))) == EAutoBindModuleMode::Direct) {',
                              '        auto* Type = Engine->GetTypeInfoByDecl("' + owner + '");',
                              '        bool bExistingOperator = false;',
                              '        if (Type) for (asUINT I = 0; I < Type->GetMethodCount(); ++I) {',
                              '            auto* Method = Type->GetMethodByIndex(I);',
                              '            if (!Method || FCStringAnsi::Strcmp(Method->GetName(), "' + name + '") != 0 || Method->GetParamCount() != 1) continue;',
                              '            int ParameterType = -1; Method->GetParam(0, &ParameterType);',
                              '            bExistingOperator |= ParameterType == Engine->GetTypeIdByDecl("' + script_type(params[0]['type'], owner, runtime_types) + '");',
                              '        }',
                              '        if (Type && !bExistingOperator) {',
                              '            const auto Usage = FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId());',
                              '            checkf((Type->GetFlags() & asOBJ_VALUE) && Type->GetUserData() == ' + owner + '::StaticStruct() && Usage.CanCopy() && Usage.CanDestruct(), TEXT("AutoBind operator requires native owning value lifecycle"));',
                              '            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature + '", [](' + ', '.join(inputs) + ') -> ' + native_result + ' {',
                              ] + (['                using FAutoBindOperatorPointer = ' + pointer + ';',
                                    '                constexpr auto Native = ' + address + ';'] if shape['member'] else []) + [
                              '                return ' + call + ';',
                              '            });', '        } else if (Type && bExistingOperator) {',
                              '            ' + conditional_skip_statement(s, 'existing-native-operator-signature'),
                              '        }', '    }']
                    if guard:
                        lines.append('#endif')
                    entry = expectations.capture(s, lines[binding_start:])
                    if entry:
                        registration_ledger[entry['id']] = entry
                        if shape['member']:
                            lines[binding_start:] = expectations.annotate_cpp_function(entry, s, lines[binding_start:])
                    continue
                if s.get('reason') == 'registered-value-constructor':
                    owner = s['owner']
                    params = s['parameters']
                    script_params = ', '.join(
                        ('const ' + script_type(p['type'], owner, runtime_types) + '&in '
                         if p['type'].get('reference') else script_type(p['type'], owner, runtime_types) + ' ')
                        + 'Arg' + str(i) for i, p in enumerate(params))
                    inputs = [native_cpp_type(p['type'], owner, cpp_type_names) + ' Arg' + str(i)
                              for i, p in enumerate(params)]
                    types = ', '.join('"' + script_type(p['type'], owner, runtime_types) + '"' for p in params)
                    native_types = ', '.join(native_cpp_type(p['type'], owner, cpp_type_names) for p in params)
                    lines += ['    if (Registry.GetModuleMode(FName(TEXT("' + s['declaringModule'] + '"))) == EAutoBindModuleMode::Direct) {',
                              '        auto* Type = Engine->GetTypeInfoByDecl("' + owner + '");',
                              '        checkf(Type && (Type->GetFlags() & asOBJ_VALUE) && Type->GetUserData() == ' + owner + '::StaticStruct(), TEXT("AutoBind constructor native value identity mismatch"));',
                              '        static_assert(!std::is_abstract<' + owner + '>::value && std::is_copy_constructible<' + owner + '>::value && std::is_destructible<' + owner + '>::value, "AutoBind constructor requires native owning value lifecycle");',
                              '        static_assert(std::is_constructible<' + owner + ', ' + native_types + '>::value, "AutoBind constructor must be publicly constructible");',
                              '        const auto Usage = FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId());',
                              '        checkf(Usage.IsValid() && Usage.CanCopy() && Usage.CanDestruct(), TEXT("AutoBind constructor requires Runtime copy/destruction"));',
                              '        if (!' + helper + '_HasConstructor(Engine, Type, {' + types + '})) {']
                    for p in params:
                        name = mc.base_type(p['type'])
                        if name in mc.SCALARS:
                            continue
                        script = script_type(p['type'], owner, runtime_types)
                        if p['type'].get('pointer'):
                            lines += ['            checkf(FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + script + '")).GetClass() == ' + name + '::StaticClass(), TEXT("AutoBind constructor object input identity mismatch"));']
                        else:
                            lines += ['            checkf(FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + script + '")).CanCopy() && FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + script + '")).CanDestruct(), TEXT("AutoBind constructor input lifecycle rejected"));']
                            if name not in {'FString', 'FName'}:
                                lines += ['            checkf(Engine->GetTypeInfoByDecl("' + script + '")->GetUserData() == ' + name + '::StaticStruct(), TEXT("AutoBind constructor value input identity mismatch"));']
                    lines += ['            FAngelscriptBinds::ExistingClass("' + owner + '").Constructor("void f(' + script_params + ')", [](' + ', '.join([owner + '* Address'] + inputs) + ') { new(Address) ' + owner + '(' + ', '.join('Arg' + str(i) for i in range(len(params))) + '); });',
                              '        } else {', '            ' + conditional_skip_statement(s, 'existing-native-constructor-signature'),
                              '        }', '    }']
                    if guard:
                        lines.append('#endif')
                    entry = expectations.capture(s, lines[binding_start:])
                    if entry:
                        registration_ledger[entry['id']] = entry
                    continue
                owner, _, name = s['canonicalName'].rpartition('::')
                result = script_return_type(s, owner, runtime_types)
                cpp_result = native_cpp_type(s['returnType'], owner, cpp_type_names)
                parameters = s['parameters']
                script_parameters = ', '.join(
                    ('const ' + script_type(p['type'], owner, runtime_types) + '&in '
                     if p['type'].get('reference') else script_type(p['type'], owner, runtime_types) + ' ')
                    + (p.get('name') or 'Arg' + str(index)) for index, p in enumerate(parameters)
                    if s.get('reason') != 'audited-center-extents-alias-out-adapter')
                native_parameters = ', '.join(native_cpp_type(p['type'], owner, cpp_type_names) for p in parameters)
                qualifier = ' const' if s.get('constMethod') else ''
                signature = result + ' ' + name + '(' + script_parameters + ')' + qualifier
                if s.get('reason') == 'audited-gas-spec-float-output-query':
                    signature = 'bool ' + name + '(float32&inout ' + (parameters[0].get('name') or 'Output') + ') const'
                if s.get('reason') == 'registered-value-native-equality':
                    signature = 'bool opEquals(const ' + owner + '&in Other) const'
                if s.get('reason') == 'audited-center-extents-alias-out-adapter':
                    owner, output_type, _, _, _ = mc.CENTER_EXTENTS_ALIAS_ADAPTERS[s['canonicalName']]
                    signature = 'void GetCenterAndExtents(' + output_type + '&out Center, ' + output_type + '&out Extents) const'
                if always_on or s.get('reason') == 'audited-center-extents-alias-out-adapter':
                    lines.append('    {')
                else:
                    lines.append('    if (Registry.GetModuleMode(FName(TEXT("' + s['declaringModule']
                                 + '"))) == EAutoBindModuleMode::Direct) {')
                lines.append('        auto* Type = Engine->GetTypeInfoByDecl("' + owner + '");')
                lines.append('        checkf(Type, TEXT("AutoBind value query owner must already be registered"));')
                if s.get('reason') in {'known-value-scalar-argument-const-query', 'known-value-zero-argument-mutation',
                                       'known-value-scalar-argument-mutation', 'known-value-scalar-argument-mutable-result',
                                       'known-value-int-enum-argument-mutation', 'audited-builtin-attribute-const-reference-mutation', 'known-value-fname-argument-method', 'audited-constraint-two-scalar-mutation', 'audited-constraint-soft-limit-mutation'}:
                    parameter_types = ', '.join('"' + script_type(p['type'], owner, runtime_types) + '"'
                                                for p in parameters)
                    selected_helper = (helper + '_BorrowedInput' if s.get('reason') == 'audited-builtin-attribute-const-reference-mutation' else helper + '_NameValue' if s.get('reason') in {'known-value-fname-argument-method', 'audited-constraint-two-scalar-mutation', 'audited-constraint-soft-limit-mutation'} else helper)
                    method_guard = selected_helper + '(Engine, Type, "' + name + '", "' + result \
                        + '", {' + parameter_types + '}, ' + ('true' if s.get('constMethod') else 'false') + ')'
                else:
                    parameter_types = ', '.join('"' + script_type(p['type'], owner, runtime_types) + '"' for p in parameters) if s.get('reason') != 'audited-center-extents-alias-out-adapter' else ''
                    method_guard = helper + '_Identity(Engine, Type, "' + ('opEquals' if s.get('reason') == 'registered-value-native-equality' else name) + '", "' + result + '", {' + parameter_types + '}, ' + ('true' if s.get('constMethod') else 'false') + ')'
                if s.get('reason') == 'audited-center-extents-alias-out-adapter':
                    method_guard = 'Type->GetMethodByDecl("' + signature + '")'
                if s.get('reason') == 'audited-mapping-const-reference-mutation':
                    method_guard = helper + '_MappingInput(Engine, Type, \"' + name + '\", \"void\", {\"' + script_type(parameters[0]['type'], owner, runtime_types) + '\"}, false)'
                if s.get('reason') == 'registered-object-owned-string-bool-query':
                    method_guard = helper + '_StringInput(Engine, Type, "' + name + '", "bool", {"FString"}, true)'
                if s.get('reason') in {'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-gas-object-scalar-query'}:
                    method_guard = helper + ('_GasScalar' if s.get('reason') == 'registered-gas-object-scalar-query' else '_NativeVirtual' if s.get('reason') == 'registered-object-native-virtual-bool-query' else '_ObjectValue') + '(Engine, Type, "' + name + '", "' + result + '", {}, true)'
                if s.get('reason') == 'registered-object-native-virtual-bool-query':
                    method_guard = '(' + method_guard + ' || ' + helper + '_NativeVirtualInherited(Engine, ' + owner + '::StaticClass(), "' + name + '"))'
                if s.get('reason') == 'registered-object-native-virtual-call':
                    if s.get('nativeVirtualExtended'):
                        # Value-type references stay references; real parameter names document in/out intent.
                        reference_arguments = virtual_reference_arguments(s)
                        script_parameters = ', '.join(
                            extended_virtual_script_parameter(i, p, reference_arguments, owner, runtime_types) + ' ' + parameter_name
                            for i, (p, parameter_name) in enumerate(zip(parameters, script_parameter_names(s))))
                    else:
                        # Lambda arguments own copies, including native const-ref inputs.
                        script_parameters = ', '.join(virtual_call_script_type(p['type'], owner, runtime_types) + ' Arg' + str(i)
                                                      for i, p in enumerate(parameters))
                    signature = result + ' ' + name + '(' + script_parameters + ')' + qualifier
                    parameter_types = ', '.join('"' + virtual_call_script_type(p['type'], owner, runtime_types) + '"' for p in parameters)
                    arguments = '"' + name + '", "' + result + '", {' + parameter_types + '}, ' + ('true' if s.get('constMethod') else 'false')
                    method_guard = '(' + virtual_helper + '(Engine, Type, ' + arguments + ') || ' + virtual_helper + '_Inherited(Engine, ' + owner + '::StaticClass(), ' + arguments + '))'
                if s.get('reason') in virtual_reasons:
                    method_guard = '(' + reserved[(owner, name)] + ' || ' + method_guard + ')'
                    peers = sorted(planned_virtuals[virtual_signature(s)], key=mc.identity)
                    if virtual_signature(s) in peer_tables:
                        # Self is in the table; an owner is never its own ancestor, so it never matches.
                        peers = []
                        method_guard = ('(' + method_guard + ' || ' + peer_tables[virtual_signature(s)]
                                        + '(Registry, Engine, ' + owner + '::StaticClass()))')
                    for peer in peers:
                        if peer['owner'] == owner:
                            continue
                        planned = ('(Registry.GetModuleMode(FName(TEXT("' + peer['declaringModule']
                                   + '"))) == EAutoBindModuleMode::Direct && ' + planned_helper
                                   + '(Engine, ' + owner + '::StaticClass(), "' + peer['owner'] + '"))')
                        if target_guard(peer) and not target_guard(s):
                            planned = '(\n#if WITH_EDITOR\n' + planned + ' ||\n#endif\nfalse)'
                        method_guard = '(' + method_guard + ' || ' + planned + ')'
                if s.get('reason') == 'registered-gas-object-int-bool-query':
                    method_guard = helper + '_GasIntBool(Engine, Type, "' + name + '", "bool", {"int"}, true)'
                if s.get('reason') in {'registered-gas-object-value-scalar-query', 'audited-gas-active-effect-float-array-query', 'registered-owned-value-const-bool-query'}:
                    input_type = (mc.owned_value_const_bool_input(s) if s.get('reason') == 'registered-owned-value-const-bool-query' else mc.gas_query_input_type(s))
                    signature = result + ' ' + name + '(' + input_type + ' Input) const'
                    method_guard = helper + ('_OwnedValuePredicate' if s.get('reason') == 'registered-owned-value-const-bool-query' else '_GasFloatArray' if s.get('reason') == 'audited-gas-active-effect-float-array-query' else '_GasValueScalar') + '(Engine, Type, "' + name + '", "' + result + '", {"' + input_type + '"}, true)'
                if s.get('reason') == 'audited-gas-endtime-duration-output-query':
                    signature = 'bool ' + name + '(FGameplayEffectQuery Input, float32&inout EndTime, float32&inout Duration) const'
                    method_guard = helper + '_GasEndDuration(Engine, Type, "' + name + '", "bool", {"FGameplayEffectQuery", "float32", "float32"}, true)'
                if s.get('reason') == 'registered-const-object-handle-query':
                    result = 'const ' + mc.const_object_handle_result(s['returnType']) + '*'
                    method_guard = helper + '_ConstObjectGetter(Type, \"' + name + '\")'
                if s.get('reason') == 'audited-input-action-settings-object-handle':
                    result = 'UPlayerMappableKeySettings*'
                    signature = 'UPlayerMappableKeySettings GetPlayerMappableKeySettings() const'
                    method_guard = 'Type->GetMethodByDecl("' + signature + '")'
                if s.get('reason') == 'audited-action-instance-object-array-copy':
                    result = 'TArray<' + mc.ACTION_INSTANCE_ARRAY_GETTERS[name] + '*>'
                    signature = 'TArray<' + mc.ACTION_INSTANCE_ARRAY_GETTERS[name] + '> ' + name + '() const'
                    method_guard = helper + '_ActionInstanceArrayGetter(Type, "' + name + '")'
                if s.get('reason') == 'registered-owned-value-copy-query':
                    result = mc.base_type(s['returnType'])
                    signature = result + ' ' + name + '() const'
                    method_guard = helper + '_OwnedValueCopyGetter(Type, "' + name + '")'
                if s.get('reason') == 'registered-owned-array-query':
                    element = mc.owned_array_element(s)
                    result = 'TArray<' + element + '>'
                    signature = script_return_type(s, owner, runtime_types) + ' ' + name + '() const'
                    method_guard = 'Type->GetMethodByDecl("' + signature + '")'
                if s.get('reason') == 'audited-enhancedinput-mapping-array-copy':
                    result = 'TArray<FEnhancedActionKeyMapping>'
                    signature = result + ' ' + name + '(' + script_parameters + ') const'
                    method_guard = helper + '_MappingArrayGetter(Engine, Type, \"' + name + '\", ' + ('true' if parameters else 'false') + ')'
                if s.get('reason') == 'audited-slate-icon-detached-copy':
                    result = 'FName'
                    signature = 'FName ' + name + '() const'
                    method_guard = helper + '_SlateIconGetter(Type, \"' + name + '\")'
                if s.get('reason') == 'audited-mapping-value-detached-copy':
                    result = mc.MAPPING_VALUE_COPY_GETTERS[s['canonicalName']][0]
                    signature = result + ' ' + name + '() const'
                    method_guard = helper + '_MappingValueCopyGetter(Type, \"' + name + '\")'
                if s.get('reason') == 'audited-player-mapping-detached-copy':
                    result = mc.PLAYER_MAPPING_GETTERS[name]
                    signature = result + ' ' + name + '() const'
                    method_guard = helper + '_PlayerMappingGetter(Type, \"' + name + '\")'
                if s.get('reason') == 'audited-motion-vector-detached-copy':
                    method_guard = helper + '_MotionGetter(Type, \"' + name + '\")'
                if s.get('reason') == 'audited-constraint-target-detached-copy':
                    method_guard = helper + '_ConstraintGetter(Type, \"' + name + '\", ' + ('true' if s.get('constMethod') else 'false') + ')'
                lines.append('        if (!' + method_guard + ') {')
                if s.get('reason') == 'registered-owned-value-const-bool-query':
                    input_type = mc.owned_value_const_bool_input(s)
                    lines += ['            static_assert(std::is_copy_constructible<' + input_type + '>::value',
                              '                && std::is_destructible<' + input_type + '>::value, "AutoBind input requires native copy/destruction");',
                              '            if (!' + helper + '_OwnedStructLifecycle(Engine, "' + owner + '", ' + owner + '::StaticStruct(), false)',
                              '                || !' + helper + '_OwnedStructLifecycle(Engine, "' + input_type + '", ' + input_type + '::StaticStruct(), true)) {',
                              '                UE_LOG(LogTemp, Error, TEXT("AutoBind owned value lifecycle rejected: '
                              + s['canonicalName'] + ' (' + input_type + ')"));',
                              '            } else {']

                if s.get('reason') == 'audited-center-extents-alias-out-adapter':
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '& Value, ' + output_type + '& Center, ' + output_type
                                 + '& Extents) { Value.GetCenterAndExtents(Center, Extents); });')
                elif s.get('reason') == 'audited-gas-endtime-duration-output-query':
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '* Value, FGameplayEffectQuery Input, float& EndTime, float& Duration) -> bool { return Value->' + name + '(Input, EndTime, Duration); });')
                elif s.get('reason') == 'audited-gas-spec-float-output-query':
                    pointer = 'bool (' + owner + '::*)(float&) const'
                    address = 'static_cast<FAutoBindOutputPointer>(&' + owner + '::' + name + ')'
                    lines += ['            using FAutoBindOutputPointer = ' + pointer + ';',
                              '            FAngelscriptBinds::ExistingClass(\"' + owner + '\").Method(\"' + signature
                              + '\", FASBindFunctionPointers::GetThunk<FAutoBindOutputPointer, ' + address + '>(' + address + '));']
                elif s.get('reason') == 'registered-value-native-equality':
                    if owner in set(report.get('runtimeTypeDirectory', {}).get('ownedValueTypeNames', [])):
                        lines += ['            if constexpr (TIsPODType<' + owner + '>::Value || TStructOpsTypeTraits<' + owner + '>::WithCopy) {',
                                  '            static_assert(std::is_copy_constructible<' + owner + '>::value && std::is_destructible<' + owner + '>::value, "AutoBind equality requires native value lifecycle");',
                                  '            checkf((Type->GetFlags() & asOBJ_VALUE) != 0 && Type->GetUserData() == ' + owner + '::StaticStruct(), TEXT("AutoBind equality native value identity mismatch"));',
                                  '            bool bCanCopy = (Type->GetFlags() & asOBJ_POD) != 0;',
                                  '            bool bCanDestruct = bCanCopy;',
                                  '            for (asUINT Index = 0; Index < Type->GetBehaviourCount(); ++Index) {',
                                  '                asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;',
                                  '                auto* Function = Type->GetBehaviourByIndex(Index, &Behaviour);',
                                  '                if (!Function || Function->GetReturnTypeId() != asTYPEID_VOID) continue;',
                                  '                if (Behaviour == asBEHAVE_DESTRUCT && Function->GetParamCount() == 0) bCanDestruct = true;',
                                  '                if (Behaviour != asBEHAVE_CONSTRUCT || Function->GetParamCount() != 1) continue;',
                                  '                int ParameterTypeId = -1; asDWORD Flags = 0;',
                                  '                if (Function->GetParam(0, &ParameterTypeId, &Flags) >= 0 && ParameterTypeId == Type->GetTypeId()',
                                  '                    && (Flags == (asTM_INREF | asTM_CONST) || Flags == (asTM_INOUTREF | asTM_CONST))) bCanCopy = true;',
                                  '            }',
                                  '            checkf(bCanCopy && bCanDestruct, TEXT("AutoBind equality script value lifecycle rejected"));']
                    pointer = 'bool (' + owner + '::*)(const ' + owner + '&) const'
                    address = 'static_cast<FAutoBindEqualityPointer>(&' + owner + '::operator==)'
                    lines += ['            using FAutoBindEqualityPointer = ' + pointer + ';',
                              '            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                              + '", FASBindFunctionPointers::GetThunk<FAutoBindEqualityPointer, ' + address + '>(' + address + '));']
                    if owner in set(report.get('runtimeTypeDirectory', {}).get('ownedValueTypeNames', [])):
                        lines += ['            } else {',
                                  '                ' + conditional_skip_statement(s, 'native-struct-copy-disabled'),
                                  '            }']
                elif s.get('reason') == 'registered-gas-object-int-bool-query':
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '* Value, int32 Input) -> bool { return Value->' + name + '(Input); });')
                elif s.get('reason') in {'registered-gas-object-value-scalar-query', 'audited-gas-active-effect-float-array-query', 'registered-owned-value-const-bool-query'}:
                    native_result = native_cpp_type(s['returnType'], owner, runtime_types)
                    input_type = (mc.owned_value_const_bool_input(s) if s.get('reason') == 'registered-owned-value-const-bool-query' else mc.gas_query_input_type(s))
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '* Value, ' + input_type + ' Input) -> ' + native_result
                                 + ' { return Value->' + name + '(Input); });')
                    if s.get('reason') == 'registered-owned-value-const-bool-query':
                        lines.append('            }')

                elif s.get('reason') == 'registered-object-owned-string-bool-query':
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '* Value, const FString& Input) -> bool {')
                    lines += ['                const FString OwnedInput(Input);',
                              '                return Value->' + name + '(OwnedInput);', '            });']
                elif s.get('reason') in {'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-gas-object-scalar-query'}:
                    if s.get('reason') == 'registered-object-native-virtual-bool-query':
                        lines.append('            checkf(FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() == ' + owner + '::StaticClass(), TEXT("AutoBind virtual receiver must match native class"));')
                    native_result = native_cpp_type(s['returnType'], owner, runtime_types) if s.get('reason') == 'registered-gas-object-scalar-query' else result
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '* Value) -> ' + native_result + ' { return Value->' + name + '(); });')
                elif s.get('reason') == 'registered-object-native-virtual-call':
                    lines.append('            checkf(FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() == ' + owner + '::StaticClass(), TEXT("AutoBind virtual receiver must match native class"));')
                    extended_virtual = s.get('nativeVirtualExtended')
                    reference_arguments = virtual_reference_arguments(s)
                    for position, value in enumerate([s['returnType']] + [p['type'] for p in parameters]):
                        if position and str(position - 1) in reference_arguments:
                            continue
                        if mc.base_type(value) in mc.SCALARS or value.get('pointer'):
                            continue
                        native_value = (extended_virtual_cpp_type(value, owner, cpp_type_names) if extended_virtual else
                                        native_cpp_type(dict(canonicalName=mc.base_type(value), sourceSpelling=mc.base_type(value)), owner, cpp_type_names))
                        script_value = script_type(value, owner, runtime_types)
                        lines += ['            static_assert(!std::is_enum<' + native_value + '>::value || sizeof(' + native_value + ') == 1, "Native enum must match Runtime byte ABI");',
                                  '            static_assert(std::is_copy_constructible<' + native_value + '>::value && std::is_destructible<' + native_value + '>::value, "Native virtual value must own its copy");',
                                  '            checkf(FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + script_value + '")).CanCopy() && FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + script_value + '")).CanDestruct(), TEXT("AutoBind virtual value requires Runtime copy/destruct support"));']
                    for position, argument in sorted(reference_arguments.items(), key=lambda item: int(item[0])):
                        lines += reference_storage_check(position, argument,
                            script_type({'canonicalName': argument['native']}, owner, runtime_types), '            ')
                    native_result = (extended_virtual_cpp_type(s['returnType'], owner, cpp_type_names) if extended_virtual
                                     else virtual_call_cpp_type(s['returnType'], owner, cpp_type_names))
                    receiver = ('const ' if s.get('constMethod') else '') + owner + '* Value'
                    inputs = [(native_cpp_type(p['type'], owner, cpp_type_names) if str(i) in reference_arguments
                               else extended_virtual_cpp_type(p['type'], owner, cpp_type_names) if extended_virtual
                               else virtual_call_cpp_type(p['type'], owner, cpp_type_names)) + ' Arg' + str(i)
                              for i, p in enumerate(parameters)]
                    call_arguments = ', '.join('Arg' + str(i) for i in range(len(parameters)))
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](' + ', '.join([receiver] + inputs) + ') -> ' + native_result + ' { return Value->' + name + '(' + call_arguments + '); });')
                elif s.get('reason') == 'registered-const-object-handle-query':
                    unwrap = '.Get()' if 'TObjectPtr' in s['returnType'].get('sourceSpelling', s['returnType']['canonicalName']) else ''
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '& Value) -> ' + result + ' { return Value.' + name + '()' + unwrap + '; });')
                elif s.get('reason') == 'audited-input-action-settings-object-handle':
                    lines.append('            FAngelscriptBinds::ExistingClass("UInputAction").Method("' + signature
                                 + '", [](const UInputAction* Value) -> UPlayerMappableKeySettings* { return Value->GetPlayerMappableKeySettings().Get(); });')
                elif s.get('reason') == 'audited-action-instance-object-array-copy':
                    lines.append('            FAngelscriptBinds::ExistingClass("FInputActionInstance").Method("' + signature
                                 + '", [](const FInputActionInstance& Value) -> ' + result + ' {')
                    lines += ['                const auto& Native = Value.' + name + '();',
                              '                ' + result + ' Snapshot; Snapshot.Reserve(Native.Num());',
                              '                for (const auto& Element : Native) Snapshot.Add(Element.Get());',
                              '                return Snapshot;', '            });']
                elif s.get('reason') == 'registered-owned-value-copy-query':
                    lines += ['            static_assert(std::is_copy_constructible<' + result + '>::value && std::is_destructible<' + result + '>::value, "Native value must own its copy");',
                              '            const auto ResultUsage = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + result + '"));',
                              '            checkf(ResultUsage.IsValid() && ResultUsage.CanConstruct() && ResultUsage.CanCopy() && ResultUsage.CanDestruct(), TEXT("AutoBind value requires Runtime lifecycle support"));',
                              '            checkf(Engine->GetTypeInfoByDecl("' + result + '")->GetUserData() == ' + result + '::StaticStruct(), TEXT("AutoBind result must match native struct"));',
                              '            checkf((Type->GetFlags() & asOBJ_VALUE) != 0 && Type->GetUserData() == ' + owner + '::StaticStruct(), TEXT("AutoBind receiver must match native struct"));']
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const ' + owner + '& Value) -> ' + result + ' { return Value.' + name + '(); });')
                elif s.get('reason') == 'registered-owned-array-query':
                    element = mc.owned_array_element(s)
                    script_element = script_type({'canonicalName': element,
                        'sourceSpelling': element, 'pointer': element.endswith('*')}, owner, runtime_types)
                    script_array = 'TArray<' + script_element + '>'
                    receiver = 'const ' + owner + ('&' if s.get('ownerDeclarationKind') == 'StructDecl' else '*')
                    access = '.' if s.get('ownerDeclarationKind') == 'StructDecl' else '->'
                    lines += ['            static_assert(std::is_copy_constructible<' + element + '>::value && std::is_destructible<' + element + '>::value, "Native array element must own its copy");',
                              '            const auto ArrayUsage = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + script_array + '"));',
                              '            checkf(ArrayUsage.IsValid() && ArrayUsage.SubTypes.Num() == 1 && ArrayUsage.CanConstruct() && ArrayUsage.CanCopy() && ArrayUsage.CanDestruct(), TEXT("AutoBind array requires Runtime element lifecycle support"));']
                    if element.endswith('*'):
                        lines += ['            checkf(ArrayUsage.SubTypes[0].Type->IsObjectPointer() && ArrayUsage.SubTypes[0].GetClass() == ' + script_element + '::StaticClass(), TEXT("AutoBind array object identity must match native class"));']
                    elif element not in mc.SCALARS | {'FString', 'FName'}:
                        lines += ['            checkf(Engine->GetTypeInfoByDecl("' + element + '")->GetUserData() == ' + element + '::StaticStruct(), TEXT("AutoBind array value identity must match native struct"));']
                    if s.get('ownerDeclarationKind') == 'StructDecl':
                        lines += ['            checkf((Type->GetFlags() & asOBJ_VALUE) != 0 && Type->GetUserData() == ' + owner + '::StaticStruct(), TEXT("AutoBind array receiver must match native struct"));']
                    else:
                        lines += ['            checkf(FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() == ' + owner + '::StaticClass(), TEXT("AutoBind array receiver must match native class"));']
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](' + receiver + ' Value) -> ' + result + ' { return Value' + access + name + '(); });')
                elif s.get('reason') == 'audited-enhancedinput-mapping-array-copy':
                    argument = ', const FString& ProfileId' if parameters else ''
                    call = 'ProfileId' if parameters else ''
                    lines.append('            FAngelscriptBinds::ExistingClass(\"UInputMappingContext\").Method(\"' + signature
                                 + '\", [](const UInputMappingContext* Value' + argument + ') -> TArray<FEnhancedActionKeyMapping> { return Value->' + name + '(' + call + '); });')
                elif s.get('reason') == 'audited-slate-icon-detached-copy':
                    lines.append('            FAngelscriptBinds::ExistingClass(\"FSlateIcon\").Method(\"' + signature
                                 + '\", [](const FSlateIcon& Value) -> FName { return Value.' + name + '(); });')
                elif s.get('reason') == 'audited-mapping-value-detached-copy':
                    lines.append('            FAngelscriptBinds::ExistingClass(\"' + owner + '\").Method(\"' + signature
                                 + '\", [](const ' + owner + '& Value) -> ' + result + ' { return Value.' + name + '(); });')
                elif s.get('reason') == 'audited-player-mapping-detached-copy':
                    lines.append('            FAngelscriptBinds::ExistingClass(\"' + owner + '\").Method(\"' + signature
                                 + '\", [](const FPlayerKeyMapping& Value) -> ' + result + ' { return Value.' + name + '(); });')
                elif s.get('reason') == 'audited-constraint-target-detached-copy':
                    receiver = ('const ' if s.get('constMethod') else '') + owner + '&'
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](' + receiver + ' Value) -> ' + result + ' { return Value.' + name + '(); });')
                elif s.get('reason') == 'audited-motion-vector-detached-copy':
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", [](const FMotionEvent& Value) -> FVector { return Value.' + name + '(); });')
                else:
                    lines.append('            FAngelscriptBinds::ExistingClass("' + owner + '").Method("' + signature
                                 + '", METHODPR_NOJIT(' + cpp_result + ', ' + owner + ', ' + name + ', (' + native_parameters + ')' + qualifier + '));')
                protection = ('native-virtual-name-or-signature-reservation' if s.get('reason') in virtual_reasons
                              else 'existing-native-method-signature')
                lines += ['        } else {', '            ' + conditional_skip_statement(s, protection),
                          '        }', '    }']
                if guard:
                    lines.append('#endif')
                lines[binding_start:] = protect_registration(s, lines[binding_start:], runtime_types)
                extended_plan = s.get('nativeVirtualExtended') or {}
                required_storage_types = {
                    argument['native'] for argument in extended_plan.get('arguments', {}).values()
                    if argument.get('storage') == 'registered-value' and argument.get('native')
                }
                headers, unavailable = complete_type_headers(
                    '\n'.join(lines[binding_start:]), report,
                    None if hasattr(args, 'dependency_owners') else getattr(args, 'available_modules', None),
                    (['Editor', 'Game'] if getattr(args, 'project_family', None) == 'Runtime'
                     else ['Editor'] if hasattr(args, 'project_family') else None),
                    required_types=signature_complete_type_references(s), type_index=type_index,
                    required_storage_types=required_storage_types)
                if not unavailable:
                    unavailable = project_support_dependencies(s, args, headers)
                if unavailable:
                    del lines[binding_start:]
                    skipped_bindings.extend(dict(symbol=mc.identity(s), **entry) for entry in unavailable)
                else:
                    required_type_headers.setdefault(mc.identity(s), set()).update(headers)
                    entry = expectations.capture(s, lines[binding_start:])
                    if entry:
                        registration_ledger[entry['id']] = entry
                        if s['reason'] != 'audited-center-extents-alias-out-adapter':
                            lines[binding_start:] = expectations.annotate_cpp_function(entry, s, lines[binding_start:])
            lines += ['});']
        existing_headers = set(re.findall(r'^#include "([^"]+)"$', '\n'.join(lines), re.MULTILINE))
        additional_headers = {header for headers in required_type_headers.values() for header in headers}
        additions = registration_header_lines(symbols, additional_headers - existing_headers, required_type_headers)
        if additions:
            insert_at = 1
            while insert_at < len(lines) and lines[insert_at].startswith('#include '):
                insert_at += 1
            lines[insert_at:insert_at] = additions
        protected = [s for s in symbols if mc.protected_member(s)]
        if protected:
            at = next(i for i, line in enumerate(lines) if line.startswith('AS_FORCE_LINK'))
            headers = {public_header_include(s['headerPath']) for s in protected}
            lines[at:at] = (registration_header_lines(protected, headers)
                           + protected_access_declarations(protected, cpp_type_names))
        lines = registration_failure_guards(lines)
        if collect_skips:
            return lines, skipped_bindings, registration_ledger
        return lines
    # Spill whole existing registration batches, preserving their global names
    # and priorities. The accepted first file remains byte-identical when a new
    # family is the first batch that no longer fits.
    def pack(indexed_batches, shard_index=0):
        packed, current = [], []
        for indexed_batch in indexed_batches:
            candidate = current + [indexed_batch]
            line_count = len(render(candidate, shard_index))
            if current and line_count > 5000:
                packed.append(current)
                current = [indexed_batch]
                line_count = len(render(current, shard_index))
            else:
                current = candidate
            if line_count > 5000:
                raise ValueError('value binding batch exceeds the source file line limit')
        return packed, current

    chunks, current = pack(enumerate(batches))
    chunks.append(current)
    # The extended family is packed after, and never into, the published shards.
    extended_chunks, current = pack(enumerate(extended_batches, start=len(batches)), len(chunks))
    if current:
        extended_chunks.append(current)
    output = pathlib.Path(args.output)
    outputs = [output] + [output.with_name(output.stem + '-shard-%03d' % i + output.suffix)
                          for i in range(1, len(chunks))]
    outputs += [output.with_name(output.stem + '-extended-%03d' % i + output.suffix)
                for i in range(len(extended_chunks))]
    render_results = [render(chunk, index, collect_skips=True) for index, chunk in enumerate(chunks + extended_chunks)]
    rendered = [result[0] for result in render_results]
    args.project_registration_expectations = {key: entry for result in render_results for key, entry in result[2].items()}
    skipped_bindings = list(collision_skips) + declaration_skips + enum_width_skips + [entry for result in render_results for entry in result[1]]
    skipped_ids = {entry['symbol'] for entry in skipped_bindings}
    owned = [s for s in symbols if s.get("reason") == dual_backend.RULE and mc.identity(s) not in skipped_ids]
    if owned:
        header_output = output.with_name("AngelscriptAutoBindOwnedCalls.h")
        if output.parent.name == 'Private' and (output.parent.parent / 'Public').is_dir():
            header_output = output.parent.parent / 'Public' / header_output.name
        header_output.write_text(dual_backend.header(owned, public_header_include, target_guard))
        mc.write(output.with_name("AngelscriptAutoBindOwnedPlan.json"), dual_backend.plan(owned, report.get("runtimeTypeDirectory", {}).get("fileSha256")))
    expected_paths = {path.resolve() for path in outputs}
    for family in ('-shard-*', '-extended-*'):
        for stale in output.parent.glob(output.stem + family + output.suffix):
            if stale.resolve() not in expected_paths:
                stale.unlink()
    for path, lines in zip(outputs, rendered):
        path.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('Emitted %d configured value query wrappers across %d source files'
          % (len(project_symbols) - len(skipped_ids), len(outputs)))
    if hasattr(args, 'project_module'):
        args.project_emitted_identities = {mc.identity(s) for s in project_symbols if mc.identity(s) not in skipped_ids}
    if not hasattr(args, 'project_module'):
        for entry in skipped_bindings:
            print('Skipped project binding ' + entry['symbol'] + ': ' + entry['type'] + ' ' + entry['reason'])
    return skipped_bindings


def registration_failure_guards(lines):
    """Give each generated registration its own failure scope and module counter."""
    if not any('FAngelscriptBinds::FBind ' in line for line in lines):
        return lines
    result = []
    block = None
    for line in lines:
        if line.startswith('    if (Registry.GetModuleMode(') or line == '    {':
            block = len(result)
        match = re.fullmatch(r'(\s*)checkf\((.*), TEXT\("([^"]*)"\)\);', line)
        if block is not None and 'native-shared-' in line and 'RecordGeneratedBindingSkip(' in line:
            # Shared subtype/provider misses are conditional and must not stop
            # registration of the remaining methods in this callback.
            if '[&]' not in result[block]:
                result[block] = '    [&] { ' + result[block].strip()
        if match and block is not None:
            indent, condition, message = match.groups()
            opening = result[block]
            module = re.search(r'FName\(TEXT\("([^"]+)"\)\)', opening)
            module = module[1] if module else 'Core'
            if '[&]' not in opening:
                result[block] = '    [&] { ' + opening.strip()
            result.append(indent + 'if (!(' + condition + ')) { AutoBindReportBindingFailure(SkippedBindings, TEXT("'
                          + module + '"), TEXT("' + message + '"), ' + ('FunctionId' if 'FunctionId' in condition else '0') + '); return; }')
        else:
            if line == '    }' and block is not None:
                if '[&]' in result[block]:
                    line = '    } }();'
                block = None
            result.append(line)
    # Helpers are TU-local, so separately emitted modules cannot collide.
    helpers = [
        'static void AutoBindReportBindingFailure(TMap<FName, int32>& Counts, const TCHAR* Module, const TCHAR* Detail, int32 Code) {',
        '    ++Counts.FindOrAdd(FName(Module));',
        '    UE_LOG(Angelscript, Error, TEXT("AutoBind skipped binding in %s (as error %d): %s"), Module, Code, Detail);',
        '}',
        'static void AutoBindReportBindingSkips(const TMap<FName, int32>& Counts) {',
        '    for (const auto& Entry : Counts) UE_LOG(Angelscript, Display, TEXT("AutoBind module %s skipped bindings=%d"), *Entry.Key.ToString(), Entry.Value);',
        '}',
    ]
    index = 1
    while index < len(result) and result[index].startswith('#include '):
        index += 1
    result[index:index] = helpers

    def brace_delta(line):
        code = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
        return code.count('{') - code.count('}')

    def lambda_finish(start):
        depth = 0
        for index in range(start, len(result)):
            depth += brace_delta(result[index])
            if depth == 0:
                return index
        raise ValueError('unterminated generated binding callback')

    tally_declaration = '    TMap<FName, int32> SkippedBindings;'
    tally_report = '    AutoBindReportBindingSkips(SkippedBindings);'

    # Post-Foundation callbacks are captureless lambdas. Their local skip map
    # and summary must stay inside that lambda, separate from its enclosing FBind.
    index = 0
    while index < len(result):
        if 'RegisterPostFoundationPassCallback(+[] {' not in result[index]:
            index += 1
            continue
        finish = lambda_finish(index)
        body = result[index + 1:finish]
        if any('AutoBindReportBindingFailure(SkippedBindings' in line for line in body):
            body = [line for line in body if line not in (tally_declaration, tally_report)]
            body.insert(0, tally_declaration)
            body.append(tally_report)
            result[index + 1:finish] = body
            finish += 2
        index = finish + 1

    # Ordinary FBind callbacks retain their own tally, but do not get an unused
    # declaration when all failure reporting belongs to a nested post callback.
    index = 0
    while index < len(result):
        if not result[index].endswith(', [] {'):
            index += 1
            continue
        finish = lambda_finish(index)
        nested_ranges = []
        for nested in range(index + 1, finish):
            if 'RegisterPostFoundationPassCallback(+[] {' in result[nested]:
                nested_finish = lambda_finish(nested)
                nested_ranges.append((nested, nested_finish))
        uses_tally = any(
            not any(start <= line_index <= end for start, end in nested_ranges)
            and 'AutoBindReportBindingFailure(SkippedBindings' in result[line_index]
            for line_index in range(index + 1, finish))
        if not nested_ranges or uses_tally:
            body = [line for line in result[index + 1:finish]
                    if line not in (tally_declaration, tally_report)]
            result[index + 1:finish] = body
            result.insert(index + 1, tally_declaration)
            result.insert(finish + 1, tally_report)
            finish += 2
        index = finish + 1
    return result


def shared_result_plan(symbol):
    result = symbol.get('nativeSignature', {}).get('result', {})
    return result if result.get('abi') == 'native-shared-owner' else None


def text_adapter_plan(symbol):
    plan = symbol.get('nativeSignature', {})
    return (plan.get('result', {}).get('abi') == 'tchar-copy-null-empty'
            or any(arg['storage'] == 'tchar-nul' for arg in plan.get('arguments', {}).values()))


def raw_adapter_plan(symbol):
    plan = symbol.get('nativeSignature', {})
    return (plan.get('result', {}).get('abi') == 'raw-lease'
            or any(arg['storage'] == 'raw-borrow' for arg in plan.get('arguments', {}).values()))


def borrowed_subtype_check(name, token):
    return ('Foundation::ResolveTrustedNativeSharedSubtype(TEXT("' + name + '")'
            + ', TBaseStructure<' + name + '>::Get(), sizeof(' + name + '), alignof(' + name + '), ' + token + ')')


def adapted_direct_caller(symbol, scope, cpp_type_names):
    plan = symbol.get('nativeSignature', {})
    result_abi = plan.get('result', {}).get('abi')
    arguments = plan.get('arguments', {})
    if not (text_adapter_plan(symbol) or shared_result_plan(symbol) or raw_adapter_plan(symbol)):
        return None
    params, native, forwarded, preflight = [], [], [], []
    for index, parameter in enumerate(symbol['parameters']):
        position = str(index)
        arg_name = 'Arg' + position
        arg = arguments.get(position, {})
        is_text = arg.get('storage') == 'tchar-nul'
        native_type = 'const TCHAR*' if is_text else native_cpp_type(parameter['type'], scope, cpp_type_names)
        native.append(native_type)
        if arg.get('storage') == 'raw-borrow':
            params.append('const Foundation::FScriptBorrowedPointer& ' + arg_name)
            token, address = 'Token' + position, 'Address' + position
            error_return = 'return;' if symbol['returnType']['canonicalName'] == 'void' else 'return {};'
            preflight.append('Foundation::FTypeToken ' + token + '; void* ' + address + ' = nullptr; '
                + 'if (!' + borrowed_subtype_check(arg['native'], token) + ' || !' + arg_name
                + '.TryGetNativeArgument(' + token + ', ' + str(arg['nullable']).lower() + ', ' + address
                + ')) { Foundation::ThrowNativeBorrowError(); ' + error_return + ' } ')
            forwarded.append('static_cast<' + native_type + '>(' + address + ')')
        else:
            params.append(('const FString&' if is_text else native_type) + ' ' + arg_name)
            forwarded.append(('*' if is_text else '') + arg_name)
    native_result = ('const TCHAR*' if result_abi == 'tchar-copy-null-empty'
                     else native_cpp_type(symbol['returnType'], scope, cpp_type_names))
    owner = symbol.get('owner', '')
    const = 'const ' if symbol.get('constMethod') else ''
    member = symbol['kind'] == 'method' and not symbol.get('static')
    pointer = native_result + (' (' + owner + '::*)' if member else ' (*)') + '(' + ', '.join(native) + ')'
    if member:
        params.insert(0, const + owner + '* Self')
        pointer += ' const' if const else ''
    call = 'static_cast<' + pointer + '>(&' + symbol['canonicalName'] + ')'
    call = ('(Self->*' + call + ')' if member else call) + '(' + ', '.join(forwarded) + ')'
    if result_abi == 'tchar-copy-null-empty':
        result, body = 'FString', 'const TCHAR* Text = ' + call + '; return Text ? FString(Text) : FString();'
    elif result_abi == 'native-shared-owner':
        pointee = plan['result']['native']
        result = 'Foundation::FScriptSharedPointer'
        body = ('if (!IsInGameThread()) { Foundation::ThrowNativeSharedReturnError(); return {}; } '
                'return Foundation::WrapTrustedNativeSharedReturn(' + call + ', TEXT("' + pointee
                + '"), TBaseStructure<' + pointee + '>::Get());')
    elif result_abi == 'raw-lease':
        pointee = plan['result']['native']
        result = 'Foundation::FScriptBorrowedPointer'
        body = ('Foundation::FTypeToken Token; if (!' + borrowed_subtype_check(pointee, 'Token')
                + ') { Foundation::ThrowNativeBorrowError(); return {}; } '
                + pointee + '* Address = ' + call + '; return Foundation::WrapTrustedNativeBorrowedReturn(Address, Token, Address ? &'
                + plan['result']['leaseProvider'] + '(Address) : nullptr);')
    else:
        result, body = native_result, 'return ' + call + ';'
    return '[](' + ', '.join(params) + ') -> ' + result + ' { ' + ''.join(preflight) + body + ' }'


def emit_direct(args):
    report = getattr(args, 'project_report', None) or mc.read(args.report)
    mc.restrict_target_availability(report['symbols'])
    native_global_names = {(s.get('owner') or s.get('namespace') or s['canonicalName'].rpartition('::')[0],
                            s['canonicalName'].rsplit('::', 1)[-1].casefold())
                           for s in report['symbols'] if s.get('access') == 'public'
                           and (s.get('kind') == 'function' or s.get('kind') == 'method' and s.get('static'))}
    link_rejections = (args.external_link_rejections if hasattr(args, 'external_link_rejections') else
                       mc.external_native_link_rejections(report, args.engine_root, getattr(args, 'project_root', None)) if hasattr(args, 'engine_root') else {})
    symbols = sorted([s for s in report['symbols'] if s['disposition'] == 'direct'
                      and s['access'] in {'public', 'protected'} and not s.get('generated')
                      and (s['kind'] in {'function', 'method'} or s.get('reason') == 'registered-static-scalar-field')
                      and s.get('reason') not in {'known-value-zero-argument-const-query', 'audited-native-math-const-reference-query',
                                       'known-value-scalar-argument-const-query', 'known-value-zero-argument-mutation',
                                       'known-value-scalar-argument-mutation', 'known-value-scalar-argument-mutable-result',
                                       'known-value-int-enum-argument-mutation', 'audited-builtin-attribute-const-reference-mutation', 'known-value-fname-argument-method', 'audited-constraint-two-scalar-mutation', 'audited-constraint-soft-limit-mutation', 'audited-motion-vector-detached-copy', 'audited-constraint-target-detached-copy', 'audited-player-mapping-detached-copy', 'audited-slate-icon-detached-copy', 'audited-enhancedinput-mapping-array-copy', 'audited-action-instance-object-array-copy', 'audited-input-action-settings-object-handle', 'audited-center-extents-alias-out-adapter', 'audited-mapping-value-detached-copy', 'registered-const-object-handle-query', 'registered-object-inline-value-query', 'registered-object-native-virtual-bool-query', 'registered-object-native-virtual-call', 'audited-mapping-const-reference-mutation', 'registered-object-owned-string-bool-query', 'registered-value-native-equality', 'registered-gas-object-scalar-query', 'registered-gas-object-int-bool-query', 'registered-gas-object-value-scalar-query', 'audited-gas-spec-float-output-query', 'audited-gas-active-effect-float-array-query', 'audited-gas-endtime-duration-output-query', 'registered-owned-value-const-bool-query', 'registered-owned-array-query', 'registered-owned-value-copy-query', 'registered-value-constructor', 'registered-value-native-operator'}], key=mc.identity)
    symbols = [s for s in symbols if project_emission_symbol(s, args)]
    symbols = reject_unknown_enum_bindings(symbols, 'direct binding')
    project_symbols = symbols
    signature_headers, skipped_bindings, available_symbols = {}, [], []
    available_modules = getattr(args, 'available_modules', None)
    unsafe_headers = (args.unsafe_template_headers if hasattr(args, 'unsafe_template_headers')
                      else exported_template_headers(report, args))
    type_index = None
    for symbol in project_symbols:
        namespace = (symbol.get('namespace') or symbol['canonicalName'].rpartition('::')[0]
                     if symbol['kind'] == 'function' else symbol.get('owner', '') if symbol.get('static') else '')
        if namespace and not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*(?:::[A-Za-z_][A-Za-z0-9_]*)*', namespace):
            skipped_bindings.append(dict(symbol=mc.identity(symbol), type=namespace,
                reason='native-scope-not-script-namespace'))
            continue
        if symbol.get('reason') == 'registered-static-scalar-field':
            name = symbol['canonicalName'].rsplit('::', 1)[-1]
            if (namespace, ('Get' + name).casefold()) in native_global_names:
                skipped_bindings.append(dict(symbol=mc.identity(symbol), type=namespace,
                    reason='native-global-accessor-name-conflict'))
                continue
        if mc.identity(symbol) in link_rejections:
            skipped_bindings.append(link_rejections[mc.identity(symbol)])
            continue
        if public_header_include(symbol['headerPath']) in unsafe_headers:
            skipped_bindings.append(dict(symbol=mc.identity(symbol), type='header',
                reason='exported-header-template-external-consumer'))
            continue
        if (symbol['kind'] == 'method' and not symbol.get('inline') and not symbol.get('virtual')
                and not symbol.get('exported')):
            skipped_bindings.append(dict(symbol=mc.identity(symbol), type='method', reason='symbol-not-exported'))
            continue
        required_types = signature_complete_type_references(symbol)
        if required_types and type_index is None:
            type_index = complete_type_index(report)
        plan = symbol.get('nativeSignature', {})
        required_storage_types = ({
            argument['native'] for argument in plan.get('arguments', {}).values()
            if argument.get('storage') == 'registered-value' and argument.get('native')
        } if symbol.get('reason') == mc.KNOWN_VALUE_REFERENCE_REASON else set())
        headers, unavailable = complete_type_headers(
            '', report, None if hasattr(args, 'dependency_owners') else available_modules,
            required_targets=(['Editor', 'Game'] if getattr(args, 'project_family', None) == 'Runtime'
                              else ['Editor'] if hasattr(args, 'project_family') else None),
            required_types=required_types, type_index=type_index,
            required_storage_types=required_storage_types)
        headers.update(public_header_include(row['header']) for row in symbol.get('plainDependencies', {}).values())
        if owner_header := symbol.get('plainDependencyReflectedOwner'):
            headers.add(public_header_include(owner_header))
        if result_header := plan.get('result', {}).get('header'):
            headers.add(public_header_include(result_header))
        elif symbol.get('returnHeaderPath') and hasattr(args, 'dependency_results'):
            facts, _ = args.dependency_results.get(mc.identity(symbol), ([], None))
            if (any(fact.get('requirement') == 'public-transitive' for fact in facts)
                    and symbol['returnType'].get('pointer')):
                # These newly admitted TUs must see the complete return type.
                headers.add(public_header_include(symbol['returnHeaderPath']))
        headers.update(public_header_include(arg['header']) for arg in plan.get('arguments', {}).values() if 'header' in arg)
        if receiver := plan.get('rawReceiver'):
            headers.add(public_header_include(receiver['header']))
        if headers & unsafe_headers:
            skipped_bindings.append(dict(symbol=mc.identity(symbol), type='header',
                reason='exported-header-template-external-consumer'))
            continue
        if not unavailable:
            unavailable = project_support_dependencies(symbol, args, headers)
        if unavailable:
            skipped_bindings.extend(dict(symbol=mc.identity(symbol), **entry) for entry in unavailable)
            continue
        available_symbols.append(symbol)
        signature_headers[mc.identity(symbol)] = headers
    symbols = available_symbols
    if hasattr(args, 'project_module'):
        args.project_emitted_identities = {mc.identity(s) for s in symbols}
    for symbol in symbols:
        target_guard(symbol)  # Reject unknown targets before replacing any existing shard.
    runtime_types = mc.registered_runtime_types(report)
    symbols, collision_skips = expectations.reject_case_insensitive_name_collisions(symbols)
    registration_ledger = {}
    skipped_bindings += list(collision_skips)
    accepted = []
    for symbol in symbols:
        evidence = symbol.get('linkEvidence', {})
        plain_inline = symbol.get('reason') == 'generated-plain-native-method' and symbol.get('inline')
        if not plain_inline and evidence.get('status') not in {'exported', 'not-exported', 'not-linkable'}:
            raise ValueError('unresolved-module-link-proof: ' + mc.identity(symbol) + ': '
                             + evidence.get('reason', 'module-link-proof-unavailable'))
        if not plain_inline and evidence.get('status') != 'exported':
            skipped_bindings.append({'symbol': mc.identity(symbol), 'type': symbol.get('mangledName', ''),
                'reason': evidence.get('reason', 'module-link-proof-unavailable')})
            continue
        try:
            script_return_type(symbol, symbol_scope(symbol), runtime_types)
            # Explicit adapter positions are validated by the same projection
            # used to render the declaration, not the legacy raw spelling.
            list(script_parameter_types(symbol, symbol_scope(symbol), runtime_types))
        except UnsupportedScriptType as error:
            skipped_bindings.append({'symbol': mc.identity(symbol), 'type': error.spelling, 'reason': error.reason})
        else:
            accepted.append(symbol)
    symbols = accepted
    if hasattr(args, 'project_module'):
        args.project_emitted_identities = {mc.identity(s) for s in symbols}
    cpp_type_names = {symbol['canonicalName'] for symbol in report['symbols']
                      if symbol.get('kind') == 'type' and symbol.get('definition')}
    output = pathlib.Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    shared = [s for s in symbols if shared_result_plan(s)]
    text = [s for s in symbols if text_adapter_plan(s) and not shared_result_plan(s)]
    borrowed = [s for s in symbols if raw_adapter_plan(s)]
    lvalues = [s for s in symbols if s.get('nativeSignature', {}).get('result', {}).get('abi') == 'stable-lvalue']
    new_adapters = {mc.identity(s) for s in borrowed + lvalues}
    # Synthesized value-reference routes (bBindExtendedNativeSignatures) are a shard family of their own,
    # appended after every published family, so audited exact shards keep their bytes.
    extended = [s for s in symbols if s.get('reason') == mc.KNOWN_VALUE_REFERENCE_REASON and s.get('nativeSignature')
                and mc.identity(s) not in new_adapters and not (shared_result_plan(s) or text_adapter_plan(s))]
    extended_ids = {mc.identity(s) for s in extended}
    exact = [s for s in symbols if s.get('nativeSignature') and mc.identity(s) not in new_adapters
             and mc.identity(s) not in extended_ids
             and not (shared_result_plan(s) or text_adapter_plan(s))]
    factories = [s for s in symbols if s.get('reason') == 'audited-gas-owned-query-factory']
    dependent = [s for s in symbols if s.get('plainDependencies')]
    ordinary = [s for s in symbols if not s.get('nativeSignature') and not s.get('plainDependencies')
                and s.get('reason') != 'audited-gas-owned-query-factory']
    symbol_chunks = [ordinary[start:start + DIRECT_BINDING_FILE_SIZE]
                     for start in range(0, len(ordinary), DIRECT_BINDING_FILE_SIZE)]
    symbol_chunks += [factories] if factories else []
    legacy_count = len(symbol_chunks)
    symbol_chunks += [exact[start:start + DIRECT_BINDING_FILE_SIZE]
                      for start in range(0, len(exact), DIRECT_BINDING_FILE_SIZE)]
    if not symbol_chunks and (dependent or not (shared or text or borrowed or lvalues or extended)):
        symbol_chunks = [[]]
    # Preserve the path and IDs of the published primary shard when it was the
    # only one; new exact-native output does not rename existing source files.
    outputs = ([output] if len(symbol_chunks) == 1 else [
        output if index == 0 and legacy_count == 1 else output.with_name(
            output.stem + ('-exact-%03d' if exact and index >= legacy_count else '-shard-%03d') % index + output.suffix)
        for index in range(len(symbol_chunks))])
    for index, start in enumerate(range(0, len(dependent), DIRECT_BINDING_FILE_SIZE)):
        symbol_chunks.append(dependent[start:start + DIRECT_BINDING_FILE_SIZE])
        outputs.append(output.with_name(output.stem + '-dependency-%03d' % index + output.suffix))
    for family, rows in (('text', text), ('shared', shared), ('lvalue', lvalues), ('borrowed', borrowed),
                         ('extended', extended)):
        for index, start in enumerate(range(0, len(rows), DIRECT_BINDING_FILE_SIZE)):
            symbol_chunks.append(rows[start:start + DIRECT_BINDING_FILE_SIZE])
            outputs.append(output.with_name(output.stem + f'-{family}-{index:03d}' + output.suffix))
    expected_paths = {path.resolve() for path in outputs}
    for family in ('-shard-*', '-exact-*', '-dependency-*', '-text-*', '-shared-*', '-lvalue-*', '-borrowed-*',
                   '-extended-*'):
        for stale in output.parent.glob(output.stem + family + output.suffix):
            if stale.resolve() not in expected_paths:
                stale.unlink()
    if output.resolve() not in expected_paths and output.exists():
        output.unlink()

    modules = {symbol['declaringModule'] for symbol in symbols}
    binding_index = 0
    for path, shard in zip(outputs, symbol_chunks):
        has_gameplay_tags_generated_owner = any(
            symbol.get('id') in GAMEPLAY_TAGS_GENERATED_DIRECT_OWNER_IDS for symbol in shard)
        includes = {public_header_include(symbol['headerPath']) for symbol in shard}
        for symbol in shard:
            includes.update(signature_headers.get(mc.identity(symbol), set()))
        lines = ['// Generated by HeaderCollector generate_tests.py emit-direct; do not edit.',
             '#include "AngelscriptManualBindCoreAdapter.h"',
                 '#include "AngelscriptManualBindCoreRegistry.h"', '#include "AngelscriptBinds.h"',
                  '#include "AngelscriptAutoBindRuntime.h"',
             '#include "AngelscriptManager.h"', '#include "AngelscriptInclude.h"',
                 '#include "AngelscriptType.h"', '#include "UObject/UnrealType.h"',
                 '#include "UObject/Package.h"', '#include <initializer_list>',
                 'static bool AutoBindHasGlobalFunction(asIScriptEngine* Engine, const char* Namespace, const char* Signature) {',
                 '    for (asUINT Index = 0; Index < Engine->GetGlobalFunctionCount(); ++Index) {',
                 '        auto* Function = Engine->GetGlobalFunctionByIndex(Index);',
                 '        const char* FunctionNamespace = Function ? Function->GetNamespace() : nullptr;',
                 '        if (!Function || !FunctionNamespace || FCStringAnsi::Strcmp(FunctionNamespace, Namespace) != 0) continue;',
                 '        const char* Declaration = Function->GetDeclaration(false, false, false);',
                 '        if (Declaration && FString(ANSI_TO_TCHAR(Declaration)) == UTF8_TO_TCHAR(Signature)) return true;',
                 '    }',
                 '    return false;',
                 '}',
             ] + HAS_METHOD_SOURCE + product_alias_owner_source(getattr(args, 'product_alias_modules', None)) + METHOD_OWNER_IDENTITY_SOURCE + NATIVE_DESCENDANT_METHOD_SOURCE + method_policy_source('NATIVE_INHERITED_METHOD_SOURCE')
        if any(symbol.get('plainScriptChecks') for symbol in shard):
            lines.append(plain_values.SCRIPT_TYPE_CHECKS)
        if any(symbol.get('reason') == 'registered-static-scalar-field' for symbol in shard):
            lines += ['static bool AutoBindHasGlobalName(asIScriptEngine* Engine, const char* Namespace, const char* Name) {',
                      '    for (asUINT Index = 0; Index < Engine->GetGlobalFunctionCount(); ++Index) {',
                      '        auto* Function = Engine->GetGlobalFunctionByIndex(Index);',
                      '        const char* FunctionNamespace = Function ? Function->GetNamespace() : nullptr;',
                      '        if (FunctionNamespace && FCStringAnsi::Strcmp(FunctionNamespace, Namespace) == 0',
                      '            && FCStringAnsi::Strcmp(Function->GetName(), Name) == 0) return true;',
                      '    }',
                      '    return false;',
                      '}']
        if any(symbol.get('plainDependencies') for symbol in shard):
            lines.append(plain_values.DEPENDENCY_CHECKS)
        if any(symbol.get('nativeSignature') or symbol.get('plainDependencies') for symbol in shard):
            # Leave the released policy bytes unchanged in old-only shards.
            # The new route uses a conservative call-identity guard: defaults and
            # reference modifiers cannot make an occupied lvalue call safe. Parameter
            # identity masks asTYPEID_HANDLETOCONST, so an object handle registered as
            # `const ULocalPlayer` shares one signature with `ULocalPlayer` while
            # distinct object handles (ULocalPlayer vs APlayerController) still differ.
            lines += ['#include "UObject/Class.h"']
            for source in (METHOD_OWNER_IDENTITY_SOURCE, NATIVE_DESCENDANT_METHOD_SOURCE,
                           method_policy_source('NATIVE_INHERITED_METHOD_SOURCE')):
                text = '\n'.join(source)
                for name in ('HasMethodIdentity', 'HasNativeInheritedMethod', 'HasNativeDescendantMethod'):
                    text = text.replace('AutoBind' + name, 'AutoBindExact' + name)
                text = text.replace('GetParamCount() != Parameters.size()', 'GetParamCount() < Parameters.size()')
                text = text.replace('&& ActualParameterTypeId == ExpectedParameterTypeId;',
                    '&& ActualParameterTypeId >= 0'
                    ' && (ActualParameterTypeId & ~asTYPEID_HANDLETOCONST)'
                    ' == (ExpectedParameterTypeId & ~asTYPEID_HANDLETOCONST);')
                text = text.replace('            if (bMatches) return true;',
                    '            for (; bMatches && ParameterIndex < Function->GetParamCount(); ++ParameterIndex) {\n'
                    '                const char* Default = nullptr;\n'
                    '                bMatches &= Function->GetParam(ParameterIndex, nullptr, nullptr, nullptr, &Default) >= 0 && Default;\n'
                    '            }\n            if (bMatches) return true;')
                lines.extend(text.splitlines())
            lines += ['static bool AutoBindHasGlobalIdentity(asIScriptEngine* Engine, const char* Namespace,',
                      '        const char* Name, std::initializer_list<const char*> Parameters) {',
                      '    for (asUINT Index = 0; Index < Engine->GetGlobalFunctionCount(); ++Index) {',
                      '        auto* Function = Engine->GetGlobalFunctionByIndex(Index);',
                      '        if (!Function || !Function->GetNamespace() || Function->GetParamCount() < Parameters.size()',
                      '            || FCStringAnsi::Strcmp(Function->GetNamespace(), Namespace) != 0',
                      '            || FCStringAnsi::Strcmp(Function->GetName(), Name) != 0) continue;',
                      '        asUINT P = 0; bool bMatch = true;',
                      '        for (const char* Parameter : Parameters) {',
                      '            const int Expected = Engine->GetTypeIdByDecl(Parameter); int Actual = -1;',
                      '            bMatch &= Expected >= 0 && Function->GetParam(P++, &Actual) >= 0 && Actual >= 0',
                      '                && (Actual & ~asTYPEID_HANDLETOCONST) == (Expected & ~asTYPEID_HANDLETOCONST);',
                      '        }',
                      '        for (; bMatch && P < Function->GetParamCount(); ++P) {',
                      '            const char* Default = nullptr;',
                      '            bMatch &= Function->GetParam(P, nullptr, nullptr, nullptr, &Default) >= 0 && Default;',
                      '        }',
                      '        if (bMatch) return true;',
                      '    }',
                      '    return false;',
                      '}']
        if any(shared_result_plan(s) or raw_adapter_plan(s) for s in shard):
            lines.insert(2, '#include "AngelscriptManualBindCoreFoundationPointers.h"')
        if has_gameplay_tags_generated_owner:
            lines.insert(2, '#include "AngelscriptManualBindCoreAdapter.h"')
        lines += registration_header_lines(shard, includes, signature_headers)
        lines += protected_access_declarations(shard, cpp_type_names)
        for start in range(0, len(shard), DIRECT_BINDING_BATCH_SIZE):
            batch = shard[start:start + DIRECT_BINDING_BATCH_SIZE]
            # Let all previously published direct routes arbitrate first, independent
            # of linker/TU initialization order (including different native modules).
            order = ('20006' if mc.identity(batch[0]) in extended_ids else
                     '20005' if raw_adapter_plan(batch[0]) else '20004' if mc.identity(batch[0]) in new_adapters
                     else '20003' if text_adapter_plan(batch[0]) else '20002' if batch[0].get('plainDependencies')
                     else '20001' if batch[0].get('nativeSignature') else '20000')
            shared_batch = bool(shared_result_plan(batch[0]) or raw_adapter_plan(batch[0]))
            bind = 'Bind_AutoBindDirectCandidates_' + str(binding_index)
            lines += ['AS_FORCE_LINK const FAngelscriptBinds::FBind ' + bind + '(',
                      '    (int32)FAngelscriptBinds::EOrder::Late + ' + order + ', [] {']
            if shared_batch:
                # Foundation's templates do not exist during the ordinary FBind pass.
                # The adapter owns the post-Foundation pass and can rebroadcast on reload.
                lines += ['    const bool Installed = AngelscriptAutoBind::RegisterPostFoundationPassCallback(+[] {',
                          '    static bool bRegistered = false;',
                          '    if (bRegistered) return;', '    bRegistered = true;']
            lines += ['    using namespace AngelscriptAutoBind;',
                      '    const auto& Registry = FAutoBindRegistry::Get();',
                      '    if (!Registry.IsEnabled()) return;',
                      '    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();']
            binding_index += 1
            for symbol in batch:
                binding_start = len(lines)
                guard = target_guard(symbol)
                if guard:
                    lines.append('#if ' + guard)
                module = symbol['declaringModule']
                owner = symbol.get('owner', '')
                namespace = (symbol.get('namespace') or symbol['canonicalName'].rpartition('::')[0]
                             if symbol['kind'] == 'function' else owner if symbol.get('static') else '')
                scope = symbol_scope(symbol)
                return_type = script_return_type(symbol, scope, runtime_types)
                exact_plan = symbol.get('nativeSignature', {})
                dependency_plan = symbol.get('plainDependencies')
                strict = exact_plan or dependency_plan
                registration_guard = None
                adapter = adapted_direct_caller(symbol, scope, cpp_type_names)
                parameters = [parameter['type'] for parameter in symbol['parameters']]
                parameter_names = script_parameter_names(symbol)
                script_parameters = ', '.join(
                    spelling + ' ' + parameter_names[index]
                    for index, spelling in enumerate(script_parameter_types(symbol, scope, runtime_types)))
                identity_parameters = list(script_parameter_types(symbol, scope, runtime_types, identity=True))
                native_parameters = ', '.join(native_cpp_type(value, scope, cpp_type_names) for value in parameters)
                name = symbol['canonicalName'].rsplit('::', 1)[-1]
                signature = return_type + ' ' + name + '(' + script_parameters + ')'
                if symbol.get('reason') == 'registered-static-scalar-field':
                    native = mc.strip_top_level_cv(native_cpp_type(symbol['returnType'], scope, cpp_type_names))
                    lines += ['    if (Registry.GetModuleMode(FName(TEXT("' + module + '"))) == EAutoBindModuleMode::Direct) {']
                    if symbol.get('returnDeclarationKind') == 'EnumDecl':
                        lines.append('        static_assert(sizeof(' + native + ') == 1, "AutoBind enum field must retain Runtime byte width");')
                    declaration = return_type + ' Get' + name + '()'
                    body = '+[]() -> ' + native + ' { return ' + symbol['canonicalName'] + '; }'
                    lines += ['        if (!AutoBindHasGlobalName(Engine, "' + namespace + '", "Get' + name + '")) {',
                              '            FAngelscriptBinds::FNamespace Scope("' + namespace + '");',
                              '            const int32 FunctionId = FAngelscriptBinds::BindGlobalFunction("'
                              + declaration + '", ' + body + ');',
                              '            checkf(FunctionId >= 0, TEXT("AutoBind static field accessor registration failed"));']
                    lines += ['        } else {',
                              '            ' + conditional_skip_statement(symbol, 'existing-native-global-signature'),
                              '        }', '    }']
                elif symbol['kind'] == 'method' and not symbol.get('static'):
                    if symbol.get('constMethod'):
                        signature += ' const'
                    native_args = '(' + native_parameters + ')' + (' const' if symbol.get('constMethod') else '')
                    native_method_pointer = (native_cpp_type(symbol['returnType'], scope, cpp_type_names) + ' (' + owner
                                             + '::*)' + native_args)
                    native_method_address = 'static_cast<FAutoBindMethodPointer>(&' + owner + '::' + name + ')'
                    caller = ('FASBindFunctionPointers::GetRaw(' + native_method_address + ')' if mc.protected_member(symbol) else
                              'FASBindFunctionPointers::GetThunk<FAutoBindMethodPointer, ' + native_method_address + '>(' + native_method_address + ')')
                    method_parameter_types = ', '.join('"' + value + '"' for value in identity_parameters)
                    method_const = 'true' if symbol.get('constMethod') else 'false'
                    method_guard = 'AutoBindHasMethodIdentity(Engine, Type, "' + name + '", "' + return_type \
                        + '", {' + method_parameter_types + '}, ' + method_const + ')'
                    if symbol.get('ownerReflectionKind') == 'UCLASS':
                        method_guard += ' && !AutoBindHasNativeInheritedMethod(Engine, ' + owner + '::StaticClass(), "' \
                            + name + '", "' + return_type + '", {' + method_parameter_types + '}, ' + method_const + ')'
                        method_guard += ' && !AutoBindHasNativeDescendantMethod(Engine, ' + owner + '::StaticClass(), Type, "' \
                            + name + '", "' + return_type + '", {' + method_parameter_types + '}, ' + method_const \
                            + (', true)' if mc.protected_member(symbol) or strict else ')')
                    elif symbol.get('ownerReflectionKind') == 'USTRUCT':
                        method_guard += ' && !AutoBindHasNativeInheritedMethod(Engine, ' + owner + '::StaticStruct(), "' \
                            + name + '", "' + return_type + '", {' + method_parameter_types + '}, ' + method_const + ')'
                    if strict:
                        method_guard = method_guard.replace('AutoBindHas', 'AutoBindExactHas')
                    registration_guard = method_guard
                    lines += ['    if (Registry.GetModuleMode(FName(TEXT("' + module
                              + '"))) == EAutoBindModuleMode::Direct) {',
                              '        auto* Type = Engine->GetTypeInfoByDecl("' + owner + '");',
                              ('        if (!Type) { ' + conditional_skip_statement(symbol, 'plain-owner-lifecycle-unavailable') + ' return; }'
                               if symbol.get('reason') == 'generated-plain-native-method' else
                               '        checkf(Type, TEXT("AutoBind direct owner must already be registered"));'),
                              '        if (!' + method_guard + ') {',
                              '            auto Binds = FAngelscriptBinds::ExistingClass("' + owner + '");']
                    if not adapter:
                        lines.append('            using FAutoBindMethodPointer = ' + native_method_pointer + ';')
                    lines.append('            const int32 FunctionId = Binds.Method("' + signature + '", '
                                 + (adapter or caller) + ');')
                    if symbol.get('id') in GAMEPLAY_TAGS_GENERATED_DIRECT_OWNER_IDS:
                        lines += ['            checkf(FunctionId >= 0, TEXT("AutoBind GameplayTags generated direct method was already registered: '
                                  + symbol['canonicalName'] + ': ' + signature + '"));',
                                  '            checkf(RecordGameplayTagsGeneratedDirectProvenance(TEXT("'
                                  + symbol['canonicalName'] + '"), FunctionId), TEXT("AutoBind GameplayTags generated direct provenance failed: '
                                  + symbol['canonicalName'] + '"));']
                    else:
                        check = 'FunctionId >= 0' if strict else 'FunctionId >= 0 || FunctionId == asALREADY_REGISTERED'
                        lines.append('            checkf(' + check + ', TEXT("AutoBind direct method registration failed: '
                                     + symbol['canonicalName'] + '"));')
                    lines += ['        } else {',
                              '            ' + conditional_skip_statement(symbol, 'shadowed-by-script-visible-method' if mc.protected_member(symbol) else 'native-owner-or-inheritance-method-identity'),
                              '        }', '    }']
                else:
                    scope = namespace or ''
                    canonical_name = symbol['canonicalName']
                    pointer_type = native_cpp_type(symbol['returnType'], scope, cpp_type_names) + ' (*)(' + native_parameters + ')'
                    function_pointer = 'static_cast<' + pointer_type + '>(&' + canonical_name + ')'
                    if strict:
                        function_pointer = ('FASBindFunctionPointers::GetThunk<' + pointer_type + ', '
                                            + function_pointer + '>(' + function_pointer + ')')
                    if symbol.get('reason') == 'audited-gas-owned-query-factory':
                        signature = return_type + ' ' + name + '(FGameplayTagContainer InTags)'
                        function_pointer = ('+[](FGameplayTagContainer InTags) -> FGameplayEffectQuery { return '
                                            + canonical_name + '(InTags); }')
                    escaped_signature = signature.replace('\\', '\\\\').replace('"', '\\"')
                    lookup_signature = return_type + ' ' + name + '(' + ', '.join(identity_parameters) + ')'
                    escaped_lookup_signature = lookup_signature.replace('\\', '\\\\').replace('"', '\\"')
                    escaped_name = name.replace('\\', '\\\\').replace('"', '\\"')
                    global_guard = ('AutoBindHasGlobalIdentity(Engine, "' + scope + '", "' + escaped_name + '", {'
                                    + ', '.join(json.dumps(value) for value in identity_parameters) + '})'
                                    if strict else 'AutoBindHasGlobalFunction(Engine, "' + scope + '", "' + escaped_lookup_signature + '")')
                    registration_guard = global_guard
                    lines += ['    if (Registry.GetModuleMode(FName(TEXT("' + module
                              + '"))) == EAutoBindModuleMode::Direct) {',
                              '        if (!' + global_guard + ') {',
                              '            FAngelscriptBinds::FNamespace Scope("' + scope + '");',
                              '            const int32 FunctionId = FAngelscriptBinds::BindGlobalFunction("'
                              + escaped_signature + '", ' + (adapter or function_pointer) + ');',
                              '            checkf(FunctionId >= 0, TEXT("AutoBind direct global registration failed: '
                              + escaped_name + ': ' + escaped_signature + '"));', '        } else {',
                              '            ' + conditional_skip_statement(symbol, 'existing-native-global-signature'),
                              '        }', '    }']
                if strict:
                    checks = [plain_values.dependency_check_source(symbol)] if dependency_plan else []
                    deferred_reference_checks = []
                    result = exact_plan.get('result', {})
                    if adapter and return_type == 'FString':
                        checks += ['        const auto AutoBindString = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("FString"));',
                                   '        checkf(AutoBindString.IsValid() && AutoBindString.Type == FAngelscriptType::GetByAngelscriptTypeName(TEXT("FString")) && AutoBindString.GetValueSize() == sizeof(FString) && AutoBindString.GetValueAlignment() == alignof(FString), TEXT("AutoBind FString result storage mismatch"));']
                    if result.get('abi') == 'native-shared-owner':
                        native = result['native']
                        checks += ['        Foundation::FTypeToken AutoBindPointee;',
                                   '        if (!Foundation::ResolveTrustedNativeSharedSubtype(TEXT("' + native
                                   + '"), TBaseStructure<' + native + '>::Get(), sizeof(' + native + '), alignof('
                                   + native + '), AutoBindPointee)) { '
                                   + conditional_skip_statement(symbol, 'native-shared-subtype-unavailable') + ' return; }',
                                   '        auto* AutoBindSharedType = Engine->GetTypeInfoByDecl("' + return_type + '");',
                                   '        if (!AutoBindSharedType || AutoBindSharedType->GetSubTypeId() != AutoBindPointee.TypeId) { '
                                   + conditional_skip_statement(symbol, 'native-shared-wrapper-unavailable') + ' return; }']
                    if result.get('abi') == 'stable-lvalue':
                        native = result['native']
                        as_type = script_type({'canonicalName': native}, scope, runtime_types)
                        identity_check = ('AutoBindLvalue.GetUnrealStruct() == TBaseStructure<' + native + '>::Get() && '
                            if result['storage'] == 'ustruct' else
                            'AutoBindLvalue.Type == FAngelscriptType::GetByAngelscriptTypeName(TEXT("' + native + '")) && '
                            if result['storage'] == 'native-name' else '')
                        checks += ['        const auto AutoBindLvalue = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + as_type + '"));',
                            '        if (!(AutoBindLvalue.IsValid() && ' + identity_check
                            + 'AutoBindLvalue.GetValueSize() == sizeof(' + native + ') && AutoBindLvalue.GetValueAlignment() == alignof(' + native + '))) { '
                            + conditional_skip_statement(symbol, 'native-lvalue-result-storage-mismatch') + ' return; }']
                    if receiver := exact_plan.get('rawReceiver'):
                        native = receiver['native']
                        checks += ['        const auto AutoBindReceiver = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + native + '"));',
                            '        if (!(AutoBindReceiver.IsValid() && AutoBindReceiver.GetUnrealStruct() == TBaseStructure<' + native
                            + '>::Get() && AutoBindReceiver.GetValueSize() == sizeof(' + native + ') && AutoBindReceiver.GetValueAlignment() == alignof(' + native + '))) { '
                            + conditional_skip_statement(symbol, 'native-borrow-receiver-unavailable') + ' return; }']
                    if raw_adapter_plan(symbol):
                        pointees = {a['native'] for a in exact_plan.get('arguments', {}).values() if a['storage'] == 'raw-borrow'}
                        if result.get('abi') == 'raw-lease':
                            pointees.add(result['native'])
                        for native in sorted(pointees):
                            checks += ['        { Foundation::FTypeToken Token;',
                                '          auto* Wrapper = Engine->GetTypeInfoByDecl("TRawPtr<' + native + '>");',
                                '          if (!' + borrowed_subtype_check(native, 'Token')
                                + ' || !Wrapper || Wrapper->GetSubTypeId() != Token.TypeId) { '
                                + conditional_skip_statement(symbol, 'native-borrow-subtype-unavailable') + ' return; } }']
                    if result.get('abi') == 'gc-object':
                        native = result['native']
                        mask = 'asTYPEID_OBJHANDLE' + (' | asTYPEID_HANDLETOCONST' if result['readonly'] else '')
                        checks += ['        const int AutoBindResultType = Engine->GetTypeIdByDecl("' + return_type + '");',
                                   '        checkf(AutoBindResultType >= 0 && (AutoBindResultType & (asTYPEID_OBJHANDLE | asTYPEID_HANDLETOCONST)) == ('
                                   + mask + ') && FAngelscriptTypeUsage::FromTypeId(AutoBindResultType).GetClass() == '
                                   + native + '::StaticClass(), TEXT("AutoBind UObject result identity mismatch"));']
                    for position, arg in exact_plan.get('arguments', {}).items():
                        if arg['storage'] == 'raw-borrow':
                            continue  # The template and its native subtype were both checked above.
                        destination = (deferred_reference_checks
                                       if symbol.get('reason') == mc.KNOWN_VALUE_REFERENCE_REASON else checks)
                        indentation = '            ' if destination is deferred_reference_checks else '        '
                        destination += reference_storage_check(
                            position, arg, identity_parameters[int(position)], indentation)
                    insertion = next(i for i in range(binding_start, len(lines)) if lines[i].startswith('    if (Registry.GetModuleMode(')) + 1
                    lines[insertion:insertion] = checks
                    if deferred_reference_checks:
                        if registration_guard is None:
                            raise ValueError('extended reference binding has no registration guard: ' + mc.identity(symbol))
                        guard_line = '        if (!' + registration_guard + ') {'
                        guard_index = next(i for i in range(binding_start, len(lines)) if lines[i] == guard_line)
                        lines[guard_index + 1:guard_index + 1] = deferred_reference_checks
                if guard:
                    lines.append('#endif')
                if symbol.get('plainScriptChecks'):
                    lines[binding_start:] = plain_values.checked_member(lines[binding_start:],
                        symbol['plainScriptChecks'], symbol)
                lines[binding_start:] = protect_registration(symbol, lines[binding_start:], runtime_types)
                entry = expectations.capture(symbol, lines[binding_start:])
                if entry:
                    registration_ledger[entry['id']] = entry
                    lines[binding_start:] = expectations.annotate_cpp_function(entry, symbol, lines[binding_start:])
            if shared_batch:
                lines += ['    });', '    checkf(Installed, TEXT("AutoBind post-Foundation callback installation failed"));']
            lines += ['});']
        path.write_text('\n'.join(registration_failure_guards(lines)) + '\n', encoding='utf-8')
    print('Emitted %d configured direct callable bindings across %d modules and %d public headers in %d source file(s)'
          % (len(symbols), len(modules), len({public_header_include(symbol['headerPath']) for symbol in symbols}), len(outputs)))
    if not hasattr(args, 'project_module'):
        for entry in skipped_bindings:
            print('Skipped project binding ' + entry['symbol'] + ': ' + entry['type'] + ' ' + entry['reason'])
    args.project_registration_expectations = registration_ledger
    return skipped_bindings


def emit_enums(args):
    report = getattr(args, 'project_report', None) or mc.read(args.report)
    mc.restrict_target_availability(report['symbols'])
    candidates = (args.project_enum_registrations if hasattr(args, 'project_enum_registrations')
                  else mc.byte_enum_registrations(report, args.engine_root))
    known = []
    for entry in candidates:
        availability = entry['type'].get('targetAvailability')
        if availability is None:
            reason = unknown_enum_target_reason(entry['type']) or 'enum-target-availability-unknown'
            print('Rejected enum ' + mc.identity(entry['type']) + ': ' + reason)
            continue
        known.append(entry)
    candidates = known
    enums = [e for e in candidates if project_emission_symbol(
        dict(e['type'], headerPath=e.get('includeHeader', e['type']['headerPath'])), args)]
    if hasattr(args, 'project_module'):
        args.project_emitted_identities = {mc.identity(e['type']) for e in enums}
    registration_ledger = {}
    for entry in enums:
        for symbol in [entry['type']] + entry['values']:
            owner, _, name = symbol['canonicalName'].rpartition('::')
            registration_ledger[mc.identity(symbol)] = {'id': mc.identity(symbol), 'module': symbol['declaringModule'],
                'form': 'enum', 'targetAvailability': symbol.get('targetAvailability'),
                'expected': {'name': name, 'scope': owner, 'kind': symbol.get('family', mc.family(symbol)),
                    'catalogKind': 'enum_value' if symbol.get('declarationKind') == 'EnumConstantDecl' else 'enum',
                    'returnType': None, 'parameters': [], 'readOnly': False}}
    args.project_registration_expectations = registration_ledger
    if hasattr(args, 'project_module'):
        args.project_emitted_identities = set(registration_ledger)
    lines = ['// Generated by HeaderCollector generate_tests.py emit-enums; do not edit.',
             '#include "AngelscriptManualBindCoreRegistry.h"', '#include "AngelscriptBinds.h"',
             '#include "AngelscriptManager.h"', '#include "AngelscriptInclude.h"', '#include <type_traits>']
    for header in sorted({public_header_include(e.get('includeHeader', e['type']['headerPath'])) for e in enums}):
        lines.append('#include "' + header + '"')
    for index, entry in enumerate(enums):
        enum = entry['type']
        name = enum['canonicalName']
        scope, _, short = name.rpartition('::')
        guard = target_guard(enum)
        if any(target_guard(value) != guard for value in entry['values']):
            raise ValueError('enum value target availability differs: ' + name)
        if guard:
            lines.append('#if ' + guard)
        lines += ['// Native header SHA256: ' + entry['headerSha256']]
        if entry['underlyingType']:
            lines.append('static_assert(std::is_same<typename std::underlying_type<' + name
                         + '>::type, ' + entry['underlyingType'] + '>::value, "AutoBind enum requires proved native underlying type");')
        else:
            lines.append('static_assert(sizeof(' + name + ') == sizeof(int), "AutoBind enum requires native int width");')
        for value in entry['values']:
            constant = value['canonicalName']
            lines += ['static_assert(static_cast<int64>(' + constant + ') >= ' + ('-128' if entry['underlyingType'] is None or entry['underlyingType'].startswith('int') else '0') + ' && static_cast<int64>('
                      + constant + ') <= 127, "AutoBind enum value must fit signed byte");']
        lines += ['AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AutoBindEnum_' + str(index) + '(',
                  '    (int32)FAngelscriptBinds::EOrder::Late + 100, [] {',
                  '    using namespace AngelscriptAutoBind;',
                  '    const auto& Registry = FAutoBindRegistry::Get();',
                  '    if (!Registry.IsEnabled() || Registry.GetModuleMode(FName(TEXT("'
                  + enum['declaringModule'] + '"))) != EAutoBindModuleMode::Direct) return;',
                  '    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();',
                  '    if (Engine->GetTypeInfoByDecl("' + name + '")) return;',
                  '    FAngelscriptBinds::FNamespace Scope("' + scope + '");',
                  '    // native-enum: ' + mc.identity(enum),
                  '    auto Enum = FAngelscriptBinds::Enum("' + short + '");',
                  '    checkf(Enum.TypeId >= 0, TEXT("AutoBind enum registration failed: ' + name + '"));']
        for value in entry['values']:
            lines += ['    // native-enum-value: ' + mc.identity(value),
                      '    Enum["' + value['canonicalName'].rsplit('::', 1)[-1] + '"] = static_cast<int32>('
                      + value['canonicalName'] + ');']
        lines += ['});']
        if guard:
            lines.append('#endif')
    pathlib.Path(args.output).write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('Emitted %d native enum types and %d values' % (len(enums), sum(len(e['values']) for e in enums)))


def verify(args):
    """Check all pages of the existing MCP catalog export, including overloads."""
    plan, catalog = mc.read(args.plan), mc.read(args.catalog)
    pages = catalog if isinstance(catalog, list) else [catalog]
    observations, snapshot_ids, expected_counts = {}, set(), set()
    for page in pages:
        snapshot = page['snapshot']
        if not snapshot.get('ready') or snapshot.get('stale_after_failed_reload', True):
            raise ValueError('catalog snapshot must be ready and non-stale')
        snapshot_ids.add(snapshot['id'])
        expected_counts.add(page['total_matches'])
        for observation in page['symbols']:
            previous = observations.get(observation['id'])
            if previous is not None and previous != observation:
                raise ValueError('conflicting catalog observations')
            observations[observation['id']] = observation
    if len(snapshot_ids) != 1 or len(expected_counts) != 1 or len(observations) != next(iter(expected_counts)):
        raise ValueError('catalog pages must contain one complete query at one snapshot')
    failures = []
    checks = [dict(case, expected=expected)
              for case in plan['cases']
              for expected in (case['expected'].get('accessors', [])
                               if case['expected'].get('catalogKind') == 'static-field-accessors'
                               else [case['expected']])]
    for case in checks:
        expected = case['expected']
        matches = []
        for symbol in observations.values():
            if symbol.get('origin') != 'cpp' or symbol.get('available') is not True:
                continue
            scope = symbol.get('owner') if symbol.get('kind') in {'method', 'enum_value', 'property'} else symbol.get('namespace')
            field_case = expected['catalogKind'] == 'property-or-accessor'
            if field_case:
                is_property = symbol.get('kind') == 'property' and symbol.get('name') == expected['name']
                is_accessor = symbol.get('kind') == 'method' and symbol.get('name') in expected['accessorNames'] and symbol.get('name', '').startswith('Get')
                if scope != expected['scope'] or not (is_property or is_accessor):
                    continue
                if is_property:
                    matches.append(symbol)
                    continue
            elif symbol.get('name') != expected['name'] or symbol.get('kind') != expected['catalogKind'] or scope != expected['scope']:
                continue
            metadata = symbol.get('callable_metadata')
            if expected['returnType'] is None:
                if symbol['kind'] == ('enum_value' if expected['kind'] == 'enum-value' else 'enum'):
                    matches.append(symbol)
            elif metadata and metadata['return_type']['knownness'] == 'known' and metadata['return_type']['declaration'] == expected['returnType']:
                parameters = [{'type': p['declaration'], 'flags': p['flags']} for p in metadata['parameters']]
                if (all(p['knownness'] == 'known' for p in metadata['parameters']) and parameters == expected['parameters']
                        and metadata['read_only'] == expected['readOnly']
                        and ('returnFlags' not in expected or metadata['return_type']['flags'] == expected['returnFlags'])):
                    matches.append(symbol)
        if (not matches if expected['catalogKind'] == 'property-or-accessor' else len(matches) != 1):
            failures.append({'id': case['id'], 'exactMatches': len(matches)})
    mc.write(args.output, {'passed': not failures, 'checked': len(plan['cases']), 'failures': failures})
    return 1 if failures else 0


def project_enum_registrations(enum_report, classified_report, engine_root, editor_module_types, project_root=None):
    incomplete = {module for module, complete in enum_report.get('moduleCompleteness', {}).items() if not complete}
    skipped_incomplete = [{'module': enum['declaringModule'], 'enum': enum['canonicalName'],
        'reason': 'enum-owning-module-incomplete'} for enum in mc.enum_declarations(enum_report)
        if enum['declaringModule'] in incomplete]
    source = dict(enum_report, symbols=[s for s in enum_report['symbols'] if s['declaringModule'] not in incomplete])
    registrations = mc.byte_enum_registrations(source, engine_root, project_root)
    classified = {mc.identity(s): s for s in classified_report.get('symbols', [])}
    editor_headers = {(h['module'], h['header']): h for h in enum_report.get('headers', [])}
    accepted, rejected = [], list(skipped_incomplete)

    def rejection_reason(symbol):
        for exclusion in symbol.get('targetExclusions', {}).values():
            if exclusion.get('reason'):
                return exclusion['reason']
        return 'enum-target-availability-unknown'

    for entry in registrations:
        enum = entry['type']
        enum_info = classified.get(mc.identity(enum))
        availability = enum_info.get('targetAvailability') if enum_info else None
        if availability is not None and availability not in (['Editor'], ['Editor', 'Game']):
            rejected.append({'module': enum['declaringModule'], 'enum': enum['canonicalName'],
                             'reason': 'enum-target-availability-partial'})
            continue
        if availability is None:
            module_type = editor_module_types.get(enum['declaringModule'])
            header_key, _ = mc.resolve_enum_availability_header(enum, editor_headers)
            header = editor_headers.get(header_key, {})
            if module_type in {'Editor', 'EditorNoCommandlet', 'UncookedOnly'} and header.get('status') == 'collected':
                availability = ['Editor']
            else:
                rejected.append({'module': enum['declaringModule'], 'enum': enum['canonicalName'],
                                 'reason': rejection_reason(enum_info) if enum_info else 'enum-target-availability-unknown'})
                continue

        value_availabilities = []
        value_unknown = None
        # The classified input can intentionally omit enum constants. In that
        # case the joined enum input owns their complete target observations.
        normal_has_values = any(s.get('declarationKind') == 'EnumConstantDecl'
                                and (s.get('owner') == enum['canonicalName']
                                     or s.get('canonicalName', '').startswith(enum['canonicalName'] + '::'))
                                for s in classified_report.get('symbols', []))
        joined_values = (enum_info is not None and not normal_has_values
                         and enum_report.get('schemaVersion') == 1
                         and enum_report.get('targetAvailability', {}).get('editorTarget') == 'AutoBindCoverageEditor'
                         and enum_report.get('targetAvailability', {}).get('gameTarget') == 'AutoBindCoverage'
                         and enum.get('targetAvailability') in (['Editor'], ['Editor', 'Game'])
                         and all(v.get('targetAvailability') in (['Editor'], ['Editor', 'Game'])
                                 for v in entry['values']))
        for value in entry['values']:
            value_info = classified.get(mc.identity(value))
            if value_info is None and joined_values:
                value_info = value
            value_availability = value_info.get('targetAvailability') if value_info else None
            if value_availability is not None and value_availability not in (['Editor'], ['Editor', 'Game']):
                value_unknown = 'enum-target-availability-partial'
                break
            if value_availability is None:
                module_type = editor_module_types.get(value['declaringModule'])
                header = editor_headers.get((value['declaringModule'], value['headerPath']), {})
                if module_type in {'Editor', 'EditorNoCommandlet', 'UncookedOnly'} and header.get('status') == 'collected':
                    value_availability = ['Editor']
                else:
                    value_unknown = rejection_reason(value_info) if value_info else 'enum-target-availability-unknown'
                    break
            value_availabilities.append(value_availability)
        if value_unknown:
            rejected.append({'module': enum['declaringModule'], 'enum': enum['canonicalName'],
                             'reason': value_unknown})
            continue
        availability = (['Editor'] if availability == ['Editor'] or ['Editor'] in value_availabilities
                        else ['Editor', 'Game'])
        values = [dict(value, targetAvailability=availability) for value in entry['values']]
        accepted.append(dict(entry, type=dict(enum, targetAvailability=availability), values=values))

    for rejection in rejected:
        print('Rejected enum ' + rejection['module'] + '|' + rejection['enum'] + ': ' + rejection['reason'])
    return accepted, rejected


def validate_project_input(report, args):
    """Schema 1 publication also requires current module export proof."""
    if report.get('complete') is not True:
        raise ValueError('emit-project requires complete source collection')
    if report.get('linkProof', {}).get('scheme') != 'module-export-table-v1':
        raise ValueError('emit-project report lacks module linkProof; re-collect with the current Collector')
    missing = []
    if type(report.get('schemaVersion')) is not int or report['schemaVersion'] != 1:
        missing.append('schemaVersion=1 (observed %r)' % report.get('schemaVersion'))
    headers = report.get('dependencyHeaders')
    if not isinstance(headers, dict):
        missing.append('dependencyHeaders (Editor and Game per-header closure observations)')
    else:
        for target in ('Editor', 'Game'):
            records = headers.get(target)
            if not isinstance(records, list):
                missing.append('dependencyHeaders.' + target + ' array')
                continue
            for index, record in enumerate(records):
                label = 'dependencyHeaders.%s[%d]' % (target, index)
                if not isinstance(record, dict) or not isinstance(record.get('header'), str):
                    missing.append(label + '.header string')
                    continue
                label += ' (' + record['header'] + ')'
                if 'status' not in record:
                    missing.append(label + '.status')
                if record.get('status') != 'collected':
                    continue
                if (not isinstance(record.get('includedHeaders'), list)
                        or not all(isinstance(h, str) for h in record['includedHeaders'])):
                    missing.append(label + '.includedHeaders string array')
                digests = record.get('includedHeadersSha256')
                if not isinstance(digests, dict):
                    missing.append(label + '.includedHeadersSha256 object')
                else:
                    included = record.get('includedHeaders', [])
                    required = [record['header'], *included] if isinstance(included, list) else [record['header']]
                    for header in required:
                        if isinstance(header, str) and not isinstance(digests.get(header), str):
                            missing.append(label + '.includedHeadersSha256[' + header + ']')
    if missing:
        collector = pathlib.Path(__file__).with_name('module_collect.py').as_posix()
        raise ValueError('Invalid emit-project input format: classifier/availability schemaVersion=1 with '
            'dependency closure required; missing or incompatible: ' + '; '.join(missing)
            + '\nRe-collect BOTH targets with the current collector, rebuilt current helper and original inventory/UBT contexts '
            '(substitute the original collection paths/profile below; they are not stored in the report):\n'
            + '\n'.join('python "' + collector + '" collect --engine-root "' + args.engine_root.as_posix()
                + '" --inventory "<inventory.json>" --compile-commands "<' + target + '-compile_commands.json>"'
                + ' --helper "<rebuilt-current-helper>" --output-dir "<' + target + '-ir>" --engine-profile "<original-profile>"'
                + ' --tool-version "<original-tool-version>" --modules "<original-target-module-names>" --target ' + name
                for target, name in [('editor', 'AutoBindCoverageEditor'), ('game', 'AutoBindCoverage')])
            + '\nThen join: python "' + collector + '" availability --report "<editor-report.json>"'
            + ' --editor-ir "<editor-ir>/module-ir.json" --game-ir "<game-ir>/module-ir.json" --output "'
            + args.report.as_posix() + '"\nRe-run emit-project; do not add closure fields to an old report by hand.')


def empty_project_reasons(report, contract, dependency_rejections, skipped_bindings, rejected_enums):
    reasons = set()
    modules = {m['name'] for m in contract['modules']}
    for target, headers in report['dependencyHeaders'].items():
        for header in headers:
            if header.get('module') in modules and header['status'] != 'collected':
                reasons.add(header['header'] + ': ' + target + ': ' + header['status'])
    for entry in dependency_rejections:
        reasons.add(entry['header'] + ': ' + entry['target'] + ': ' + entry['reason'])
    for symbol in report['symbols']:
        if symbol['declaringModule'] not in modules:
            continue
        exclusions = [e['reason'] for e in symbol.get('targetExclusions', {}).values() if e.get('reason')]
        reasons.add(symbol['headerPath'] + ': ' + ', '.join(exclusions or [
            (symbol.get('reason') or 'no-eligible-binding-candidates') if symbol.get('disposition') not in {'direct', 'curated'} else
            'no-supported-emitter-for-selected-target-policy:' + contract['targetPolicy']]))
    by_identity = {mc.identity(s): s for s in report['symbols']}
    for entry in skipped_bindings:
        reasons.add(by_identity[entry['symbol']]['headerPath'] + ': ' + entry['type'] + ': ' + entry['reason'])
    for entry in rejected_enums:
        reasons.add(entry['module'] + '|' + entry['enum'] + ': ' + entry['reason'])
    for module in contract['modules']:
        if not any(s['declaringModule'] == module['name'] for s in report['symbols']):
            reasons.add(module['name'] + ': no-candidate-headers-in-input')
    return '\n'.join(sorted(reasons))


def _init_project_emission(args, reports, enums, available_modules, dependency_headers,
                           link_rejections, noncopyable, unsafe_headers, alias_modules):
    global _project_emission
    import project_selection
    _project_emission = (args, reports, enums, available_modules, dependency_headers,
        link_rejections, noncopyable, unsafe_headers, alias_modules,
        project_selection.HeaderOwners(args.project_root, args.engine_root, mc.read))


def _process_peak_rss():
    if os.name == 'nt':
        import ctypes
        ctypes.windll.kernel32.GetCurrentProcess.restype = ctypes.c_void_p
        peak = mc.launcher._windows_peak_rss(ctypes.windll.kernel32.GetCurrentProcess())
        if not peak:
            raise OSError('cannot query peak working set')
        return peak
    import resource
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return int(peak if sys.platform == 'darwin' else peak * 1024)


def generated_source_order(path):
    """Source-ID order of a group's translation units: published families first, appended families after.

    The extended-signature family is last, so adding it never renumbers an already published source."""
    return ('-extended-' in path.stem, '-shared-' in path.stem, '-text-' in path.stem,
            '-dependency-' in path.stem, '-exact-' in path.stem, path.name)


def _emit_project_group(task):
    args, reports, enums, available_modules, dependency_headers, link_rejections, noncopyable, unsafe_headers, alias_modules, owners = _project_emission
    module, family, kind = task
    emitter = {'Plain': plain_values.emit, 'Direct': emit_direct, 'Values': emit_values, 'Enums': emit_enums}[kind]
    output = args.output_dir.resolve()
    sources, registration_ledger, dependency_rejections, skipped_bindings = [], [], [], []
    directory = output / module['name'] / family / kind
    directory.mkdir(parents=True, exist_ok=True)
    emitted = directory / 'Bindings.cpp'
    options = SimpleNamespace(report=args.enum_report if kind == 'Enums' else args.report,
        output=emitted, engine_root=args.engine_root, project_root=args.project_root,
        project_module=module['name'], project_family=family,
        noncopyable_types=noncopyable, unsafe_template_headers=unsafe_headers,
        external_link_rejections=link_rejections,
        available_modules=available_modules[family],
        dependency_owners=owners, dependency_headers=dependency_headers, dependency_results={},
        project_report=reports['enum' if kind == 'Enums' else 'normal'],
        project_enum_registrations=enums, project_registration_expectations={}, product_alias_modules=alias_modules)
    # Existing emitters retain their standalone CLI diagnostics.
    with contextlib.redirect_stdout(io.StringIO()):
        result = emitter(options)
    emitted_ids = options.project_emitted_identities
    registration_ledger.extend(dict(entry, family=family) for entry in
        options.project_registration_expectations.values() if entry['id'] in emitted_ids)
    dependency_facts = [fact for identity, (facts, rejection) in options.dependency_results.items()
                        if identity in emitted_ids and rejection is None for fact in facts]
    dependency_rejections.extend(rejection for _, rejection in options.dependency_results.values()
                                 if rejection is not None)
    if kind in {'Plain', 'Values', 'Direct'} and result:
        skipped_bindings.extend(result)
    group_start = len(sources)
    for header in sorted(directory.glob('*.h')):
        unique_header = module['name'] + family + header.name
        sources.append({'id': 'Generated' + module['name'] + family + kind + 'Header',
            'path': header.relative_to(args.project_root.resolve()).as_posix(),
            'module': module['name'], 'sha256': hashlib.sha256(header.read_bytes()).hexdigest(),
            'destination': 'Public/' + unique_header,
            'impliedDependencies': dependency_facts,
            'targetAvailability': ['Editor'] if family == 'Editor' else ['Editor', 'Game']})
    # Appended exact-native shards must not shift the existing source IDs.
    cpp_paths = sorted(directory.glob('*.cpp'), key=generated_source_order)
    for index, path in enumerate(cpp_paths):
        text = path.read_text()
        if 'FAngelscriptBinds::FBind ' not in text:
            path.unlink()
            continue
        # Each module is generated independently; external FBind
        # symbols must remain unique across their translation units.
        text = text.replace('Bind_AutoBind', 'Bind_AutoBind' + module['name'] + family)
        for header in directory.glob('*.h'):
            unique_header = module['name'] + family + header.name
            text = text.replace(header.name, unique_header)
            text = text.replace('FPaths::GetPath(UTF8_TO_TCHAR(__FILE__)) / TEXT("../Public/' + unique_header + '")',
                'FPaths::ProjectDir() / TEXT("{{MODULE_PUBLIC_DIR}}/' + unique_header + '")')
        text = text.replace('TEXT("AngelscriptAutoBindGenerated")', 'TEXT("{{MODULE_NAME}}")')
        path.write_text(text)
        sources.append({'id': 'Generated' + module['name'] + family + kind + str(index),
            'path': path.relative_to(args.project_root.resolve()).as_posix(),
            'module': module['name'], 'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
            'impliedDependencies': dependency_facts,
            'targetAvailability': ['Editor'] if family == 'Editor' else ['Editor', 'Game']})
    # An identity belongs to the whole emitted group (including split shards).
    # Removing any member invalidates its static coverage claim.
    group = sources[group_start:]
    for source in group:
        source['nativeIdentities'] = sorted(emitted_ids)
        source['nativeIdentitySources'] = [entry['path'] for entry in group]
    return sources, registration_ledger, dependency_rejections, skipped_bindings


def _emit_project_sample(task):
    result = _emit_project_group(task)
    return result, _process_peak_rss()


def normalized_sources(sources):
    """Share each emitted dependency record once instead of per referencing TU."""
    table, index, groups, normalized = [], {}, {}, []
    for source in sources:
        facts = source.get('impliedDependencies')
        if facts is None:
            normalized.append(source)
            continue
        ids = groups.get(id(facts))
        if ids is None:
            ids = []
            for fact in facts:
                key = id(fact)
                found = index.get(key)
                if found is None:
                    found = len(table)
                    index[key] = found
                    table.append(fact)
                ids.append(found)
            groups[id(facts)] = ids
        entry = {key: value for key, value in source.items() if key != 'impliedDependencies'}
        entry['dependencyFactIds'] = ids
        normalized.append(entry)
    return {'schemaVersion': 2, 'dependencyFacts': table, 'sources': normalized}


def exclude_script_virtual_slots(report, slots):
    """Keep native call bindings off slots that script virtual overrides own.

    A script override is skipped at runtime when its slot is already a native
    script method, so these declarations get no call binding: they are reported as
    excluded, which also keeps them out of the Game static and dynamic payloads.
    """
    import plugin_coverage
    excluded = plugin_coverage.script_virtual_slot_exclusions(
        report['symbols'], report.get('inheritanceEdges', []), slots)
    count = 0
    for symbol in report['symbols']:
        if symbol.get('disposition') == 'direct' and mc.identity(symbol) in excluded:
            symbol['disposition'], symbol['reason'] = 'excluded', plugin_coverage.SCRIPT_VIRTUAL_SLOT_REASON
            count += 1
    print('Script virtual override slots: %d call bindings excluded' % count, flush=True)
    return count


SCRIPT_VIRTUAL_SHADOW_LIST_LIMIT = 20


def report_shadowed_script_virtual_slots(report, slots):
    """Name batch override slots that a kept call binding will shadow at runtime.

    Batch scopes never remove call bindings (one scope can touch thousands), so the
    runtime skips these slots' overrides and falls back to the native implementation.
    That must not be silent: count them and list the first few in the log and the report.
    """
    import plugin_coverage
    bound = [s for s in report['symbols'] if s.get('disposition') == 'direct' and s.get('targetAvailability')]
    matches = plugin_coverage.script_virtual_slot_matches(bound, report.get('inheritanceEdges', []), slots)
    shadowed = sorted({plugin_coverage.script_virtual_slot_text(slots[index])
                       for indexes in matches.values() for index in indexes})
    if shadowed:
        listed = shadowed[:SCRIPT_VIRTUAL_SHADOW_LIST_LIMIT]
        report['scriptVirtualShadowedSlots'] = {'reason': plugin_coverage.SCRIPT_VIRTUAL_SHADOW_REASON,
                                                'count': len(shadowed), 'listed': listed}
        print('Script virtual batch slots shadowed by call bindings (%s): %d; first %d:'
              % (plugin_coverage.SCRIPT_VIRTUAL_SHADOW_REASON, len(shadowed), len(listed)), flush=True)
        for text in listed:
            print('  ' + text, flush=True)
    return len(shadowed)


def coverage_scope(symbol):
    """The registry coverage tool's eligible function scope.

    Mirrors the coverage tool's scope rules: exported API-macro functions that
    are not deleted, template-dependent, UHT-generated, inline or virtual. The
    ledger names the reason of every such symbol without an Editor registration
    so coverage recomputation reports not-emitted:<reason> instead of an
    evidence-less bucket.
    """
    return (symbol.get('declarationKind') in {'CXXMethod', 'FunctionDecl', 'ConversionFunction', 'CXXConversion'}
            and symbol.get('exported')
            and re.fullmatch(r'\w+_API', symbol.get('exportMacro') or '')
            and not (symbol.get('deleted') or symbol.get('templateDependent') or symbol.get('countingExclusion')
                     or symbol.get('generated') or symbol.get('inline') or symbol.get('virtual')))


def emit_project(args):
    """Use the existing emitters with one selected native owner/target per TU."""
    started = time.perf_counter()
    cpu_started = time.process_time()
    import project_selection
    contract = project_selection.load(args.project_root, args.engine_root, mc.read)
    if contract is None:
        raise ValueError('project selection is required before emitting bindings')
    sources = []
    print('Project emission before IR process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    reports = {'normal': mc.read(args.report), 'enum': mc.read(args.enum_report)}
    print('Project emission IR read: %.2fs' % (time.perf_counter() - started), flush=True)
    print('Project emission after IR process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    validation_started = time.perf_counter()
    validate_project_input(reports['normal'], args)
    reports['normal']['enabledBindingModules'] = sorted(mc.enabled_binding_modules(
        args.project_root / 'Config/DefaultAngelscriptAutoBind.ini'))
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    owners = project_selection.HeaderOwners(args.project_root, args.engine_root, mc.read)
    dependency_headers = reports['normal'].get('dependencyHeaders', {})
    dependency_headers = {target: {h['header']: h for h in dependency_headers.get(target, [])}
                          for target in ('Editor', 'Game')}
    dependency_rejections = []
    accepted_dependencies = set()
    planned_candidates = {mc.identity(s) for s in mc.binding_candidates(reports['normal'])}
    if getattr(args, 'script_virtual_slots', None):
        exclude_script_virtual_slots(reports['normal'], args.script_virtual_slots)
    for symbol in reports['normal']['symbols']:
        if symbol.get('disposition') not in {'direct', 'curated'} or not symbol.get('targetAvailability'):
            continue
        accepted = []
        for target in symbol['targetAvailability']:
            dependency_key = (target, symbol['declaringModule'], symbol.get('declarationKind'),
                              symbol['headerPath'], symbol.get('returnHeaderPath'),
                              symbol.get('definitionIncludeHeader'))
            if dependency_key not in accepted_dependencies:
                _, rejection = project_selection.binding_dependencies(
                    symbol, dependency_headers[target], owners, target)
                if rejection is None:
                    accepted_dependencies.add(dependency_key)
            else:
                rejection = None
            if rejection is None:
                accepted.append(target)
            else:
                dependency_rejections.append(rejection)
                symbol.setdefault('targetExclusions', {})[target] = rejection
        symbol['targetAvailability'] = accepted or None
        if not accepted:
            symbol['disposition'] = 'unsupported'
            symbol['reason'] = 'project-binding-dependency-unavailable'
    if getattr(args, 'script_virtual_batch_slots', None):
        report_shadowed_script_virtual_slots(reports['normal'], args.script_virtual_batch_slots)
    dependency_at = time.perf_counter()
    print('Project emission validation and dependencies: %.2fs' % (dependency_at - validation_started), flush=True)
    plugin_types = reports['enum'].get('pluginSelection', {}).get('moduleTypes', {})
    enums, rejected_enums = project_enum_registrations(reports['enum'], reports['normal'],
                                                       args.engine_root, plugin_types, args.project_root)
    available_modules = {family: project_available_modules(args.project_root, contract, family)
                         for family in ('Runtime', 'Editor')}
    skipped_bindings = []
    registration_ledger = []
    mc.restrict_game_native_links(reports['normal'])
    link_rejections = mc.external_native_link_rejections(reports['normal'], args.engine_root, args.project_root)

    def check_dependency(symbol, target):
        _, rejection = project_selection.binding_dependencies(symbol, dependency_headers[target], owners, target)
        if rejection is not None:
            dependency_rejections.append(rejection)
        return rejection is None

    dependent = list(plain_values.dependency_calls(reports['normal']))
    plain_values.prepare(reports['normal'])
    skipped_bindings.extend(plain_values.prepare_dependency_calls(reports['normal'], dependent, check_dependency))
    noncopyable = noncopyable_native_types(reports['normal'])
    unsafe_headers = exported_template_headers(reports['normal'], args)
    print('Project emission remaining preparation: %.2fs' % (time.perf_counter() - dependency_at), flush=True)
    print('Project emission preparation: %.2fs' % (time.perf_counter() - started), flush=True)
    emission_started = time.perf_counter()
    tasks = [(module, family, kind) for module in contract['modules']
             for family in (['Editor'] if module['type'] in project_selection.EDITOR_TYPES else ['Runtime', 'Editor'])
             if not (family == 'Editor' and contract['targetPolicy'] == 'Runtime')
             for kind in ('Plain', 'Direct', 'Values', 'Enums')]
    if tasks:
        # Emitters apply these idempotent restrictions to their report. Apply them
        # in the parent too, so the final report matches serial emission.
        mc.restrict_target_availability(reports['normal']['symbols'])
        mc.restrict_target_availability(reports['enum']['symbols'])
    state = (args, reports, enums, available_modules, dependency_headers,
             link_rejections, noncopyable, unsafe_headers, product_alias_modules() if tasks else [])
    limit = min(len(tasks) or 1, os.cpu_count() or 1, getattr(args, 'jobs', None) or (os.cpu_count() or 1),
                61 if os.name == 'nt' else len(tasks) or 1)
    print('Project emission before workers process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    if limit > 1:
        # Measure one completed task in an isolated worker before sizing the
        # remaining pool. Each spawned worker receives the full parsed reports.
        with concurrent.futures.ProcessPoolExecutor(max_workers=1, mp_context=multiprocessing.get_context('spawn'),
                initializer=_init_project_emission, initargs=state) as pool:
            first, peak = pool.submit(_emit_project_sample, tasks[0]).result()
        print('Project emission after sample process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
        available = mc.launcher.available_memory()
        workers = max(1, min(limit, available * 3 // 5 // peak, len(tasks) - 1))
        print('Project emission sample worker peak RSS: %d bytes; available: %d bytes' % (peak, available), flush=True)
        print('Project emission workers: %d' % workers, flush=True)
        with concurrent.futures.ProcessPoolExecutor(max_workers=workers, mp_context=multiprocessing.get_context('spawn'),
                initializer=_init_project_emission, initargs=state) as pool:
            groups = [first, *pool.map(_emit_project_group, tasks[1:])]
        print('Project emission after workers process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    else:
        print('Project emission workers: 1', flush=True)
        _init_project_emission(*state)
        groups = list(map(_emit_project_group, tasks))
    for group_sources, ledger, rejections, skips in groups:
        sources.extend(group_sources)
        registration_ledger.extend(ledger)
        dependency_rejections.extend(rejections)
        skipped_bindings.extend(skips)
    print('Project emission bindings: %.2fs' % (time.perf_counter() - emission_started), flush=True)
    translation_units = sum(source['path'].endswith('.cpp') for source in sources)
    if (contract['modules'] or contract['plugins'] or contract['engineModules']) and not translation_units:
        raise ValueError('emit-project produced 0 translation units for a non-empty selection; per-header skip reasons:\n'
            + empty_project_reasons(reports['normal'], contract, dependency_rejections, skipped_bindings, rejected_enums))
    # The enum input and emission-only indexes can be large and are no longer
    # needed once all worker groups have been merged.
    enum_count = len(enums)
    del reports['enum'], state, enums, available_modules, dependency_headers
    del link_rejections, noncopyable, unsafe_headers, owners, groups
    output_started = time.perf_counter()
    sources_path = output / 'sources.json'
    sources_path.parent.mkdir(parents=True, exist_ok=True)
    with sources_path.open('w', encoding='utf-8') as stream:
        json.dump(normalized_sources(sources), stream, ensure_ascii=True, separators=(',', ':'))
        stream.write('\n')
    print('Project emission after sources process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    emitted_keys = {entry['id'] for entry in registration_ledger if 'Editor' in (entry.get('targetAvailability') or [])}
    skips_by_id = {entry['symbol']: entry for entry in skipped_bindings}
    reasons = {identity: entry['reason'] for identity, entry in skips_by_id.items()}
    unregistered_types = {'dependency-type-registration-required', 'owner-type-registration-required',
                          'script-template-argument-not-registered'}
    ledger = {'schemaVersion': 1, 'cppFunctionIdentityVersion': 1, 'target': 'Editor',
        'registrations': registration_ledger,
        'notEmitted': [{'id': mc.identity(s), 'reason': reasons.get(mc.identity(s),
            s['reason'] if s.get('reason') in unregistered_types else
            s.get('reason', 'not-emitted') if (s.get('disposition') != 'direct' and mc.identity(s) not in planned_candidates) else
            'not-registered-in-editor-build' if 'Editor' not in (s.get('targetAvailability') or []) else
            s.get('reason', 'not-emitted') if s.get('disposition') != 'direct' else 'registration-expectation-not-produced'),
            # Backfilled coverage-scope entries also carry the classifier disposition;
            # the pre-existing entry shapes stay unchanged.
            **({'disposition': s.get('disposition')}
               if not (mc.identity(s) in planned_candidates or s.get('reason') in unregistered_types) else {}),
            **({key: skips_by_id[mc.identity(s)][key] for key in
                ('nativeFieldType', 'manualType', 'manualBinding', 'manualModule', 'manualDeclaration')}
               if reasons.get(mc.identity(s)) in {'manual-readonly', 'manual-ref-accessor',
                                                   'manual-type-mismatch', 'manual-accessor'} else {})}
            for s in reports['normal']['symbols'] if (mc.identity(s) in planned_candidates
                or s.get('reason') in unregistered_types
                or (coverage_scope(s) and s.get('disposition') != 'direct'))
                and mc.identity(s) not in emitted_keys]}
    mc.write(output / 'registration-expectations.json', ledger)
    print('Project emission after ledger process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    reports['normal']['projectDependencyClosure'] = {
        target: sorted({fact['module'] for source in sources for fact in source.get('impliedDependencies', [])
                        if fact['target'] == target and project_selection.link_dependency(fact)
                        and (target != 'Game' or fact.get('plugin') is not None
                             or not fact['rule'].startswith('Engine/Source/Developer/'))})
        for target in ('Editor', 'Game')}
    reports['normal']['skippedBindings'] = skipped_bindings
    # This report can exceed a gigabyte; stream it to avoid holding a second
    # complete JSON string alongside the parsed report.
    with (output / 'binding-report.json').open('w', encoding='utf-8') as stream:
        json.dump(reports['normal'], stream, ensure_ascii=True, indent=2)
        stream.write('\n')
    print('Project emission after binding report process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)
    mc.write(output / 'dependency-closure.json', {
        'Editor': sorted({f['module'] for s in sources for f in s.get('impliedDependencies', [])
                          if project_selection.link_dependency(f)}),
        'Game': sorted({f['module'] for s in sources if 'Game' in s['targetAvailability']
                        for f in s.get('impliedDependencies', []) if project_selection.link_dependency(f)
                        and f['target'] == 'Game' and (f.get('plugin') is not None
                        or not f['rule'].startswith('Engine/Source/Developer/'))}),
        'definitionSupportRequests': sorted({entry['type'] for entry in skipped_bindings
                                            if entry.get('reason') == 'complete-type-definition-not-collected'}),
        'skippedBindings': list({json.dumps(item, sort_keys=True): item for item in dependency_rejections + skipped_bindings}.values())})
    print('Project emission reports and write: %.2fs' % (time.perf_counter() - output_started), flush=True)
    for entry in sorted(skipped_bindings, key=lambda item: (item['symbol'], item['type'], item['reason'])):
        print('Skipped project binding ' + entry['symbol'] + ': ' + entry['type'] + ' ' + entry['reason'])
    print('Project enums: %d eligible, %d rejected for unknown target availability'
          % (enum_count, len(rejected_enums)))
    print('Emitted %d project-owned translation units for %d selected native modules' % (translation_units, len(contract['modules'])))
    print('Project emission total: %.2fs' % (time.perf_counter() - started), flush=True)
    print('Project emission parent CPU: %.2fs' % (time.process_time() - cpu_started), flush=True)
    print('Project emission parent process lifetime peak RSS: %d bytes' % _process_peak_rss(), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('generate')
    p.add_argument('--report', required=True, type=pathlib.Path)
    p.add_argument('--output-dir', required=True, type=pathlib.Path)
    p.add_argument('--expectations', type=pathlib.Path)
    p.set_defaults(run=generate)
    p = sub.add_parser('emit-values')
    p.add_argument('--report', required=True, type=pathlib.Path)
    p.add_argument('--output', required=True, type=pathlib.Path)
    p.set_defaults(run=emit_values)
    p = sub.add_parser('emit-direct')
    p.add_argument('--report', required=True, type=pathlib.Path)
    p.add_argument('--output', required=True, type=pathlib.Path)
    p.set_defaults(run=emit_direct)
    p = sub.add_parser('emit-enums')
    for name in ['report', 'engine-root', 'output']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.set_defaults(run=emit_enums)
    p = sub.add_parser('emit-project')
    for name in ['report', 'enum-report', 'project-root', 'engine-root', 'output-dir']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.add_argument('--jobs', type=int, help='maximum workers (default: logical CPUs and available memory)')
    p.set_defaults(run=emit_project)
    p = sub.add_parser('verify')
    for name in ['plan', 'catalog', 'output']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.set_defaults(run=verify)
    args = parser.parse_args()
    return args.run(args) or 0


if __name__ == '__main__':
    raise SystemExit(main())

# SPDX-License-Identifier: MPL-2.0
"""Project qualified value predicates into one cached registration/native-call plan."""
import hashlib
import json
import re

import module_collect as mc
from registration_expectations import record_cpp_identity

RULE = 'registered-owned-value-const-bool-query'


def plan(symbols, catalog=None):
    entries = []
    for s in symbols:
        if s.get('reason') != RULE or s.get('disposition') != 'direct':
            continue
        owner, _, name = s['canonicalName'].rpartition('::')
        input_type = mc.owned_value_const_bool_input(s)
        if not input_type:
            raise ValueError('owned input is missing: ' + mc.identity(s))
        identity = s.get('id', mc.identity(s))
        entries.append(dict(id=identity, key=hashlib.sha256(identity.encode()).hexdigest()[:16],
                            module=s['declaringModule'], owner=owner, name=name, input=input_type,
                            declaration='bool ' + name + '(' + input_type + ' Input) const',
                            normalizedSignature=s.get('normalizedSignature', s.get('parameterSignature', '')),
                            targets=s.get('targetAvailability', ['Editor', 'Game']),
                            semantics='owning-input-copy', route='typed-index'))
    entries.sort(key=lambda e: e['id'])
    if len({e['id'] for e in entries}) != len(entries):
        raise ValueError('duplicate native identity')
    result = dict(schema=1, rule=RULE + ':v1', catalog=catalog or {}, entries=entries)
    result['digest'] = hashlib.sha256(json.dumps(result, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    return result


def render(symbols, catalog, target_guard, family='Standalone'):
    modules = sorted({s['declaringModule'] for s in symbols})
    if not modules:
        raise ValueError('owned-value plan has no declaring module')
    module_suffix = '_'.join(modules + [family])
    if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*(?:_[A-Za-z_][A-Za-z0-9_]*)*', module_suffix):
        raise ValueError('invalid module name for generated plan symbols: ' + module_suffix)
    namespace_name = 'AutoBindOwnedPlan_' + module_suffix
    value = plan(symbols, catalog)
    text = json.dumps(value, sort_keys=True, separators=(',', ':'))
    game = plan([s for s in symbols if target_guard(s) in (None, '!WITH_EDITOR')], catalog)
    game_text = json.dumps(game, sort_keys=True, separators=(',', ':'))
    guards = {s.get('id', mc.identity(s)): target_guard(s) for s in symbols}
    lines = [
        '#include "AngelscriptAutoBindOwnedCalls.h"',
        '#include "StaticJIT/StaticJITBinds.h"',
        '#include "Dom/JsonObject.h"',
        '#include "Serialization/JsonSerializer.h"',
        '#include "Misc/FileHelper.h"',
        '#include "Misc/Paths.h"',
        '#include "Misc/SecureHash.h"',
        '#include "Misc/EngineVersion.h"',
        '#include "Modules/ModuleManager.h"',
        '#include "HAL/FileManager.h"',
        '#include <type_traits>',
        '#include "AngelscriptType.h"',
        'namespace ' + namespace_name + ' {',
    ]
    if game['entries'] != value['entries']:
        lines += ['#if WITH_EDITOR',
                  'static const TCHAR* PlanText = TEXT(R"ABPLAN(' + text + ')ABPLAN");',
                  '#else',
                  'static const TCHAR* PlanText = TEXT(R"ABPLAN(' + game_text + ')ABPLAN");',
                  '#endif']
    else:
        lines += ['static const TCHAR* PlanText = TEXT(R"ABPLAN(' + text + ')ABPLAN");']
    runtime = RUNTIME.replace('AutoBindOwnedPlan', namespace_name)
    runtime = runtime.replace('FAutoBindPlanCacheTest', 'FAutoBindPlanCacheTest_' + module_suffix)
    runtime = runtime.replace('"AngelscriptAutoBind.Generated.PlanCache"',
                              '"AngelscriptAutoBind.Generated.PlanCache.' + module_suffix + '"')
    lines += runtime.splitlines()
    elements = {s.get('id', mc.identity(s)): mc.owned_value_const_bool_element(s) for s in symbols}
    for e in value['entries']:
        k, owner, inp = e['key'], e['owner'], e['input']
        element = elements[e['id']]
        if guards[e['id']]:
            lines += ['#if ' + guards[e['id']]]
        lines += [
            'static bool Lifecycle_' + k + '(asIScriptEngine* Engine) {',
            '    static_assert(std::is_copy_constructible<' + inp + '>::value && std::is_destructible<' + inp + '>::value, "AutoBind input requires native copy/destruction");']
        if element:
            lines += ['    static_assert(std::is_copy_constructible<' + element + '>::value && std::is_destructible<' + element + '>::value, "AutoBind array element requires native copy/destruction");',
                      '    const auto Usage = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl("' + inp + '"));',
                      '    if (!Usage.IsValid() || Usage.SubTypes.Num() != 1 || !Usage.CanConstruct() || !Usage.CanCopy() || !Usage.CanDestruct()) return false;']
        lines += [
            '    return Lifecycle(Engine, "' + owner + '", ' + owner + '::StaticStruct(), false)',
            '        && Lifecycle(Engine, "' + (element or inp) + '", ' + (element or inp) + '::StaticStruct(), true);',
            '}',
            'static void Register_' + k + '(const ANSICHAR* Declaration) {',
            '    FAngelscriptBinds::ExistingClass("' + owner + '").Method(Declaration, &AutoBindOwnedCalls::Call_' + k + ');',
            *record_cpp_identity(e['id'], '    '),
            '#if AS_CAN_GENERATE_JIT',
            '    if (FAngelscriptManager::bGeneratePrecompiledData) {',
            '        const ANSICHAR* Header = FScriptFunctionNativeForm::AllocateAnsiTypeName(',
            '            FPaths::ConvertRelativePathToFull(FPaths::GetPath(UTF8_TO_TCHAR(__FILE__)) / TEXT("../Public/AngelscriptAutoBindOwnedCalls.h")));',
            '        SCRIPT_NATIVE_FUNCTION_HEADER("AutoBindOwnedCalls::Call_' + k + '", false, Header);',
            '        checkf(FScriptFunctionNativeForm::GetNativeForm(FAngelscriptBinds::GetPreviousBind()), TEXT("AutoBind typed native form missing"));',
            '        UE_LOG(LogTemp, Display, TEXT("AutoBind typed native form: ' + k + '"));',
            '    }',
            '#endif',
            '}',
        ]
        if guards[e['id']]:
            lines += ['#endif']
    lines += ['static const FEntry Index[] = {']
    for e in value['entries']:
        if guards[e['id']]:
            lines += ['#if ' + guards[e['id']]]
        lines += ['    {"' + e['key'] + '", "' + e['module'] + '", "' + e['owner'] + '", "' + e['name'] + '", "' + e['input'] + '", "' + e['declaration'] + '", &Lifecycle_' + e['key'] + ', &Register_' + e['key'] + '},']
        if guards[e['id']]:
            lines += ['#endif']
    lines += ['};', '}',
              'AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AutoBindOwnedPlan_' + module_suffix + '(',
              '    (int32)FAngelscriptBinds::EOrder::Late + 20000, [] {',
              '    ' + namespace_name + '::Install(' + namespace_name + '::Index, UE_ARRAY_COUNT(' + namespace_name + '::Index));',
              '});']
    if not game['entries']:
        lines = ['#if WITH_EDITOR'] + lines + ['#endif']
    elif value['entries'] and all(guards[e['id']] == '!WITH_EDITOR' for e in value['entries']):
        lines = ['#if !WITH_EDITOR'] + lines + ['#endif']
    return lines


def header(symbols, include, target_guard):
    value = plan(symbols)
    lines = ['// Generated typed materialization; both backends preserve owning input copies.', '#pragma once']
    includes = {}
    for s in symbols:
        if s.get('reason') != RULE or s.get('disposition') != 'direct':
            continue
        h, guard = include(s['headerPath']), target_guard(s)
        if h not in includes or guard is None:
            includes[h] = guard
    for h, guard in sorted(includes.items()):
        if guard:
            lines += ['#if ' + guard]
        lines += ['#include "' + h + '"']
        if guard:
            lines += ['#endif']
    guards = {s.get('id', mc.identity(s)): target_guard(s) for s in symbols if s.get('reason') == RULE}
    lines += ['namespace AutoBindOwnedCalls {']
    for e in value['entries']:
        guard = guards[e['id']]
        if guard:
            lines += ['#if ' + guard]
        lines += ['inline bool Call_' + e['key'] + '(const ' + e['owner'] + '* Value, ' + e['input'] + ' Input) {',
                  '    return Value->' + e['name'] + '(Input);', '}']
        if guard:
            lines += ['#endif']
    return '\n'.join(lines + ['}', ''])


RUNTIME = r'''
struct FEntry {
    const ANSICHAR* Key;
    const ANSICHAR* Module;
    const ANSICHAR* Owner;
    const ANSICHAR* Name;
    const ANSICHAR* Input;
    const ANSICHAR* Declaration;
    bool (*CheckLifecycle)(asIScriptEngine*);
    void (*Register)(const ANSICHAR*);
};
static bool Lifecycle(asIScriptEngine* Engine, const char* Declaration,
                      const UScriptStruct* NativeStruct, bool bNeedsCopy) {
    auto* Type = Engine->GetTypeInfoByDecl(Declaration);
    if (!Type || !NativeStruct || (Type->GetFlags() & asOBJ_VALUE) == 0
        || (Type->GetFlags() & (asOBJ_REF | asOBJ_SCRIPT_OBJECT)) != 0
        || Type->GetUserData() != NativeStruct) return false;
    if (!bNeedsCopy) return true;
    bool bCopy = (Type->GetFlags() & asOBJ_POD) != 0;
    bool bDestruct = bCopy;
    for (asUINT I = 0; I < Type->GetBehaviourCount(); ++I) {
        asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;
        auto* Function = Type->GetBehaviourByIndex(I, &Behaviour);
        if (!Function || Function->GetReturnTypeId() != asTYPEID_VOID) continue;
        if (Behaviour == asBEHAVE_DESTRUCT && Function->GetParamCount() == 0) bDestruct = true;
        if (Behaviour != asBEHAVE_CONSTRUCT || Function->GetParamCount() != 1) continue;
        int TypeId = -1; asDWORD Flags = 0;
        if (Function->GetParam(0, &TypeId, &Flags) >= 0 && TypeId == Type->GetTypeId()
            && (Flags == (asTM_INREF | asTM_CONST) || Flags == (asTM_INOUTREF | asTM_CONST))) bCopy = true;
    }
    return bCopy && bDestruct;
}
static bool HasExisting(asIScriptEngine* Engine, asITypeInfo* Type, const FEntry& Entry) {
    for (auto* Current = Type; Current; Current = Current->GetBaseType()) {
        for (asUINT I = 0; I < Current->GetMethodCount(); ++I) {
            auto* F = Current->GetMethodByIndex(I);
            asDWORD ReturnFlags = 0, Flags = 0; int InputId = -1;
            if (F && FCStringAnsi::Strcmp(F->GetName(), Entry.Name) == 0
                && F->GetReturnTypeId(&ReturnFlags) == Engine->GetTypeIdByDecl("bool") && ReturnFlags == 0
                && F->GetParamCount() == 1 && F->GetParam(0, &InputId, &Flags) >= 0
                && InputId == Engine->GetTypeIdByDecl(Entry.Input)
                && (Flags == 0 || Flags == asTM_CONST || Flags == (asTM_INREF | asTM_CONST)
                    || Flags == (asTM_INOUTREF | asTM_CONST))) return true;
        }
    }
    return false;
}
static bool ReadCache(const FString& Text, const FString& Identity, FString& OutPlan) {
    TSharedPtr<FJsonObject> Cache;
    FString FoundIdentity, FoundPlan;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Cache) || !Cache.IsValid()
        || !Cache->TryGetStringField(TEXT("identity"), FoundIdentity)
        || !Cache->TryGetStringField(TEXT("plan"), FoundPlan)
        || FoundIdentity != Identity || FoundPlan != PlanText) return false;
    OutPlan = FoundPlan;
    return true;
}
#if WITH_EDITOR
static FString ModuleDigest(const FString& Name) {
    FModuleStatus Status;
    if (!FModuleManager::Get().QueryModule(FName(*Name), Status)) return FString();
    const FString File = Status.FilePath;
    TArray<uint8> Bytes;
    if (File.IsEmpty() || !FFileHelper::LoadFileToArray(Bytes, *File)) return FString();
    uint8 Digest[FSHA1::DigestSize];
    FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num(), Digest);
    return BytesToHex(Digest, FSHA1::DigestSize);
}
#endif
static void Install(const FEntry* Entries, int32 Count) {
    using namespace AngelscriptAutoBind;
    const auto& Registry = FAutoBindRegistry::Get();
    if (!Registry.IsEnabled()) return;
#if WITH_EDITOR
    FString Identity = FEngineVersion::Current().ToString();
    TSet<FString> Modules = {TEXT("AngelscriptCode"), TEXT("AngelscriptAutoBindGenerated")};
    for (int32 I = 0; I < Count; ++I) Modules.Add(ANSI_TO_TCHAR(Entries[I].Module));
    TArray<FString> Names = Modules.Array(); Names.Sort();
    bool bCanCache = true;
    for (const FString& Name : Names) {
        const FString Digest = ModuleDigest(Name);
        bCanCache &= !Digest.IsEmpty();
        Identity += TEXT("|") + Name + TEXT(":") + Digest;
    }
#endif
    FString SelectedPlan = PlanText;
#if WITH_EDITOR
    const FString CachePath = FPaths::ProjectSavedDir() / TEXT("AngelscriptAutoBind/OwnedPlan.json");
    FString Cached;
    const bool bHit = bCanCache && FFileHelper::LoadFileToString(Cached, *CachePath)
        && ReadCache(Cached, Identity, SelectedPlan);
    UE_LOG(LogTemp, Display, TEXT("AutoBind plan cache: %s"), bHit ? TEXT("hit") : TEXT("miss/rejected"));
    if (!bHit && bCanCache) {
        auto Cache = MakeShared<FJsonObject>();
        Cache->SetStringField(TEXT("identity"), Identity);
        Cache->SetStringField(TEXT("plan"), PlanText);
        FString Text; FJsonSerializer::Serialize(Cache, TJsonWriterFactory<>::Create(&Text));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(CachePath), true);
        FFileHelper::SaveStringToFile(Text, *CachePath);
    }
#endif
    TSharedPtr<FJsonObject> Plan;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(SelectedPlan), Plan) || !Plan.IsValid()) return;
    const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
    if (!Plan->TryGetArrayField(TEXT("entries"), Rows) || Rows->Num() != Count) return;
    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
    int32 Registered = 0, Existing = 0;
    for (const auto& Row : *Rows) {
        const auto Object = Row->AsObject();
        FString Key, Declaration;
        if (!Object.IsValid() || !Object->TryGetStringField(TEXT("key"), Key)
            || !Object->TryGetStringField(TEXT("declaration"), Declaration)) continue;
        const FEntry* Entry = nullptr;
        for (int32 I = 0; I < Count; ++I)
            if (Key == ANSI_TO_TCHAR(Entries[I].Key)) { Entry = &Entries[I]; break; }
        if (!Entry || Declaration != ANSI_TO_TCHAR(Entry->Declaration)) {
            UE_LOG(LogTemp, Error, TEXT("AutoBind plan entry missing/mismatched typed materialization: %s"), *Key);
            continue;
        }
        if (Registry.GetModuleMode(FName(Entry->Module)) != EAutoBindModuleMode::Direct) continue;
        auto* Type = Engine->GetTypeInfoByDecl(Entry->Owner);
        if (!Type || !Entry->CheckLifecycle(Engine)) {
            UE_LOG(LogTemp, Error, TEXT("AutoBind plan lifecycle rejected: %s"), *Key); continue;
        }
        if (HasExisting(Engine, Type, *Entry)) { ++Existing; continue; }
        FTCHARToUTF8 Signature(*Declaration);
        Entry->Register(Signature.Get()); ++Registered;
    }
    UE_LOG(LogTemp, Display, TEXT("AutoBind plan installed: registered=%d existing=%d entries=%d"), Registered, Existing, Count);
}
#if WITH_DEV_AUTOMATION_TESTS
}
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindPlanCacheTest, "AngelscriptAutoBind.Generated.PlanCache",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindPlanCacheTest::RunTest(const FString&) {
    auto Cache = MakeShared<FJsonObject>();
    Cache->SetStringField(TEXT("identity"), TEXT("module+sdk"));
    Cache->SetStringField(TEXT("plan"), AutoBindOwnedPlan::PlanText);
    FString Text, Out; FJsonSerializer::Serialize(Cache, TJsonWriterFactory<>::Create(&Text));
    TestTrue(TEXT("same identities accepted"), AutoBindOwnedPlan::ReadCache(Text, TEXT("module+sdk"), Out));
    TestFalse(TEXT("module/SDK drift rejected"), AutoBindOwnedPlan::ReadCache(Text, TEXT("changed"), Out));
    Text.ReplaceInline(TEXT("owning-input-copy"), TEXT("borrowed-input"));
    TestFalse(TEXT("plan/rule drift rejected"), AutoBindOwnedPlan::ReadCache(Text, TEXT("module+sdk"), Out));
    TestFalse(TEXT("malformed cache rejected"), AutoBindOwnedPlan::ReadCache(TEXT("{"), TEXT("module+sdk"), Out));
    return true;
}
namespace AutoBindOwnedPlan {
#endif
'''


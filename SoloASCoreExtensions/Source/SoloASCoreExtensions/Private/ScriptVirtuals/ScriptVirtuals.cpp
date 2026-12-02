// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "ScriptVirtuals.h"
#include "AngelscriptManager.h"
#include "AngelscriptExecutionQuiescence.h"
#include "AngelscriptCoreExtensionPoints.h"
#include "AngelscriptCodeModule.h"
#include "AngelscriptType.h"
#include "ClassGenerator/ASClass.h"
#include "ClassGenerator/AngelscriptClassGenerator.h"
#include "Lambda/ExplicitCaptureLambdaExtension.h"
#include "Preprocessor/AngelscriptPreprocessor.h"
#include "Misc/FileHelper.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Internationalization/Regex.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#endif
#include "StartAngelscriptHeaders.h"
#include "as_context.h"
#include "as_module.h"
#include "as_objecttype.h"
#include "as_scriptengine.h"
#include "as_scriptfunction.h"
#include "as_thread.h"
#include "EndAngelscriptHeaders.h"

namespace SoloASCoreExtensions::ScriptVirtuals
{
namespace
{
struct FAdapter { FString Id; UClass* Native; UClass* Shim; TArray<FString> Interfaces; TArray<FMethod> Methods; FString Configuration; };
TArray<FAdapter> Adapters;
TMap<const FAngelscriptClassDesc*, TArray<FString>> ExplicitOverrides;
struct FCachedFunction
{
    asIScriptFunction* Function = nullptr;
    ~FCachedFunction() { if (Function) Function->Release(); }
};
TMap<TWeakObjectPtr<UASClass>, TMap<FString, TSharedPtr<FCachedFunction>>> Cache;
FDelegateHandle ModifyHandle, ReloadHandle, SourceHandle, ErrorHandle, CompiledHandle, AdmissionHandle;
void Invalidate() { Cache.Reset(); }

FString UserMethodName(const FMethod& Method)
{
    FString Name(Method.QualifiedName); int32 Colon; Name.FindLastChar(':', Colon);
    return Name.Mid(Colon + 1);
}
FString MaskCode(const FString& Code)
{
    using namespace SoloASExplicitCaptureLambdaPrivate;
    TArray<ELexicalKind> Kinds; BuildLexicalKinds(Code, Kinds);
    FString Masked = Code;
    for (int32 I = 0; I < Kinds.Num(); ++I)
        if (Kinds[I] != ELexicalKind::Code && Code[I] != '\n' && Code[I] != '\r') Masked[I] = ' ';
    return Masked;
}
struct FToken { FString Text; int32 Begin, End; };
TArray<FToken> Tokenize(const FString& Code)
{
    TArray<FToken> Tokens;
    FRegexMatcher Match(FRegexPattern(TEXT("[A-Za-z_][A-Za-z0-9_]*|::|[^\\s]")), Code);
    while (Match.FindNext()) Tokens.Add({Match.GetCaptureGroup(0), Match.GetMatchBeginning(), Match.GetMatchEnding()});
    return Tokens;
}
FString NativeInterfaceName(const FString& Path)
{
    int32 Dot; return Path.FindLastChar('.', Dot) ? TEXT("I") + Path.Mid(Dot + 1) : Path;
}
FConfigFile Configuration(FString* OriginalContents = nullptr)
{
    FConfigFile Config;
    Config.bPythonConfigParserMode = true;
    const FString Filename = FPaths::ProjectConfigDir() / TEXT("AngelscriptAutoBind/ScriptVirtualOverrides.ini");
    FString Contents;
    FFileHelper::LoadFileToString(Contents, *Filename);
    if (OriginalContents) *OriginalContents = Contents;
    TArray<FString> Lines;
    Contents.ParseIntoArrayLines(Lines, false);
    for (FString& Line : Lines)
    {
        FString Key, Value;
        if (Line.Split(TEXT("="), &Key, &Value) && Value.TrimStartAndEnd().StartsWith(TEXT("[")))
        {
            // OldExactMode also consumes unquoted JSON braces. Quote the array
            // in memory so FConfigFile decodes its exact original value.
            Line = Key + TEXT("=\"") + Value.TrimStartAndEnd().ReplaceCharWithEscapedChar() + TEXT("\"");
        }
    }
    Config.ProcessInputFileContents(FString::Join(Lines, TEXT("\n")), Filename);
    return Config;
}
FString FrozenConfiguration(const FConfigFile& Config, const FString& Section)
{
    FString Result;
    for (const TCHAR* Key : {TEXT("NativeClass"), TEXT("NativeType"), TEXT("Interfaces"), TEXT("Headers"), TEXT("Virtuals"), TEXT("Plugins")})
    {
        FString Value; Config.GetString(*Section, Key, Value);
        Result += FString(Key) + TEXT("=") + Value + TEXT("\n");
    }
    return Result;
}
bool BatchConfigurationMatches(const FAdapter& Adapter, FString Text)
{
    Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
    Text.ReplaceInline(TEXT("\r"), TEXT("\n"));
    const FTCHARToUTF8 Utf8(*Text);
    const FString Digest = FSHA1::HashBuffer(Utf8.Get(), Utf8.Length()).ToString().ToLower();
    return Adapter.Configuration == TEXT("BATCH-SHA1:") + Digest;
}
TArray<FString> List(const FString& Text, const TCHAR* Separator = TEXT(","))
{
    TArray<FString> Values; Text.ParseIntoArray(Values, Separator);
    for (auto& Value : Values) Value.TrimStartAndEndInline();
    Values.Sort(); return Values;
}
FString CanonicalDeclaration(const ANSICHAR* Declaration)
{
    FString Result(UTF8_TO_TCHAR(Declaration));
    // UObject references have implicit handles in source. The VM's display form
    // also restores by-value spelling for optimized const-reference value args.
    Result.ReplaceInline(TEXT("@"), TEXT(""));
    Result.RemoveSpacesInline();
    return Result;
}
asIScriptFunction* FindFunction(asITypeInfo* Type, const ANSICHAR* Declaration)
{
    const FString Expected = CanonicalDeclaration(Declaration);
    for (asUINT Index = 0; Index < Type->GetMethodCount(); ++Index)
    {
        auto* Function = Type->GetMethodByIndex(Index);
        if (CanonicalDeclaration(Function->GetDeclaration(false, false, false, true)) == Expected) return Function;
    }
    return nullptr;
}
// Match the VM's duplicate-method identity: return type is not part of it.
// FindMethod includes shadow types, which are not exposed by GetBaseType().
bool ExistingScriptMember(UClass* Native, const FMethod& Method)
{
    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
    if (!Engine) return false;
    const FString Declaration(UTF8_TO_TCHAR(Method.Declaration));
    int32 Open, Close;
    if (!Declaration.FindChar('(', Open) || !Declaration.FindLastChar(')', Close)) return false;
    TArray<FString> Parameters;
    Declaration.Mid(Open + 1, Close - Open - 1).ParseIntoArray(Parameters, TEXT(","), true);
    TArray<int32> ParameterTypes;
    for (FString& Parameter : Parameters)
    {
        Parameter.TrimStartAndEndInline();
        const int32 TypeId = Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Parameter));
        if (TypeId < 0) return false;
        ParameterTypes.Add(TypeId);
    }
    const bool bConst = Declaration.Mid(Close + 1).TrimStartAndEnd() == TEXT("const");
    const FString Name = UserMethodName(Method);
    for (const UClass* Class = Native; Class; Class = Class->GetSuperClass())
    {
        const FString TypeName = FString(Class->GetPrefixCPP()) + Class->GetName();
        auto* Type = static_cast<asCObjectType*>(Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*TypeName)));
        if (!Type) continue;
        bool bFound = false;
        Type->FindMethod(TCHAR_TO_UTF8(*Name), [&](asCScriptFunction* Function)
        {
            if (Function->GetFuncType() != asFUNC_SYSTEM || Function->IsReadOnly() != bConst
                || Function->GetParamCount() != static_cast<asUINT>(ParameterTypes.Num())) return;
            for (int32 Index = 0; Index < ParameterTypes.Num(); ++Index)
            {
                int TypeId = -1;
                asDWORD Flags = 0;
                if (Function->GetParam(Index, &TypeId, &Flags) < 0 || TypeId != ParameterTypes[Index]
                    || (Flags & asTM_INOUTREF) != 0) return;
            }
            bFound = true;
        });
        if (bFound) return true;
    }
    return false;
}
// Preserve source/VM names. Only generated Super aliases are native AS methods;
// missing root slots get generated script forwarders with the original name.
void ModifyClass(FAngelscriptPreprocessor& Preprocessor, TSharedPtr<FAngelscriptClassDesc> Desc)
{
    if (!Desc->CodeSuperClass) return;
    auto* File = Preprocessor.GetFileForClass(Desc);
    if (File)
    {
        // Interface lowering rebuilds class chunks after the first analysis pass.
        // Wait for that pass so the exact requested interface set is available.
        for (const auto& Chunk : File->ChunkedCode)
        {
            if (Chunk.ClassDesc != Desc) continue;
            const FString Header = MaskCode(Chunk.Content).Left(Chunk.Content.Find(TEXT("{")));
            if (Header.Contains(TEXT(","))) return;
        }
    }
    FString OriginalConfiguration;
    const FConfigFile Config = Configuration(&OriginalConfiguration);
    FString AdapterList;
    Config.GetString(TEXT("AngelscriptAutoBind.ScriptVirtualOverrides"), TEXT("Adapters"), AdapterList);
    FString Interfaces;
    // Class metadata is processed after OnModifyClassDefaults. Read the queued
    // class macro here so exact interface-set diagnostics happen at this hook.
    if (File)
        for (const auto& Chunk : File->ChunkedCode)
            if (Chunk.ClassDesc == Desc)
                for (const auto& Macro : Chunk.Macros)
                    if (Macro.Type == FAngelscriptPreprocessor::EMacroType::Class)
                    {
                        FRegexMatcher Match(FRegexPattern(TEXT(R"REGEX(SoloASVirtualInterfaces\s*=\s*"([^"]*)")REGEX")), Macro.Arguments);
                        if (Match.FindNext()) Interfaces = Match.GetCaptureGroup(1);
                    }
    TArray<FString> Requested = List(Interfaces, TEXT(";"));
    for (auto& Name : Requested) if (Name.StartsWith(TEXT("U"))) Name[0] = 'I';
    Requested.Sort();
    auto Fail = [&](const FString& Message)
    {
        if (auto* File = Preprocessor.GetFileForClass(Desc)) Preprocessor.LineError(*File, Desc->LineNumber, Message);
        Preprocessor.bHasError = true;
    };
    FString BatchList;
    Config.GetString(TEXT("AngelscriptAutoBind.ScriptVirtualOverrides"), TEXT("Batches"), BatchList);
    if (!List(BatchList).IsEmpty() && !Adapters.ContainsByPredicate([](const FAdapter& Entry)
        { return Entry.Configuration.StartsWith(TEXT("BATCH-SHA1:")); }))
    {
        Fail(TEXT("script-virtual-adapter-missing: configure, build and enable the generated batch adapter plugin, then restart."));
        return;
    }
    // Script descendants inherit their already selected compiled adapter.
    const FAdapter* Adapter = Adapters.FindByPredicate([&](const FAdapter& Entry) { return Entry.Shim == Desc->CodeSuperClass; });
    FString CheckedBatchConfiguration;
    if (!Adapter)
    {
        TArray<FString> Matches;
        for (const FString& Id : List(AdapterList))
        {
            const FString Section = TEXT("AngelscriptAutoBind.ScriptVirtualOverrides.") + Id;
            FString Native, SelectedInterfaces;
            Config.GetString(*Section, TEXT("NativeClass"), Native);
            Config.GetString(*Section, TEXT("Interfaces"), SelectedInterfaces);
            if (Native != Desc->CodeSuperClass->GetPathName()) continue;
            TArray<FString> Set = List(SelectedInterfaces);
            for (auto& Name : Set) Name = NativeInterfaceName(Name);
            Set.Sort();
            if (Requested.IsEmpty() || Requested == Set) Matches.Add(Id);
        }
        for (const FAdapter& Entry : Adapters)
        {
            if (!Entry.Configuration.StartsWith(TEXT("BATCH-SHA1:"))) continue;
            if ((CheckedBatchConfiguration.IsEmpty() && !BatchConfigurationMatches(Entry, OriginalConfiguration))
                || (!CheckedBatchConfiguration.IsEmpty() && CheckedBatchConfiguration != Entry.Configuration))
            {
                Fail(TEXT("script-virtual-adapter-stale: batch configuration changed; configure, rebuild and restart."));
                return;
            }
            CheckedBatchConfiguration = Entry.Configuration;
            if (Entry.Native == Desc->CodeSuperClass && (Requested.IsEmpty() || Requested == Entry.Interfaces))
                Matches.AddUnique(Entry.Id);
        }
        if (Matches.IsEmpty())
        {
            if (!Requested.IsEmpty() || Adapters.ContainsByPredicate([&](const FAdapter& Entry) { return Entry.Native == Desc->CodeSuperClass; }))
                Fail(TEXT("script-virtual-adapter-missing: no configured adapter for this exact native class/interface set; rebuild and restart after changing adapter configuration."));
            return;
        }
        if (Matches.Num() != 1)
        {
            Fail(TEXT("script-virtual-adapter-ambiguous: declare the exact native interface set to select one adapter.")); return;
        }
        Adapter = Adapters.FindByPredicate([&](const FAdapter& Entry) { return Entry.Id == Matches[0] && Entry.Native == Desc->CodeSuperClass; });
        if (!Adapter)
        {
            Fail(TEXT("script-virtual-adapter-missing: configure, rebuild and enable the generated adapter plugin, then restart the editor.")); return;
        }
    }
    const FString Section = TEXT("AngelscriptAutoBind.ScriptVirtualOverrides.") + Adapter->Id;
    if (Adapter->Configuration.StartsWith(TEXT("BATCH-SHA1:"))
        ? (CheckedBatchConfiguration.IsEmpty() && !BatchConfigurationMatches(*Adapter, OriginalConfiguration))
        : FrozenConfiguration(Config, Section) != Adapter->Configuration)
    {
        Fail(TEXT("script-virtual-adapter-stale: configuration changed; configure and rebuild, then full reload or restart before compiling scripts.")); return;
    }
    if (!Requested.IsEmpty() && Requested != Adapter->Interfaces)
    {
        Fail(TEXT("script-virtual-adapter-missing: no adapter for this exact native class/interface set.")); return;
    }
    ExplicitOverrides.Remove(Desc.Get());
    Desc->CodeSuperClass = Adapter->Shim;
    if (!File) return;
    for (auto& Chunk : File->ChunkedCode)
    {
        if (Chunk.ClassDesc != Desc) continue;
        const FString Code = MaskCode(Chunk.Content);
        FString Fallbacks;
        for (const FMethod& Method : Adapter->Methods)
        {
            const FString Name = UserMethodName(Method);
            if (ExistingScriptMember(Adapter->Shim, Method))
            {
                UE_LOG(LogTemp, Display, TEXT("ScriptVirtual adapter=%s method=%s reason=existing-script-member"),
                    *Adapter->Id, Method.QualifiedName);
                continue;
            }
            bool bImplemented = false;
            const TArray<FToken> Tokens = Tokenize(Code);
            int32 Depth = 0;
            for (int32 Index = 0; Index + 1 < Tokens.Num(); ++Index)
            {
                const auto& Token = Tokens[Index];
                if (Token.Text == TEXT("{")) { ++Depth; continue; }
                if (Token.Text == TEXT("}")) { --Depth; continue; }
                if (Depth != 1 || Token.Text != Name || Tokens[Index + 1].Text != TEXT("(")) continue;
                // Match a member definition, independent of its type spelling.
                // PrepareModuleCommit validates every resulting VM signature below.
                int32 End = Index + 1, Parentheses = 0;
                for (; End < Tokens.Num(); ++End)
                {
                    if (Tokens[End].Text == TEXT("(")) ++Parentheses;
                    if (Tokens[End].Text == TEXT(")") && --Parentheses == 0) { ++End; break; }
                }
                int32 Body = End;
                while (Body < Tokens.Num() && Tokens[Body].Text != TEXT("{") && Tokens[Body].Text != TEXT(";")) ++Body;
                if (Body == Tokens.Num() || Tokens[Body].Text != TEXT("{")) continue;
                bImplemented = true;
                for (; End < Body; ++End)
                    if (Tokens[End].Text == TEXT("override"))
                    {
                        // Keep this exact declaration, including parameter types, until the VM
                        // can resolve aliases and overloads during candidate admission.
                        int32 Begin = Index - 1;
                        while (Begin > 0 && Tokens[Begin - 1].Text != TEXT("{")
                            && Tokens[Begin - 1].Text != TEXT("}") && Tokens[Begin - 1].Text != TEXT(";")
                            && Tokens[Begin - 1].Text != TEXT(")")) --Begin;
                        while (Begin < Index && (Tokens[Begin].Text == TEXT("private")
                            || Tokens[Begin].Text == TEXT("protected") || Tokens[Begin].Text == TEXT("public"))) ++Begin;
                        ExplicitOverrides.FindOrAdd(Desc.Get()).Add(
                            Chunk.Content.Mid(Tokens[Begin].Begin, Tokens[End].Begin - Tokens[Begin].Begin).TrimStartAndEnd());
                        Preprocessor.ReplaceInChunk(Chunk, Tokens[End].Begin, Tokens[End].End, TEXT("        "));
                    }
            }
            if (!bImplemented && Desc->bSuperIsCodeClass) Fallbacks += TEXT(" ") + FString(Method.FallbackSource);
            const FString SuperTarget = Desc->bSuperIsCodeClass
                ? TEXT("__SoloASSuper_") + Name : Desc->SuperClass + TEXT("::") + Name;
            FRegexMatcher SuperCall(FRegexPattern(TEXT("\\bSuper\\s*::\\s*(") + Name + TEXT(")\\s*\\(")), Code);
            while (SuperCall.FindNext())
                Preprocessor.ReplaceInChunk(Chunk, SuperCall.GetMatchBeginning(),
                    SuperCall.GetCaptureGroupEnding(1), SuperTarget);
        }
        int32 Close;
        if (!Fallbacks.IsEmpty() && Code.FindLastChar('}', Close))
            Preprocessor.ReplaceInChunk(Chunk, Close, Close, Fallbacks + TEXT(" "));
    }
}
asITypeInfo* CandidateType(const FAngelscriptModuleDesc& Module, const FAngelscriptClassDesc& Class)
{
    if (!Module.ScriptModule) return nullptr;
    auto* Engine = static_cast<asCScriptEngine*>(Module.ScriptModule->GetEngine());
    auto* Namespace = Class.Namespace.IsSet()
        ? Engine->FindNameSpace(TCHAR_TO_ANSI(*Class.Namespace.GetValue())) : nullptr;
    if (!Namespace) Namespace = Module.ScriptModule->defaultNamespace;
    return Module.ScriptModule->GetType(TCHAR_TO_ANSI(*Class.ClassName), Namespace);
}
bool ValidateVirtualSignatures(TConstArrayView<TSharedRef<FAngelscriptModuleDesc>> Modules, FString& Error)
{
    Invalidate();
    for (const auto& Module : Modules)
    for (const auto& Class : Module->Classes)
    {
        const FAdapter* Adapter = Adapters.FindByPredicate([&](const FAdapter& Entry) { return Entry.Shim == Class->CodeSuperClass; });
        if (!Adapter) continue;
        auto* Type = CandidateType(*Module, *Class);
        if (!Type)
        {
            Error = FString::Printf(TEXT("script-virtual-signature-unavailable: candidate VM type %s in %s is unavailable before publication."),
                *Class->ClassName, *Module->ModuleName);
            return false;
        }
        if (const auto* Declarations = ExplicitOverrides.Find(&Class.Get()))
        {
            for (const FString& Declaration : *Declarations)
            {
                auto* Function = Type->GetMethodByDecl(TCHAR_TO_ANSI(*Declaration));
                const bool bMatches = Function && ((Type->GetBaseType()
                    && Type->GetBaseType()->GetMethodByDecl(TCHAR_TO_ANSI(*Declaration)))
                    || Adapter->Methods.ContainsByPredicate([&](const FMethod& Method)
                {
                    return CanonicalDeclaration(Function->GetDeclaration(false, false, false, true))
                        == CanonicalDeclaration(Method.Declaration);
                }));
                if (!bMatches)
                {
                    Error = FString::Printf(TEXT("script-virtual-signature-mismatch: %s::%s is marked override but does not replace a native virtual method."),
                        *Class->ClassName, *Declaration);
                    return false;
                }
            }
        }
        for (const FMethod& Method : Adapter->Methods)
        {
            if (ExistingScriptMember(Adapter->Shim, Method)) continue;
            const FString Name = UserMethodName(Method);
            for (asUINT Index = 0; Index < Type->GetMethodCount(); ++Index)
            {
                auto* Function = Type->GetMethodByIndex(Index);
                if (FString(UTF8_TO_TCHAR(Function->GetName())) != Name || Function->GetFuncType() == asFUNC_SYSTEM) continue;
                if (CanonicalDeclaration(Function->GetDeclaration(false, false, false, true)) != CanonicalDeclaration(Method.Declaration))
                {
                    const FString Expected(UTF8_TO_TCHAR(Method.Declaration));
                    UE_LOG(LogTemp, Display, TEXT("script-virtual-signature-mismatch: %s requires %s; actual %s"),
                        Method.QualifiedName, *Expected, UTF8_TO_TCHAR(Function->GetDeclaration(false, false, false, true)));
                }
            }
        }
    }
    return true;
}
}
void Start()
{
    const FConfigFile Config = Configuration();
    FString AdapterList;
    Config.GetString(TEXT("AngelscriptAutoBind.ScriptVirtualOverrides"), TEXT("Adapters"), AdapterList);
    FString BatchList;
    Config.GetString(TEXT("AngelscriptAutoBind.ScriptVirtualOverrides"), TEXT("Batches"), BatchList);
    if (List(AdapterList).IsEmpty() && List(BatchList).IsEmpty()) return;
    AdmissionHandle = AngelscriptCoreExtensionPoints::RegisterScriptVirtualValidator(
        TEXT("soloas.shim.virtual-dispatch/v1"), &ValidateVirtualSignatures);
    checkf(AdmissionHandle.IsValid(), TEXT("Script virtual admission registration failed."));
    ModifyHandle = FAngelscriptPreprocessor::OnModifyClassDefaults.AddStatic(&ModifyClass);
    SourceHandle = FAngelscriptPreprocessor::OnProcessChunks.AddLambda([](FAngelscriptPreprocessor&)
    {
        Invalidate();
        for (const FAdapter& Adapter : Adapters)
        {
            int32 Skipped = 0;
            for (const FMethod& Method : Adapter.Methods)
                if (ExistingScriptMember(Adapter.Shim, Method)) ++Skipped;
            UE_LOG(LogTemp, Display, TEXT("ScriptVirtual adapter=%s native=%s slots=%d existing-script-member=%d"),
                *Adapter.Id, *Adapter.Native->GetName(), Adapter.Methods.Num() - Skipped, Skipped);
        }
    });
    ReloadHandle = FAngelscriptClassGenerator::OnClassReload.AddLambda([](UClass*, UClass*) { Invalidate(); });
    ErrorHandle = FAngelscriptCodeModule::GetReloadHadErrors().AddLambda([] { Invalidate(); ExplicitOverrides.Reset(); });
    CompiledHandle = FAngelscriptCodeModule::GetPostCompile().AddLambda([] { Invalidate(); ExplicitOverrides.Reset(); });
}
void Stop()
{
    if (!AdmissionHandle.IsValid()) return;
    const auto Removal = AngelscriptCoreExtensionPoints::UnregisterScriptVirtualValidator(AdmissionHandle);
    checkf(Removal == AngelscriptCoreExtensionPoints::ERemoveResult::Removed, TEXT("Script virtual admission removal failed."));
    AdmissionHandle.Reset();
    FAngelscriptPreprocessor::OnModifyClassDefaults.Remove(ModifyHandle);
    FAngelscriptPreprocessor::OnProcessChunks.Remove(SourceHandle);
    FAngelscriptClassGenerator::OnClassReload.Remove(ReloadHandle);
    FAngelscriptCodeModule::GetReloadHadErrors().Remove(ErrorHandle);
    FAngelscriptCodeModule::GetPostCompile().Remove(CompiledHandle);
    Invalidate();
    ExplicitOverrides.Reset();
}
bool IsNativeVirtualInterface(const FString& Name)
{
    const FConfigFile Config = Configuration();
    FString AdaptersList;
    Config.GetString(TEXT("AngelscriptAutoBind.ScriptVirtualOverrides"), TEXT("Adapters"), AdaptersList);
    FString Canonical = Name;
    if (Canonical.StartsWith(TEXT("U"))) Canonical[0] = 'I';
    for (const FAdapter& Entry : Adapters)
        if (Entry.Configuration.StartsWith(TEXT("BATCH-SHA1:")) && Entry.Interfaces.Contains(Canonical)) return true;
    for (const auto& Id : List(AdaptersList))
    {
        FString Interfaces;
        Config.GetString(*(TEXT("AngelscriptAutoBind.ScriptVirtualOverrides.") + Id), TEXT("Interfaces"), Interfaces);
        for (const auto& Path : List(Interfaces)) if (NativeInterfaceName(Path) == Canonical) return true;
    }
    return false;
}
void RegisterAdapter(const TCHAR* Id, UClass* Native, UClass* Shim,
    TConstArrayView<const UClass*> Interfaces, TConstArrayView<FMethod> Methods, const TCHAR* Configuration)
{
    check(IsInGameThread());
    check(Shim->IsChildOf(Native));
    check(!Adapters.ContainsByPredicate([&](const FAdapter& A) { return A.Id == Id || A.Shim == Shim; }));
    FAdapter Adapter{Id, Native, Shim, {}, {}, Configuration};
    for (const UClass* Interface : Interfaces)
    {
        check(Shim->ImplementsInterface(Interface));
        Adapter.Interfaces.Add(NativeInterfaceName(Interface->GetPathName()));
    }
    Adapter.Interfaces.Sort();
    Adapter.Methods.Append(Methods.GetData(), Methods.Num());
    Adapters.Add(MoveTemp(Adapter));
}
void UnregisterAdapter(UClass* Shim)
{
    check(IsInGameThread()); Invalidate();
    Adapters.RemoveAll([&](const FAdapter& A) { return A.Shim == Shim; });
}
EResult TryInvoke(UObject* Object, const TCHAR* QualifiedName, const ANSICHAR* Declaration,
    TConstArrayView<FArgument> Arguments, void* ReturnValue)
{
    if (!ensureMsgf(IsInGameThread(), TEXT("script-virtual-game-thread: %s"), QualifiedName)) return EResult::Failed;
    FAngelscriptExecutionReadScope Execution;
    UASClass* Class = UASClass::GetFirstASClass(Object);
    if (!Class || !Class->ScriptTypePtr) return EResult::Missing;
    auto& Methods = Cache.FindOrAdd(Class);
    auto* Found = Methods.Find(QualifiedName);
    if (!Found)
    {
        auto Entry = MakeShared<FCachedFunction>();
        const FAdapter* Adapter = Adapters.FindByPredicate([&](const FAdapter& Item) { return Object->IsA(Item.Shim); });
        const FMethod* Method = Adapter ? Adapter->Methods.FindByPredicate([&](const FMethod& Item)
            { return FCString::Strcmp(Item.QualifiedName, QualifiedName) == 0; }) : nullptr;
        if (!Method || !ExistingScriptMember(Adapter->Shim, *Method))
            Entry->Function = FindFunction(Class->ScriptTypePtr, Declaration);
        if (Entry->Function && (Entry->Function->GetFuncType() == asFUNC_SYSTEM
            || static_cast<asCScriptFunction*>(Entry->Function)->traits.GetTrait(asTRAIT_GENERATED_FUNCTION))) Entry->Function = nullptr;
        if (Entry->Function) Entry->Function->AddRef();
        Found = &Methods.Add(QualifiedName, MoveTemp(Entry));
    }
    // Hold a local strong reference while script re-enters native code.
    const auto Entry = *Found;
    if (!Entry->Function) return EResult::Missing;
    FString Exception;
    EResult Result = EResult::Succeeded;
    {
        FAngelscriptContext Context(Object);
        Context.PrepareExternal(Entry->Function);
        Context->SetObject(Object);
        if (Arguments.Num() != int32(Entry->Function->GetParamCount())) return EResult::Failed;
        TArray<void*> HandleArguments;
        HandleArguments.SetNum(Arguments.Num());
        for (int32 Index = 0; Index < Arguments.Num(); ++Index)
        {
            int TypeId = 0; asDWORD Flags = 0;
            Entry->Function->GetParam(Index, &TypeId, &Flags);
            const bool bReference = Arguments[Index].bReference || (Flags & asTM_INOUTREF) != 0;
            void* Value = Arguments[Index].Value;
            if (bReference && (TypeId & asTYPEID_OBJHANDLE) != 0)
            {
                HandleArguments[Index] = Value;
                Value = &HandleArguments[Index];
            }
            const int Code = bReference ? Context->SetArgAddress(Index, Value) : Context->SetArgObject(Index, Value);
            if (Code < 0) return EResult::Failed;
        }
        const int Status = Context->Execute();
        if (Status != asEXECUTION_FINISHED)
        {
            Exception = FString::Printf(TEXT("script-virtual-exception: %s: %s"), QualifiedName, ANSI_TO_TCHAR(Context->GetExceptionString()));
            UE_LOG(LogTemp, Error, TEXT("%s"), *Exception);
            Result = EResult::Failed;
        }
        else if (ReturnValue) FAngelscriptTypeUsage::FromReturn(Entry->Function).GetReturnValue(Context, ReturnValue);
    }
    // The pooled nested context restores its caller before propagating failure.
    if (!Exception.IsEmpty())
        if (auto* Active = FAngelscriptManager::GameThreadTLD->activeContext) Active->SetException(TCHAR_TO_ANSI(*Exception));
    return Result;
}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScriptVirtualExistingMemberTest,
    "AngelscriptAutoBind.Virtual.ExistingScriptMember",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FScriptVirtualExistingMemberTest::RunTest(const FString&)
{
    using namespace SoloASCoreExtensions::ScriptVirtuals;
    const FMethod Exact{TEXT("AActor::BeginPlay"), "void BeginPlay()", TEXT("")};
    const FMethod OtherParameter{TEXT("AActor::BeginPlay"), "void BeginPlay(FName)", TEXT("")};
    const FMethod OtherConst{TEXT("AActor::BeginPlay"), "void BeginPlay() const", TEXT("")};
    TestTrue(TEXT("existing exact signature is skipped"), ExistingScriptMember(AActor::StaticClass(), Exact));
    TestFalse(TEXT("different parameters are not skipped"), ExistingScriptMember(AActor::StaticClass(), OtherParameter));
    TestFalse(TEXT("different constness is not skipped"), ExistingScriptMember(AActor::StaticClass(), OtherConst));
    TestTrue(TEXT("inherited member is skipped"), ExistingScriptMember(APawn::StaticClass(), Exact));
    bool bCheckedCandidate = false;
    for (const auto& Module : FAngelscriptManager::Get().GetActiveModules())
    {
        for (const auto& Class : Module->Classes)
        {
            if (!Class->ScriptType || !Module->ScriptModule) continue;
            FAngelscriptClassDesc Candidate;
            Candidate.ClassName = Class->ClassName;
            Candidate.Namespace = Class->Namespace;
            TestTrue(TEXT("candidate type resolves from its own VM module before descriptor publication"),
                CandidateType(*Module, Candidate) == Class->ScriptType);
            bCheckedCandidate = true;
            break;
        }
        if (bCheckedCandidate) break;
    }
    TestTrue(TEXT("an active script class was available for candidate lookup"), bCheckedCandidate);
    return true;
}
#endif

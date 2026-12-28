#include "AngelscriptBinds.h"

#include "AngelscriptManager.h"
#include "AngelscriptSettings.h"
                                                                                                     
#if WITH_EDITOR
#include "Misc/ScopeLock.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_MAC || PLATFORM_LINUX
#include <dlfcn.h>
#endif
#endif
                                                                                                   

#include "AngelscriptInclude.h"
#include "AngelscriptSettings.h"
#include "as_property.h"
#include "as_scriptfunction.h"

#include "StartAngelscriptHeaders.h"
#include "as_scriptfunction.h"
#include "as_objecttype.h"
#include "as_scriptengine.h"
#include "EndAngelscriptHeaders.h"

struct FBindFunction
{
	int32 BindOrder;
	TFunction<void()> Function;
                                                                                                     
#if WITH_EDITOR
    const void* BindAddress = nullptr;
#endif
                                                                                                   

	bool operator<(const FBindFunction& Other) const
	{
		return BindOrder < Other.BindOrder;
	}
};

static TArray<FBindFunction>& GetBindArray()
{
	static TArray<FBindFunction> BindArray;
	return BindArray;
}

                                                                                                     
#if WITH_EDITOR
namespace
{
struct FOriginState
{
    FDelegateHandle Client;
    FDelegateHandle ModuleChanged;
    TMap<const void*, FName> Objects;
    TMap<const void*, const asIScriptEngine*> ObjectEngines;
    TMap<const void*, FName> Images;
    TMap<const void*, TMap<FString, FName>> Properties;
};
FCriticalSection OriginLock;
TUniquePtr<FOriginState> Origins;
thread_local FName CurrentOrigin;

FName OriginForAddress(const void* Address)
{
#if IS_MONOLITHIC
    return NAME_None;
#else
    if (!Address) return NAME_None;
    FString ImagePath;
    const void* ImageKey = nullptr;
#if PLATFORM_WINDOWS
    HMODULE Image = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(Address), &Image)) return NAME_None;
    TCHAR Buffer[32768];
    const DWORD Length = GetModuleFileNameW(Image, Buffer, UE_ARRAY_COUNT(Buffer));
    if (!Length || Length >= UE_ARRAY_COUNT(Buffer)) return NAME_None;
    ImagePath = Buffer;
    ImageKey = Image;
#elif PLATFORM_MAC || PLATFORM_LINUX
    Dl_info Info{};
    if (!dladdr(Address, &Info) || !Info.dli_fname || !Info.dli_fbase) return NAME_None;
    ImagePath = UTF8_TO_TCHAR(Info.dli_fname);
    ImageKey = Info.dli_fbase;
#else
    return NAME_None;
#endif
    {
        FScopeLock Lock(&OriginLock);
        if (Origins)
            if (const FName* Cached = Origins->Images.Find(ImageKey)) return *Cached;
    }
    TArray<FModuleStatus> Modules;
    FModuleManager::Get().QueryModules(Modules);
    FName Match;
    for (const auto& Module : Modules)
        if (Module.bIsLoaded && FPaths::IsSamePath(Module.FilePath, ImagePath))
        {
            const FName Candidate(*Module.Name);
            if (!Match.IsNone() && Match != Candidate) return NAME_None;
            Match = Candidate;
        }
    if (!Match.IsNone())
    {
        FScopeLock Lock(&OriginLock);
        if (Origins) Origins->Images.Add(ImageKey, Match);
    }
    return Match;
#endif
}
void ForgetOriginModule(FName Module)
{
    FScopeLock Lock(&OriginLock);
    if (!Origins) return;
    for (auto It = Origins->Objects.CreateIterator(); It; ++It)
        if (It.Value() == Module) It.RemoveCurrent();
    for (auto It = Origins->Images.CreateIterator(); It; ++It)
        if (It.Value() == Module) It.RemoveCurrent();
    for (auto It = Origins->Properties.CreateIterator(); It; ++It)
    {
        for (auto Property = It.Value().CreateIterator(); Property; ++Property)
            if (Property.Value() == Module) Property.RemoveCurrent();
        if (It.Value().IsEmpty()) It.RemoveCurrent();
    }
    for (auto It = Origins->ObjectEngines.CreateIterator(); It; ++It)
        if (!Origins->Objects.Contains(It.Key()) && !Origins->Properties.Contains(It.Key())) It.RemoveCurrent();
}
void RecordOrigin(const asIScriptEngine* Engine, const void* Object, const FString* Property = nullptr)
{
    if (!Engine || !Object || CurrentOrigin.IsNone()) return;
    FScopeLock Lock(&OriginLock);
    if (!Origins) return;
    Origins->ObjectEngines.Add(Object, Engine);
    if (Property) Origins->Properties.FindOrAdd(Object).Add(*Property, CurrentOrigin);
    else Origins->Objects.Add(Object, CurrentOrigin);
}
void CallBindWithOrigin(FBindFunction& Bind)
{
    TGuardValue<FName> Guard(CurrentOrigin, OriginForAddress(Bind.BindAddress));
    Bind.Function();
}
}
namespace AngelscriptCoreExtensionPoints
{
std::atomic<bool> RegistrationOriginCapture{false};
FDelegateHandle EnableRegistrationOriginCapture(FName FeatureId)
{
    if (!IsInGameThread() || FeatureId.IsNone()) return {};
    FScopeLock Lock(&OriginLock);
    if (Origins) return {};
    Origins = MakeUnique<FOriginState>();
    Origins->Client = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
    Origins->ModuleChanged = FModuleManager::Get().OnModulesChanged().AddLambda(
        [](FName Module, EModuleChangeReason Reason)
        { if (Reason == EModuleChangeReason::ModuleUnloaded) ForgetOriginModule(Module); });
    RegistrationOriginCapture.store(true, std::memory_order_release);
    return Origins->Client;
}
bool DisableRegistrationOriginCapture(FDelegateHandle Handle)
{
    if (!IsInGameThread()) return false;
    FScopeLock Lock(&OriginLock);
    if (!Origins || Origins->Client != Handle) return false;
    RegistrationOriginCapture.store(false, std::memory_order_release);
    FModuleManager::Get().OnModulesChanged().Remove(Origins->ModuleChanged);
    Origins.Reset();
    return true;
}
bool IsRegistrationOriginCaptureEnabled()
{
    FScopeLock Lock(&OriginLock);
    return !!Origins;
}
void ShutdownRegistrationOriginCapture()
{
    FScopeLock Lock(&OriginLock);
    if (!Origins) return;
    RegistrationOriginCapture.store(false, std::memory_order_release);
    FModuleManager::Get().OnModulesChanged().Remove(Origins->ModuleChanged);
    Origins.Reset();
}
namespace Private
{
void ForgetRegistrationOriginObject(const void* Object)
{
    FScopeLock Lock(&OriginLock);
    if (!Origins) return;
    Origins->Objects.Remove(Object);
    Origins->Properties.Remove(Object);
    Origins->ObjectEngines.Remove(Object);
}
void ForgetRegistrationOriginEngine(const asIScriptEngine* Engine)
{
    FScopeLock Lock(&OriginLock);
    if (!Origins) return;
    for (auto It = Origins->ObjectEngines.CreateIterator(); It; ++It)
    {
        if (It.Value() != Engine) continue;
        Origins->Objects.Remove(It.Key());
        Origins->Properties.Remove(It.Key());
        It.RemoveCurrent();
    }
}
}
#if WITH_DEV_AUTOMATION_TESTS
void TestRegistrationOriginModuleUnloaded(FName Module) { ForgetOriginModule(Module); }
void TestRegistrationOriginBindNamed(FName Module, TFunction<void()> Function)
{
    TGuardValue<FName> Guard(CurrentOrigin, Module);
    Function();
}
void TestRegistrationOriginBind(const void* Address, TFunction<void()> Function)
{
    FBindFunction Bind{0, MoveTemp(Function), Address};
    CallBindWithOrigin(Bind);
}
void TestRecordRegistrationOrigin(const asIScriptEngine* Engine, const void* Object, const FString* Property) { RecordOrigin(Engine, Object, Property); }
bool TestHasRegistrationOrigin(const void* Object, const FString* Property)
{
    FScopeLock Lock(&OriginLock);
    if (!Origins) return false;
    if (!Property) return Origins->Objects.Contains(Object);
    const auto* Entries = Origins->Properties.Find(Object);
    return Entries && Entries->Contains(*Property);
}
#endif
}
bool FAngelscriptBinds::TryGetRegistrationModule(ERegistrationObjectKind Kind, int32 ObjectId,
    FString& OutModule, const FString& ObjectName)
{
    OutModule.Reset();
    if (!FAngelscriptManager::IsInitialized() || ObjectId < 0) return false;
    auto* Engine = FAngelscriptManager::Get().Engine;
    if (!Engine) return false;
    const void* Object = nullptr;
    switch (Kind)
    {
    case ERegistrationObjectKind::Function: Object = Engine->GetFunctionById(ObjectId); break;
    case ERegistrationObjectKind::Type:
    case ERegistrationObjectKind::Property: Object = Engine->GetTypeInfoById(ObjectId); break;
    case ERegistrationObjectKind::GlobalProperty:
        if (asUINT(ObjectId) < Engine->registeredGlobalProps.GetLength())
            Object = Engine->registeredGlobalProps[ObjectId];
        break;
    }
    if (!Object) return false;
    FScopeLock Lock(&OriginLock);
    if (!Origins) return false;
    const FName* Found = nullptr;
    if (Kind == ERegistrationObjectKind::Property)
    {
        const auto* Properties = Origins->Properties.Find(Object);
        if (Properties) Found = Properties->Find(ObjectName);
    }
    else Found = Origins->Objects.Find(Object);
    if (!Found || Found->IsNone()) return false;
    OutModule = Found->ToString();
    return true;
}
#endif
                                                                                                   

                                                                                                             
#if WITH_EDITOR
bool AngelscriptCoreExtensionPoints::TryGetRegisteredGlobalPropertyId(asIScriptEngine* Engine, asUINT Index, int32& OutId)
{
    if (!Engine) return false;
    auto* ScriptEngine = static_cast<asCScriptEngine*>(Engine);
    if (Index >= ScriptEngine->registeredGlobalProps.GetLength() || !ScriptEngine->registeredGlobalProps[Index]) return false;
    OutId = ScriptEngine->registeredGlobalProps[Index]->id;
    return true;
}
#endif
                                                                                                           

void FAngelscriptBinds::RegisterBinds(int32 BindOrder, TFunction<void()> Function)
{
	GetBindArray().Add({BindOrder, Function});
}


                                                                                                     
#if WITH_EDITOR
void FAngelscriptBinds::RegisterBinds(int32 BindOrder, TFunction<void()> Function, const void* BindAddress)
{
    GetBindArray().Add({BindOrder, MoveTemp(Function), BindAddress});
}
#endif
                                                                                                   

void FAngelscriptBinds::CallBinds()
{
	GetBindArray().Sort();
                                                                                                     
#if WITH_EDITOR
    if (AngelscriptCoreExtensionPoints::IsRegistrationOriginCaptureEnabled())
    {
        for (auto& Function : GetBindArray()) CallBindWithOrigin(Function);
        return;
    }
#endif
                                                                                                   
	for (auto& Function : GetBindArray())
                                                                                                                  
	{
                                                                                                                
		Function.Function();
                                                                                                                  
	}
                                                                                                                
}


FAngelscriptBinds FAngelscriptBinds::ReferenceClass(FBindString Name, UClass* UnrealClass)
{
	auto Binds = FAngelscriptBinds(Name, asOBJ_REF | asOBJ_NOCOUNT | asOBJ_IMPLICIT_HANDLE, 0);
	((asCObjectType*)Binds.ScriptType)->size = UnrealClass->GetStructureSize();
	Binds.ScriptType->alignment = UnrealClass->GetMinAlignment();
	return Binds;
}

FAngelscriptBinds FAngelscriptBinds::ExistingClass(FBindString Name)
{
	return FAngelscriptBinds(Name);
}

FAngelscriptBinds FAngelscriptBinds::ValueClass(FBindString Name, FBindFlags Flags, int32 Size)
{
	auto asFlags = asOBJ_VALUE | asOBJ_APP_CLASS | Flags.ExtraFlags;
	if (Flags.bPOD)
		asFlags |= asOBJ_POD;
	if (Flags.bTemplate)
		asFlags |= asOBJ_TEMPLATE;

	auto Binds = FAngelscriptBinds(Name, asFlags, Size);
	if (Flags.bTemplate && !Flags.TemplateType.IsEmpty())
	{
		auto& Manager = FAngelscriptManager::Get();
		int32 TemplatePos = Binds.ClassName.ToFString().Find(TEXT("<"));
		Binds.ClassName = Binds.ClassName.ToFString().Left(TemplatePos);
		Binds.ScriptType = Manager.Engine->GetTypeInfoByName(Binds.ClassName.ToCString());
		Binds.ClassName = Binds.ClassName.ToFString() + Flags.TemplateType.ToFString();
	}

	if (Flags.Alignment != -1)
	{
		check(Binds.ScriptType->alignment == 8 || Binds.ScriptType->alignment == Flags.Alignment);
		Binds.ScriptType->alignment = Flags.Alignment;
	}
	return Binds;
}

FAngelscriptBinds::FAngelscriptBinds(FBindString Name, int32 Flags, int32 Size)
	: ClassName(Name)
{
	auto& Manager = FAngelscriptManager::Get();
	int TypeId = Manager.Engine->RegisterObjectType(ClassName.ToCString(), Size, Flags);
                                                                                                     
#if WITH_EDITOR
    // Successful template registration returns asSUCCESS, not a type id.
    if ((Flags & asOBJ_TEMPLATE) && TypeId == asSUCCESS && !CurrentOrigin.IsNone())
    {
        const FString Declaration = ClassName.ToFString();
        int32 Angle = INDEX_NONE;
        if (Declaration.FindChar(TEXT('<'), Angle))
        {
            const FBindString BaseName(Declaration.Left(Angle));
            RecordOrigin(Manager.Engine, Manager.Engine->GetTypeInfoByName(BaseName.ToCString()));
        }
    }
#endif
                                                                                                   

	if (TypeId == asALREADY_REGISTERED)
	{
		ScriptType = Manager.Engine->GetTypeInfoByName(ClassName.ToCString());
		check(ScriptType != nullptr);
		check(ScriptType->GetSize() == Size);
	}
	else
	{
		ScriptType = Manager.Engine->GetTypeInfoById(TypeId);
                                                                                                     
#if WITH_EDITOR
        RecordOrigin(Manager.Engine, ScriptType);
#endif
                                                                                                   
	}

	ensure(ScriptType != nullptr || ((Flags & asOBJ_TEMPLATE) != 0));
}

FAngelscriptBinds::FAngelscriptBinds(FBindString Name)
	: ClassName(Name)
{
}

void FAngelscriptBinds::GenericMethod(FBindString Signature, void(CDECL *Fun)(asIScriptGeneric*), void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterObjectMethod(ClassName.ToCString(), Signature.ToCString(), asFUNCTION(Fun), asCALL_GENERIC, nullptr);
	OnBind(FunctionId, UserData, nullptr);
}

void FAngelscriptBinds::BindBehaviour(asEBehaviours Beh, FBindString Signature, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterObjectBehaviour(ClassName.ToCString(), Beh, Signature.ToCString(),
		FunctionPointers.FunctionPointer,
		FunctionPointers.GetCallConv(),
		FunctionPointers.FunctionCaller);
	OnBind(FunctionId, UserData, nullptr);
}

int FAngelscriptBinds::PreviouslyBoundFunction = -1;
int FAngelscriptBinds::PreviouslyBoundGlobalProperty = -1;
int FAngelscriptBinds::PreviouslyBoundPropertyOffset = -1;
asIScriptFunction* FAngelscriptBinds::GetPreviousBind()
{
	if (PreviouslyBoundFunction == -1)
		return nullptr;

	auto& Manager = FAngelscriptManager::Get();
	return Manager.Engine->GetFunctionById(PreviouslyBoundFunction);
}

void FAngelscriptBinds::MarkAsImplicitConstructor()
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_IMPLICITCONSTRUCTOR, true);
		if (auto* ObjectType = Function->objectType)
			ObjectType->hasImplicitConstructors = true;
	}
}

void FAngelscriptBinds::DeprecatePreviousBind(const ANSICHAR* DeprecationMessage)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_DEPRECATED, true);
#if WITH_EDITOR
		Function->deprecationMessage = DeprecationMessage;
#endif
	}
}

void FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(bool bIsProperty)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_PROPERTY, bIsProperty);
	}
}

void FAngelscriptBinds::SetPreviousBindIsGeneratedAccessor(bool bIsAccessor)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_GENERATED_FUNCTION, bIsAccessor);
	}
}

void FAngelscriptBinds::SetPreviousBindUnsafeDuringConstruction(bool bUnsafe)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_UNSAFE_DURING_CONSTRUCTION, bUnsafe);
	}
}

void FAngelscriptBinds::SetPreviousBindIsEditorOnly(bool bEditorOnly)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_EDITOR_ONLY, bEditorOnly);
	}
}

void FAngelscriptBinds::SetPreviousBindRequiresWorldContext(bool bRequiresWorldContext)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_USES_WORLDCONTEXT, bRequiresWorldContext);
	}
}

void FAngelscriptBinds::SetPreviousBindIsCallable(bool bIsCallable)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_NOT_CALLABLE, !bIsCallable);
	}
}

void FAngelscriptBinds::SetPreviousBindNoDiscard(bool bNoDiscard)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_NODISCARD, bNoDiscard);
	}
}

void FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(int ArgumentIndex)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->CompileData->determinesOutputTypeArgumentIndex = ArgumentIndex;
	}
}

void FAngelscriptBinds::SetPreviousBindForceConstArgumentExpressions(bool bForceConst)
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->traits.SetTrait(asEFuncTrait::asTRAIT_FORCE_CONST_ARGUMENT_EXPRESSIONS, bForceConst);
	}
}

void FAngelscriptBinds::PreviousBindPassScriptFunctionAsFirstParam()
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->sysFuncIntf->passFirstParamMetaData = asEFirstParamMetaData::ScriptFunction;
	}
}

void FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam()
{
	if (auto* Function = (asCScriptFunction*)GetPreviousBind())
	{
		Function->sysFuncIntf->passFirstParamMetaData = asEFirstParamMetaData::ScriptObjectType;
	}
}

void FAngelscriptBinds::OnBind(int FunctionId, void* UserData, const FAngelscriptType::FBindParams* BindParams)
{
                                                                                                     
#if WITH_EDITOR
    if (FunctionId >= 0) RecordOrigin(FAngelscriptManager::Get().Engine, FAngelscriptManager::Get().Engine->GetFunctionById(FunctionId));
#endif
                                                                                                   
	auto& Manager = FAngelscriptManager::Get();
	asCScriptFunction* ScriptFunction = (asCScriptFunction*)Manager.Engine->GetFunctionById(FunctionId);
	if (ScriptFunction != nullptr)
	{
		if (UserData != nullptr)
		{
			ScriptFunction->SetUserData(UserData, 0);
		}


		if (BindParams != nullptr && BindParams->bProtected)
		{
			ScriptFunction->SetProtected(true);
		}

		// All C++ bound functions can implicitly be treated as property accessors
		if (Manager.ConfigSettings->bAllowImplicitPropertyAccessors)
		{
			ScriptFunction->SetProperty(true);
		}
	}

	PreviouslyBoundFunction = FunctionId;
}

void FAngelscriptBinds::BindStaticBehaviour(asEBehaviours Beh, FBindString Signature, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterObjectBehaviour(ClassName.ToCString(), Beh, Signature.ToCString(), FunctionPointers.FunctionPointer, asCALL_CDECL, FunctionPointers.FunctionCaller);
	OnBind(FunctionId, UserData, nullptr);
}

int FAngelscriptBinds::BindMethod(FBindString Signature, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterObjectMethod(ClassName.ToCString(), Signature.ToCString(), FunctionPointers.FunctionPointer, FunctionPointers.GetCallConv(), FunctionPointers.FunctionCaller, nullptr);
	OnBind(FunctionId, UserData, nullptr);
	return FunctionId;
}

int FAngelscriptBinds::BindMethod(FBindString Signature, FASBindFunctionPointers FunctionPointers, const FAngelscriptType::FBindParams& BindParams, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	const asUINT Access = asCScriptFunction::GenerateExposedType(BindParams.bCanEdit, BindParams.bCanRead, BindParams.bCanWrite);
	int FunctionId = Manager.Engine->RegisterObjectMethod(ClassName.ToCString(), Signature.ToCString(), FunctionPointers.FunctionPointer, FunctionPointers.GetCallConv(), FunctionPointers.FunctionCaller, nullptr, 0, false, Access);
	OnBind(FunctionId, UserData, nullptr);
	return FunctionId;
}

int FAngelscriptBinds::BindMethodDirect(FBindString ClassName, FBindString Signature, asSFuncPtr Function, asECallConvTypes CallConv, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int32 FunctionId = Manager.Engine->RegisterObjectMethod(
		ClassName.ToCString(), Signature.ToCString(),
		Function, CallConv, FunctionPointers.FunctionCaller);
	OnBind(FunctionId, UserData, nullptr);
	return FunctionId;
}

int FAngelscriptBinds::BindBehaviourDirect(FBindString ClassName, asEBehaviours Behaviour, FBindString Signature, asSFuncPtr Function, asECallConvTypes CallConv, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterObjectBehaviour(
		ClassName.ToCString(), Behaviour, Signature.ToCString(),
		FunctionPointers.FunctionPointer,
		FunctionPointers.GetCallConv(),
		FunctionPointers.FunctionCaller);
	OnBind(FunctionId, UserData, nullptr);
	return FunctionId;
}

int FAngelscriptBinds::CompileOutInTest(int FunctionId)
{
	auto& Manager = FAngelscriptManager::Get();
	auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(FunctionId);

	if (UE_BUILD_TEST || UE_BUILD_SHIPPING || (WITH_EDITOR && FAngelscriptManager::bSimulateCooked))
	{
		Function->CompileData->compileOutType = asECompileOutType::CompileOutEntirely;
	}

	if (Manager.ConfigSettings->bForceConstWithinDevelopmentOnlyFunctions)
	{
		Function->traits.SetTrait(asTRAIT_FORCE_CONST_ARGUMENT_EXPRESSIONS, true);
	}

	return FunctionId;
}

int FAngelscriptBinds::CompileOutIfNoLog(int FunctionId)
{
	auto& Manager = FAngelscriptManager::Get();
	auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(FunctionId);

	if (((UE_BUILD_TEST || UE_BUILD_SHIPPING) && !USE_LOGGING_IN_SHIPPING) || (WITH_EDITOR && FAngelscriptManager::bSimulateCooked))
	{
		Function->CompileData->compileOutType = asECompileOutType::CompileOutEntirely;
	}

	if (Manager.ConfigSettings->bForceConstWithinDevelopmentOnlyFunctions)
	{
		Function->traits.SetTrait(asTRAIT_FORCE_CONST_ARGUMENT_EXPRESSIONS, true);
	}

	return FunctionId;
}

int FAngelscriptBinds::CompileOutAsEnsure(int FunctionId)
{
	auto& Manager = FAngelscriptManager::Get();
	auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(FunctionId);
	Function->traits.SetTrait(asTRAIT_NODISCARD, true);

	if (UE_BUILD_SHIPPING || (WITH_EDITOR && FAngelscriptManager::bSimulateCooked))
	{
		Function->CompileData->compileOutType = asECompileOutType::ReplaceWithFirstParam;
	}
	return FunctionId;
}

int FAngelscriptBinds::CompileOutAsCheck(int FunctionId)
{
	auto& Manager = FAngelscriptManager::Get();
	auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(FunctionId);

	if (UE_BUILD_SHIPPING || (WITH_EDITOR && FAngelscriptManager::bSimulateCooked))
	{
		Function->CompileData->compileOutType = asECompileOutType::CompileOutEntirely;
	}

	if (Manager.ConfigSettings->bForceConstWithinDevelopmentOnlyFunctions)
	{
		Function->traits.SetTrait(asTRAIT_FORCE_CONST_ARGUMENT_EXPRESSIONS, true);
	}

	return FunctionId;
}

int FAngelscriptBinds::CompileReplaceWithFirstArgInTest(int FunctionId)
{
	if (UE_BUILD_TEST || UE_BUILD_SHIPPING || (WITH_EDITOR && FAngelscriptManager::bSimulateCooked))
	{
		auto& Manager = FAngelscriptManager::Get();
		auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(FunctionId);
		Function->CompileData->compileOutType = asECompileOutType::ReplaceWithFirstParam;
	}
	return FunctionId;
}

void FAngelscriptBinds::CompileOutPreviousBind()
{
	auto& Manager = FAngelscriptManager::Get();
	auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(PreviouslyBoundFunction);
	Function->CompileData->compileOutType = asECompileOutType::CompileOutEntirely;
}

void FAngelscriptBinds::CompileOutPreviousBindAsMethodChain()
{
	auto& Manager = FAngelscriptManager::Get();
	auto* Function = (asCScriptFunction*)Manager.Engine->GetFunctionById(PreviouslyBoundFunction);
	Function->CompileData->compileOutType = asECompileOutType::CompileOutAsMethodChain;
}

void FAngelscriptBinds::BindProperty(FBindString Signature, size_t Offset)
{
	auto& Manager = FAngelscriptManager::Get();
                                                                                                     
#if WITH_EDITOR
    const int Result = Manager.Engine->RegisterObjectProperty(ClassName.ToCString(), Signature.ToCString(), Offset);
    if (Result >= 0 && !CurrentOrigin.IsNone())
    {
        auto* Type = GetTypeInfo();
        const char* Name = nullptr;
        if (Type && Type->GetPropertyCount() && Type->GetProperty(Type->GetPropertyCount() - 1, &Name) >= 0 && Name)
        {
            const FString PropertyName = UTF8_TO_TCHAR(Name);
            RecordOrigin(Manager.Engine, Type, &PropertyName);
        }
    }
#else
    Manager.Engine->RegisterObjectProperty(ClassName.ToCString(), Signature.ToCString(), Offset);
#endif
                                                                                                   
	PreviouslyBoundPropertyOffset = (int)Offset;
}

void FAngelscriptBinds::BindProperty(FBindString Signature, size_t Offset, const FAngelscriptType::FBindParams& BindParams)
{
	auto& Manager = FAngelscriptManager::Get();
	const asUINT Access = asCObjectProperty::GenerateExposedType(BindParams.bCanEdit, BindParams.bCanRead, BindParams.bCanWrite);
                                                                                                     
#if WITH_EDITOR
    const int Result = Manager.Engine->RegisterObjectProperty(ClassName.ToCString(), Signature.ToCString(), Offset, 0, false, Access, BindParams.bProtected);
    if (Result >= 0 && !CurrentOrigin.IsNone())
    {
        auto* Type = GetTypeInfo();
        const char* Name = nullptr;
        if (Type && Type->GetPropertyCount() && Type->GetProperty(Type->GetPropertyCount() - 1, &Name) >= 0 && Name)
        {
            const FString PropertyName = UTF8_TO_TCHAR(Name);
            RecordOrigin(Manager.Engine, Type, &PropertyName);
        }
    }
#else
    Manager.Engine->RegisterObjectProperty(ClassName.ToCString(), Signature.ToCString(), Offset, 0, false, Access, BindParams.bProtected);
#endif
                                                                                                   
	PreviouslyBoundPropertyOffset = (int)Offset;
}


int FAngelscriptBinds::BindGlobalFunctionCallable(FBindString Signature, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterGlobalFunction(Signature.ToCString(), FunctionPointers.FunctionPointer, asCALL_CDECL, FunctionPointers.FunctionCaller, nullptr);
	OnBind(FunctionId, UserData, nullptr);

	return FunctionId;
}

int FAngelscriptBinds::BindGlobalFunctionDirect(FBindString Signature, asSFuncPtr Function, asECallConvTypes CallConv, FASBindFunctionPointers FunctionPointers, void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterGlobalFunction(Signature.ToCString(), Function, CallConv, FunctionPointers.FunctionCaller);
	OnBind(FunctionId, UserData, nullptr);

	return FunctionId;
}

int FAngelscriptBinds::BindGlobalGenericFunction(FBindString Signature, void(CDECL* Function)(asIScriptGeneric*), void* UserData)
{
	auto& Manager = FAngelscriptManager::Get();
	int FunctionId = Manager.Engine->RegisterGlobalFunction(Signature.ToCString(), asFUNCTION(Function), asCALL_GENERIC, nullptr, nullptr);
	OnBind(FunctionId, UserData, nullptr);

	return FunctionId;
}

void FAngelscriptBinds::BindGlobalVariable(FBindString Signature, const void* Address)
{
	auto& Manager = FAngelscriptManager::Get();
	PreviouslyBoundGlobalProperty = Manager.Engine->RegisterGlobalProperty(Signature.ToCString(), (void*)Address);
                                                                                                     
#if WITH_EDITOR
    if (PreviouslyBoundGlobalProperty >= 0)
        RecordOrigin(Manager.Engine, Manager.Engine->globalProperties[PreviouslyBoundGlobalProperty]);
#endif
                                                                                                   
}

void FAngelscriptBinds::SetPreviousBoundPropertyPureConstant(asQWORD ConstantValue)
{
	auto& Manager = FAngelscriptManager::Get();
	asCGlobalProperty* Property = Manager.Engine->globalProperties[PreviouslyBoundGlobalProperty];
	Property->isPureConstant = true;
	Property->storage = ConstantValue;
}

FAngelscriptBinds::FEnumBind::FEnumBind(FBindString Name)
{
	EnumName = Name;

	auto& Manager = FAngelscriptManager::Get();
	auto* PrevNamespace = Manager.Engine->GetDefaultNamespace();

	TypeId = Manager.Engine->RegisterEnum(Name.ToCString());
                                                                                                     
#if WITH_EDITOR
    if (TypeId >= 0) RecordOrigin(Manager.Engine, Manager.Engine->GetTypeInfoById(TypeId));
#endif
                                                                                                   
}

asITypeInfo* FAngelscriptBinds::FEnumBind::GetTypeInfo()
{
	auto& Manager = FAngelscriptManager::Get();
	return Manager.Engine->GetTypeInfoById(TypeId);
}

void FAngelscriptBinds::FEnumBind::FEnumElement::operator=(int32 Value)
{
	auto& Manager = FAngelscriptManager::Get();
	auto* PrevNamespace = Manager.Engine->GetDefaultNamespace();

	auto AnsiEnumName = Bind->EnumName.ToCString();
	Manager.Engine->RegisterEnumValue(AnsiEnumName, Name.ToCString(), Value);
}

FAngelscriptBinds::FNamespace::FNamespace(FBindString Name)
{
	auto& Manager = FAngelscriptManager::Get();
	PrevNamespace.SetDynamic(Manager.Engine->GetDefaultNamespace());
	Manager.Engine->SetDefaultNamespace(Name.ToCString());
}

FAngelscriptBinds::FNamespace::~FNamespace()
{
	auto& Manager = FAngelscriptManager::Get();
	Manager.Engine->SetDefaultNamespace(PrevNamespace.ToCString());
}

asITypeInfo* FAngelscriptBinds::GetTypeInfo()
{
	if (ScriptType == nullptr && !ClassName.IsEmpty())
	{
		auto& Manager = FAngelscriptManager::Get();
		ScriptType = Manager.Engine->GetTypeInfoByName(ClassName.ToCString());
	}
	return ScriptType;
}

bool FAngelscriptBinds::FNamespace::HasFunction(FBindString FunctionName) const
{
	auto& Manager = FAngelscriptManager::Get();
	return Manager.Engine->registeredGlobalFuncTable.FindFirst(
		FunctionName.ToCString(), Manager.Engine->defaultNamespace
	) != nullptr;
}

int FAngelscriptBinds::GetTypeId()
{
	auto* BindType = ScriptType;
	if (BindType == nullptr)
		BindType = GetTypeInfo();
	if (BindType != nullptr)
		return BindType->GetTypeId();
	else
		return -1;
}

void FAngelscriptBinds::SetTypeUserData(void* UserData)
{
	asCObjectType* objType = (asCObjectType*)GetTypeInfo();
	if (objType != nullptr)
		objType->plainUserData = (asPWORD)UserData;
}

bool FAngelscriptBinds::HasMethod(const FString& MethodName)
{
	auto* Type = GetTypeInfo();
	if (!ensure(Type != nullptr))
		return false;
	return Type->GetMethodByName(TCHAR_TO_ANSI(*MethodName)) != nullptr;
}

void FAngelscriptBinds::DisallowAsMemberVariable()
{
	asCObjectType* objType = (asCObjectType*)GetTypeInfo();
	if (objType != nullptr)
		objType->flags |= asOBJ_DISALLOW_MEMBER;
}

void FAngelscriptBinds::DisallowAsLocalVariable()
{
	asCObjectType* objType = (asCObjectType*)GetTypeInfo();
	if (objType != nullptr)
		objType->flags |= asOBJ_DISALLOW_LOCAL_VALUE;
}

bool FAngelscriptBinds::HasGetter(const FString& PropertyName, bool bEvenIfNotProperty)
{
	// Force directly binding the property if bAllowImplicitPropertyAccessors = false
	if (!FAngelscriptManager::Get().ConfigSettings->bAllowImplicitPropertyAccessors && !bEvenIfNotProperty) return false;
	
	TArray<ANSICHAR, TInlineAllocator<64>> FuncName;
	FuncName.SetNumUninitialized(PropertyName.Len() + 4);
	FuncName[0] = 'G';
	FuncName[1] = 'e';
	FuncName[2] = 't';
	for (int32 i = 0, Count = PropertyName.Len(); i < Count; ++i)
		FuncName[i + 3] = (ANSICHAR)PropertyName[i];
	FuncName[FuncName.Num() - 1] = '\0';

	auto* Type = GetTypeInfo();
	if (!ensure(Type != nullptr))
		return false;
	return Type->GetMethodByName(&FuncName[0]) != nullptr;
}

bool FAngelscriptBinds::HasSetter(const FString& PropertyName, bool bEvenIfNotProperty)
{
	// Force directly binding the property if bAllowImplicitPropertyAccessors = false
	if (!FAngelscriptManager::Get().ConfigSettings->bAllowImplicitPropertyAccessors && !bEvenIfNotProperty) return false;

	TArray<ANSICHAR, TInlineAllocator<64>> FuncName;
	FuncName.SetNumUninitialized(PropertyName.Len() + 4);
	FuncName[0] = 'S';
	FuncName[1] = 'e';
	FuncName[2] = 't';
	for (int32 i = 0, Count = PropertyName.Len(); i < Count; ++i)
		FuncName[i + 3] = (ANSICHAR)PropertyName[i];
	FuncName[FuncName.Num() - 1] = '\0';

	auto* Type = GetTypeInfo();
	if (!ensure(Type != nullptr))
		return false;
	return Type->GetMethodByName(&FuncName[0]) != nullptr;
}

                                                                                                          
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"
namespace AngelscriptCoreExtensionPoints::Private
{
std::atomic<bool> GTransientNativeTracking { false };
constinit std::atomic<asCScriptEngine*> GTransientNativeActionEngine { nullptr };
namespace
{
struct FNativeFunctionWitness
{
    asCScriptEngine* Engine = nullptr;
    bool bRestored = false;
};
FCriticalSection NativeEpochMutex;
TMap<const asCScriptEngine*, uint64> NativeEpochs;
TMap<const asCScriptFunction*, FNativeFunctionWitness> NativeFunctionWitnesses;
uint32 NativeClientCount = 0;
constinit std::atomic<bool> NativeActionInvalidated { false };
thread_local asCScriptEngine* NativeCoreCallEngine = nullptr;
bool NativeMutationPermitted(asCScriptEngine* Engine)
{
    return IsInGameThread() &&
        (GTransientNativeActionEngine.load(std::memory_order_acquire) != Engine || HasNativeCompileCorePermit(Engine));
}
}
bool SetTransientNativeClientCount(uint32 Count)
{
    if (!IsInGameThread() || GTransientNativeActionEngine.load(std::memory_order_acquire)) return false;
    FScopeLock Lock(&NativeEpochMutex);
    NativeClientCount = Count;
    if (Count == 0)
    {
        GTransientNativeTracking.store(false, std::memory_order_release);
        NativeFunctionWitnesses.Empty(); NativeEpochs.Empty();
    }
    else GTransientNativeTracking.store(true, std::memory_order_release);
    return true;
}
bool AdmitNativeRegistryMutation(asCScriptEngine* Engine)
{
    if (!NativeMutationPermitted(Engine)) return false;
    if (NativeCoreCallEngine != Engine)
    {
        FScopeLock Lock(&NativeEpochMutex);
        ++NativeEpochs.FindOrAdd(Engine);
    }
    return true;
}
void NativeFunctionAdded(asCScriptFunction* Function)
{
    if (!Function || Function->funcType != asFUNC_SYSTEM) return;
    FScopeLock Lock(&NativeEpochMutex);
    if (NativeFunctionWitnesses.Contains(Function)) return;
    const bool bRestored = GTransientNativeActionEngine.load(std::memory_order_acquire) == Function->engine;
    NativeFunctionWitnesses.Add(Function, {Function->engine, bRestored});
    if (!bRestored) ++NativeEpochs.FindOrAdd(Function->engine);
}
void NativeFunctionRemoved(asCScriptFunction* Function)
{
    {
        FScopeLock Lock(&NativeEpochMutex);
        auto* Witness = NativeFunctionWitnesses.Find(Function);
        if (!Witness) return;
        if (!Witness->bRestored) ++NativeEpochs.FindOrAdd(Witness->Engine);
        NativeFunctionWitnesses.Remove(Function);
        if (!NativeClientCount)
        {
            GTransientNativeTracking.store(false, std::memory_order_release);
            NativeFunctionWitnesses.Empty(); NativeEpochs.Empty();
        }
    }
}
bool NativeFunctionUserDataChanging(asCScriptFunction* Function)
{
    asCScriptEngine* Engine = nullptr;
    {
        FScopeLock Lock(&NativeEpochMutex);
        const auto* Witness = NativeFunctionWitnesses.Find(Function);
        if (!Witness) return true;
        Engine = Witness->Engine;
    }
    return AdmitNativeRegistryMutation(Engine);
}
uint64 GetNativeCompileTrackingBytes()
{
    FScopeLock Lock(&NativeEpochMutex);
    return NativeEpochs.GetAllocatedSize() + NativeFunctionWitnesses.GetAllocatedSize();
}
uint64 GetNativeRegistryEpoch(const asCScriptEngine* Engine)
{
    FScopeLock Lock(&NativeEpochMutex);
    const auto* Epoch = NativeEpochs.Find(Engine);
    return Epoch ? *Epoch : 0;
}
bool IsNativeCompileActionActive() { return GTransientNativeActionEngine.load(std::memory_order_acquire) != nullptr; }
bool HasNativeCompileCorePermit(const asCScriptEngine* Engine)
{
    return NativeCoreCallEngine == Engine && !NativeActionInvalidated.load(std::memory_order_acquire);
}
bool IsNativeCompileActionUsable(const asCScriptEngine* Engine)
{
    return GTransientNativeActionEngine.load(std::memory_order_acquire) == Engine
        && !NativeActionInvalidated.load(std::memory_order_acquire);
}
void InvalidateNativeCompileAction(const asCScriptEngine* Engine)
{
    if (GTransientNativeActionEngine.load(std::memory_order_acquire) == Engine)
        NativeActionInvalidated.store(true, std::memory_order_release);
}
FNativeCompileActionGuard::FNativeCompileActionGuard(asCScriptEngine* InEngine) : Engine(InEngine)
{
    check(IsInGameThread() && Engine && !GTransientNativeActionEngine.load(std::memory_order_acquire));
    NativeActionInvalidated.store(false, std::memory_order_release);
    GTransientNativeActionEngine.store(Engine, std::memory_order_release);
}
FNativeCompileActionGuard::~FNativeCompileActionGuard()
{
    check(GTransientNativeActionEngine.load(std::memory_order_acquire) == Engine && !NativeCoreCallEngine);
    GTransientNativeActionEngine.store(nullptr, std::memory_order_release);
    NativeActionInvalidated.store(false, std::memory_order_release);
}
FNativeCompileCoreCallGuard::FNativeCompileCoreCallGuard(asCScriptEngine* InEngine) : Engine(InEngine)
{
    check(IsInGameThread() && GTransientNativeActionEngine.load(std::memory_order_acquire) == Engine && !NativeCoreCallEngine);
    NativeCoreCallEngine = Engine;
}
FNativeCompileCoreCallGuard::~FNativeCompileCoreCallGuard()
{
    check(NativeCoreCallEngine == Engine);
    NativeCoreCallEngine = nullptr;
}
FNativeCompileCallbackScope::FNativeCompileCallbackScope(asCScriptEngine*)
    : Previous(NativeCoreCallEngine)
{
    NativeCoreCallEngine = nullptr;
}
FNativeCompileCallbackScope::~FNativeCompileCallbackScope()
{
    check(!NativeCoreCallEngine);
    NativeCoreCallEngine = Previous;
}
}
                                                                                                        

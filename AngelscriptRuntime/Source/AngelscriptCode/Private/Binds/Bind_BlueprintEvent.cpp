#include "AngelscriptBinds.h"
                                                                                                         
#include "Compat/SoloASRuntimeCompat.h"
                                                                                                       
#include "AngelscriptManager.h"
#include "AngelscriptSettings.h"
#include "AngelscriptType.h"

                                                                                                                     
#include "Misc/PackageName.h"
                                                                                                                   
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#include "StartAngelscriptHeaders.h"
#include "as_generic.h"
#include "as_scriptfunction.h"
#include "EndAngelscriptHeaders.h"

#include "Helper_FunctionSignature.h"

#define AS_EVENT_MAX_ARGS 16
#define AS_EVENT_MAX_SIZE 1024

struct FScriptCall;
static FScriptCall* GCurrentCall = nullptr;
static FScriptCall* GStoredCall = nullptr;

TMap<UClass*, TMap<FString, UFunction*>> GBlueprintEventsByScriptName;

UFunction* GetBlueprintEventByScriptName(UClass* Class, const FString& ScriptName)
{
	UClass* CheckClass = Class;
	while(CheckClass != nullptr)
	{
		auto* List = GBlueprintEventsByScriptName.Find(CheckClass);
		if (List != nullptr)
		{
			auto** Function = List->Find(ScriptName);
			if (Function != nullptr)
			{
				return *Function;
			}
		}
		CheckClass = CheckClass->GetSuperClass();
	}

	return nullptr;
}

#define SCRIPTCALL_INLINE FORCEINLINE_DEBUGGABLE
struct alignas(64) FScriptCall
{
	struct FArgumentInBuffer
	{
		FAngelscriptTypeUsage Type;
		SIZE_T Offset;
		void* Reference;
	};

	uint8 ArgumentBuffer[AS_EVENT_MAX_SIZE];
	FArgumentInBuffer ArgumentTypes[AS_EVENT_MAX_ARGS];
	int32 ArgumentIndex = 0;
	SIZE_T ArgumentOffset = 0;

	SCRIPTCALL_INLINE void ResetNonArgumentVariables()
	{
		ArgumentIndex = 0;
		ArgumentOffset = 0;
	}

	SCRIPTCALL_INLINE void ResetArguments()
	{
		for (int32 i = 0; i < ArgumentIndex; ++i)
		{
			void* StoredPtr = &ArgumentBuffer[ArgumentTypes[i].Offset];
			ArgumentTypes[i].Type.DestructValue(StoredPtr);
		}

		ResetNonArgumentVariables();
	}

	SCRIPTCALL_INLINE void ResetArgumentsAndCopyBackReferences()
	{
		for (int32 i = 0; i < ArgumentIndex; ++i)
		{
			auto& ArgType = ArgumentTypes[i];
			void* StoredPtr = &ArgumentBuffer[ArgType.Offset];

			if (ArgType.Type.bIsReference && !ArgType.Type.bIsConst)
				ArgType.Type.CopyValue(StoredPtr, ArgType.Reference);

			ArgType.Type.DestructValue(StoredPtr);
		}

		ResetNonArgumentVariables();
	}

	template<bool TCheckErrors = true, bool TCopyInitialValue = true>
	SCRIPTCALL_INLINE void PushArgument(FAngelscriptTypeUsage& Type, void* ValueRef)
	{
		if ((TCheckErrors || DO_CHECK) && ArgumentIndex >= AS_EVENT_MAX_ARGS)
		{
			ResetArguments();
			FAngelscriptManager::Throw("Too many arguments to event.");
			return;
		}

		int32 ArgumentAlign = Type.GetValueAlignment();
		int32 ArgumentSize = Type.GetValueSize();

		ArgumentOffset = Align(ArgumentOffset, ArgumentAlign);

		if ((TCheckErrors || DO_CHECK) && ArgumentOffset + ArgumentSize >= AS_EVENT_MAX_SIZE)
		{
			ResetArguments();
			FAngelscriptManager::Throw("Arguments to event too large.");
			return;
		}

		auto& ArgType = ArgumentTypes[ArgumentIndex];
		ArgType.Type = Type;
		ArgType.Offset = ArgumentOffset;

		void* StoredPtr = &ArgumentBuffer[ArgumentOffset];
		Type.ConstructValue(StoredPtr);

		if (Type.bIsReference)
		{
			void* OrigValueRef = *(void**)ValueRef;
			if (TCopyInitialValue)
				Type.CopyValue(OrigValueRef, StoredPtr);
			ArgType.Reference = OrigValueRef;
		}
		else
		{
			if (TCopyInitialValue)
			{
				Type.CopyValue(ValueRef, StoredPtr);
			}
		}

		ArgumentOffset += ArgumentSize;
		ArgumentIndex += 1;
	}

	SCRIPTCALL_INLINE void ExecutePreamble()
	{
		// TODO: Check argument types to event's argument list so we don't cause crashes

		check(GCurrentCall == this);
		check(IsInGameThread());
		GCurrentCall = nullptr;
	}

	SCRIPTCALL_INLINE void ExecuteCleanup()
	{
		ResetArgumentsAndCopyBackReferences();

		// We store one call struct for future use
		if (GStoredCall == nullptr)
		{
			GStoredCall = this;
		}
		else
		{
			this->~FScriptCall();
			FMemory::Free(this);
		}
	}

	SCRIPTCALL_INLINE void ExecuteEvent(UObject* Object, FName EventName)
	{
                                                                                                                     
                                                                                                                   
		UFunction* Function = Object->FindFunctionChecked(EventName);
		ExecutePreamble();

		//check(Function->ParmsSize == ArgumentOffset);

		Object->ProcessEvent(Function, &ArgumentBuffer[0]);

		ExecuteCleanup();
	}

	SCRIPTCALL_INLINE void ExecuteDelegate(FScriptDelegate& Delegate)
	{
		ExecutePreamble();

		Delegate.ProcessDelegate<UObject>(&ArgumentBuffer[0]);

		ExecuteCleanup();
	}

	SCRIPTCALL_INLINE void ExecuteMulticastDelegate(FMulticastScriptDelegate& Delegate)
	{
		ExecutePreamble();

                                                                                                  
                                                                                                 
		SoloASBridge::Compat::ProcessMulticastDelegate(Delegate, &ArgumentBuffer[0]);
                                                                                               

		ExecuteCleanup();
	}
};
// SOLOAS-COMPAT-END

SCRIPTCALL_INLINE FScriptCall& CurrentCall()
{
	if (GCurrentCall == nullptr)
	{
		if (GStoredCall != nullptr)
		{
			GCurrentCall = GStoredCall;
			GStoredCall = nullptr;
		}
		else
		{
			GCurrentCall = (FScriptCall*)FMemory::Malloc(sizeof(FScriptCall), alignof(FScriptCall));
			new(GCurrentCall) FScriptCall();
		}
	}
	return *GCurrentCall;
}

FORCEINLINE FScriptCall& CurrentCall_NoCheck()
{
	return *GCurrentCall;
}

ANGELSCRIPTCODE_API void RetrieveAngelscriptEventCallParms(void*& OutEventCall, void*& OutParms)
{
	FScriptCall& Call = CurrentCall();
	Call.ExecutePreamble();

	OutEventCall = &Call;
	OutParms = &Call.ArgumentBuffer[0];
}

ANGELSCRIPTCODE_API void ReturnAngelscriptEventCallParms(void* EventCall, void* Parms)
{
	((FScriptCall*)EventCall)->ExecuteCleanup();
}

void BindPushArgument(FAngelscriptManager& Manager, const FString& PushTypeName, const FAngelscriptTypeUsage& Type)
{
	Manager.BoundBlueprintEventArgumentSpecializations.Add(PushTypeName);

	// Create a 'push argument' function
	FAngelscriptTypeUsage* TypePtr = new FAngelscriptTypeUsage(Type);
	TypePtr->bIsReference = false;
	TypePtr->bIsConst = false;

	FString Decl = FString::Printf(TEXT("void __Evt_PushArgument__%s(const %s& if_handle_then_const Value)"),
		*PushTypeName,
		*Type.GetAngelscriptDeclaration(FAngelscriptType::FunctionArgument));

	FAngelscriptBinds::BindGlobalFunction(Decl, [](void* ArgumentRef)
	{
		FAngelscriptTypeUsage Type = *FAngelscriptManager::GetCurrentFunctionUserData<FAngelscriptTypeUsage>();
		CurrentCall().PushArgument(Type, ArgumentRef);
	}, TypePtr);
	SCRIPT_NATIVE_PUSH_ARG();

	// Create a 'push argument ref' function
	Decl = FString::Printf(TEXT("void __Evt_PushArgumentRef__%s(%s& Value)"),
		*PushTypeName,
		*Type.GetAngelscriptDeclaration(FAngelscriptType::FunctionArgument));

	FAngelscriptBinds::BindGlobalFunction(Decl, [](void* ArgumentRef)
	{
		FAngelscriptTypeUsage Type = *FAngelscriptManager::GetCurrentFunctionUserData<FAngelscriptTypeUsage>();
		Type.bIsReference = true;

		CurrentCall().PushArgument(Type, &ArgumentRef);
	}, TypePtr);
	SCRIPT_NATIVE_PUSH_ARG_REF();
}

void BindAliasedPushArgument(FAngelscriptManager& Manager, const FString& PushTypeName, const FAngelscriptType* Type)
{
	if (Manager.BoundBlueprintEventArgumentSpecializations.Contains(PushTypeName))
		return;

	FAngelscriptTypeUsage Usage;
	Usage.Type = Type;
	BindPushArgument(Manager, PushTypeName, Usage);
}

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_BlueprintEvents(FAngelscriptBinds::EOrder::Late, []
{
	auto& Manager = FAngelscriptManager::Get();

	// Make sure aliased arguments are bound
	BindAliasedPushArgument(Manager, TEXT("int"), FAngelscriptType::TYPE_int32);
	BindAliasedPushArgument(Manager, TEXT("int64"), FAngelscriptType::TYPE_int64);
	BindAliasedPushArgument(Manager, TEXT("int16"), FAngelscriptType::TYPE_int16);
	BindAliasedPushArgument(Manager, TEXT("int8"), FAngelscriptType::TYPE_int8);
	BindAliasedPushArgument(Manager, TEXT("int32"), FAngelscriptType::TYPE_int32);
	BindAliasedPushArgument(Manager, TEXT("uint"), FAngelscriptType::TYPE_uint32);
	BindAliasedPushArgument(Manager, TEXT("uint64"), FAngelscriptType::TYPE_uint64);
	BindAliasedPushArgument(Manager, TEXT("uint16"), FAngelscriptType::TYPE_uint16);
	BindAliasedPushArgument(Manager, TEXT("uint8"), FAngelscriptType::TYPE_uint8);
	BindAliasedPushArgument(Manager, TEXT("uint32"), FAngelscriptType::TYPE_uint32);
	BindAliasedPushArgument(Manager, TEXT("bool"), FAngelscriptType::TYPE_bool);
	BindAliasedPushArgument(Manager, TEXT("float32"), FAngelscriptType::TYPE_float32);
	BindAliasedPushArgument(Manager, TEXT("float64"), FAngelscriptType::TYPE_float64);

	if (FAngelscriptManager::ConfigSettings->bScriptFloatIsFloat64)
		BindAliasedPushArgument(Manager, TEXT("float"), FAngelscriptType::TYPE_float64);
	else
		BindAliasedPushArgument(Manager, TEXT("float"), FAngelscriptType::TYPE_float32);

	// Bind a generic 'push argument' function that does a runtime type lookup
	FAngelscriptBinds::BindGlobalFunction("void __Evt_PushArgument(const ?& Value)", [](void* ArgumentRef, int ArgumentType)
	{
		FAngelscriptTypeUsage Type = FAngelscriptTypeUsage::FromTypeId(ArgumentType);
		CurrentCall().PushArgument(Type, ArgumentRef);
	});
	SCRIPT_NATIVE_PUSH_ARG();

	// Bind a generic 'push argument ref' function that does a runtime type lookup
	FAngelscriptBinds::BindGlobalFunction("void __Evt_PushArgumentRef(?& Value)",
	[](void* ArgumentRef, int ArgumentType)
	{
		FAngelscriptTypeUsage Type = FAngelscriptTypeUsage::FromTypeId(ArgumentType);
		Type.bIsReference = true;
		Type.bIsConst = false;

		CurrentCall().PushArgument(Type, &ArgumentRef);
	});
	SCRIPT_NATIVE_PUSH_ARG_REF();

	// Bind the actual call execution
	FAngelscriptBinds::BindGlobalFunction("void __Evt_Execute(const UObject Object, const FName& Name)", [](UObject* Object, const FName& Name)
	{
		CurrentCall().ExecuteEvent(Object, Name);
	});
	SCRIPT_NATIVE_EVENT_FUNCTION_EXECUTE();

	// Generic call delegate
	FAngelscriptBinds::BindGlobalFunction("void __Evt_ExecuteDelegate(const _FScriptDelegate& Delegate)",
	[](FScriptDelegate& Delegate)
	{
		// TODO: Signature checking?

		CurrentCall().ExecuteDelegate(Delegate);
	});
	SCRIPT_NATIVE_DELEGATE_EXECUTE();

	// Generic call multicast delegate
	FAngelscriptBinds::BindGlobalFunction("void __Evt_ExecuteDelegate(const _FMulticastScriptDelegate& Delegate)",
	[](FMulticastScriptDelegate& Delegate)
	{
		// TODO: Signature checking?

		CurrentCall().ExecuteMulticastDelegate(Delegate);
	});
	SCRIPT_NATIVE_MULTICAST_EXECUTE();
});

// Called from Bind_BlueprintCallable
struct FBlueprintEventSignature
{
	FAngelscriptTypeUsage ReturnType;
	FAngelscriptTypeUsage Arguments[AS_EVENT_MAX_ARGS];
	FAngelscriptTypeUsage MixinType;
	int32 ArgCount = 0;
	int32 OutReferences[AS_EVENT_MAX_ARGS];
	int32 OutCount = 0;
	FName FunctionName;
	UObject* StaticObject = nullptr;
	bool bInitReturn = false;
	bool bZeroReturnPtr = false;
	UFunction* UnrealFunction = nullptr;
};


void CallStaticWithSignature(asIScriptGeneric* InGeneric)
{
	asCGeneric* Generic = static_cast<asCGeneric*>(InGeneric);
	auto* Function = (asCScriptFunction*)Generic->GetFunction();
	auto* Sig = (FBlueprintEventSignature*)Function->GetUserData();

	FScriptCall& Call = CurrentCall();
	for (int32 Arg = 0; Arg < Sig->ArgCount; ++Arg)
		Call.PushArgument<false>(Sig->Arguments[Arg], Generic->GetAddressOfArg(Arg));
	if (Sig->ReturnType.IsValid())
	{
		void* ReturnPtr = Generic->GetAddressOfReturnLocation();
		if (Sig->bInitReturn)
			Sig->ReturnType.ConstructValue(ReturnPtr);
		else if (Sig->bZeroReturnPtr)
			*(void**)ReturnPtr = nullptr;
		Call.PushArgument<false,false>(Sig->ReturnType, &ReturnPtr);
	}
	Call.ExecuteEvent(Sig->StaticObject, Sig->FunctionName);
}

void CallEventWithSignature(asIScriptGeneric* InGeneric)
{
	asCGeneric* Generic = static_cast<asCGeneric*>(InGeneric);
	auto* Function = Generic->GetFunction();
	auto* Sig = (FBlueprintEventSignature*)Function->GetUserData();

	FScriptCall& Call = CurrentCall();
	for (int32 Arg = 0; Arg < Sig->ArgCount; ++Arg)
		Call.PushArgument<false>(Sig->Arguments[Arg], Generic->GetAddressOfArg(Arg));
	if (Sig->ReturnType.IsValid())
	{
		void* ReturnPtr = Generic->GetAddressOfReturnLocation();
		if (Sig->bInitReturn)
			Sig->ReturnType.ConstructValue(ReturnPtr);
		else if (Sig->bZeroReturnPtr)
			*(void**)ReturnPtr = nullptr;
		Call.PushArgument<false,false>(Sig->ReturnType, &ReturnPtr);
	}
                                                                                                                     
		Call.ExecuteEvent((UObject*)Generic->GetObject(), Sig->FunctionName);
                                                                                                                   
}

void CallMixinWithSignature(asIScriptGeneric* InGeneric)
{
	asCGeneric* Generic = static_cast<asCGeneric*>(InGeneric);
	auto* Function = Generic->GetFunction();
	auto* Sig = (FBlueprintEventSignature*)Function->GetUserData();

	FScriptCall& Call = CurrentCall();

	UObject* MixinObject = (UObject*)Generic->GetObject();
	Call.PushArgument<false>(Sig->MixinType, &MixinObject);
	for (int32 Arg = 0; Arg < Sig->ArgCount; ++Arg)
		Call.PushArgument<false>(Sig->Arguments[Arg], Generic->GetAddressOfArg(Arg));
	if (Sig->ReturnType.IsValid())
	{
		void* ReturnPtr = Generic->GetAddressOfReturnLocation();
		if (Sig->bInitReturn)
			Sig->ReturnType.ConstructValue(ReturnPtr);
		else if (Sig->bZeroReturnPtr)
			*(void**)ReturnPtr = nullptr;
		Call.PushArgument<false,false>(Sig->ReturnType, &ReturnPtr);
	}
	Call.ExecuteEvent(Sig->StaticObject, Sig->FunctionName);
}

static const FName NAME_Event_DeprecatedFunction("DeprecatedFunction");
static const FName NAME_Event_NotInAngelscript("NotInAngelscript");
static const FName NAME_Event_BlueprintInternalUseOnly("BlueprintInternalUseOnly");
static const FName NAME_Event_ConstructionScript("UserConstructionScript");
static const FName NAME_Event_AllowAngelscriptOverride("AllowAngelscriptOverride");
static const FName NAME_Event_ScriptCallable("ScriptCallable");

void BindBlueprintEvent(
	const FAngelscriptTypeUsage& InType,
	UFunction* Function,
	FAngelscriptMethodBind& DBBind
#if !AS_USE_BIND_DB
	, const TCHAR* OverrideName
#endif
)
{

#if AS_USE_BIND_DB
	FAngelscriptFunctionSignature Signature;
	Signature.InitFromDB(InType, Function, DBBind, /* bInitTypes= */ true);

#elif !AS_USE_BIND_DB
	// Don't bind functions that are deprecated
	if (Function->HasMetaData(NAME_Event_DeprecatedFunction))
		return;

	// Specifically excluded functions are not bound
	if (Function->HasMetaData(NAME_Event_NotInAngelscript))
		return;

	// BlueprintInternalUseOnly functions are not bound, with the hardcoded exception of constructionscript
	if (Function->HasMetaData(NAME_Event_BlueprintInternalUseOnly) && Function->GetFName() != NAME_Event_ConstructionScript && !Function->HasMetaData(NAME_Event_AllowAngelscriptOverride))
		return;

                                                                                                       
	if (Function->GetFName() == NAME_Event_ConstructionScript)
	{
		OverrideName = TEXT("ConstructionScript");
	}
                                                                                                     
	FAngelscriptFunctionSignature Signature(InType, Function, OverrideName);
#endif

	// Don't bind things that have types that are unknown to us
	if (!Signature.bAllTypesValid)
		return;
	if (Signature.ArgumentTypes.Num() > AS_EVENT_MAX_ARGS)
		return;

	auto* Sig = new FBlueprintEventSignature;
	Sig->FunctionName = Function->GetFName();
	Sig->ArgCount = Signature.ArgumentTypes.Num();
	Sig->ReturnType = Signature.ReturnType;
	check(!Sig->ReturnType.bIsReference);
	Sig->ReturnType.bIsReference = true;
	for (int32 i = 0; i < Sig->ArgCount; ++i)
		Sig->Arguments[i] = Signature.ArgumentTypes[i];

	if (Sig->ReturnType.IsValid())
	{
		Sig->bInitReturn = Sig->ReturnType.CanConstruct() && Sig->ReturnType.NeedConstruct();
		Sig->bZeroReturnPtr = !Sig->bInitReturn && Sig->ReturnType.Type->IsObjectPointer();
	}

	if (Signature.TargetType == FAngelscriptFunctionSignature::EBindTargetType::GlobalFunction)
	{
		Sig->StaticObject = InType.GetClass()->GetDefaultObject(false);

		FAngelscriptBinds::FNamespace Namespace(Signature.ClassName);
		int32 FunctionId = FAngelscriptBinds::BindGlobalFunctionDirect(Signature.Declaration,
			asFUNCTION(CallStaticWithSignature), asCALL_GENERIC, FASBindFunctionPointers{}, Sig);
		Signature.ModifyScriptFunction(FunctionId);
	}
	else if (Signature.TargetType == FAngelscriptFunctionSignature::EBindTargetType::MixinMethod)
	{
		Sig->StaticObject = InType.GetClass()->GetDefaultObject(false);
		Sig->MixinType = InType;

		int32 FunctionId = FAngelscriptBinds::BindMethodDirect(
			Signature.ClassName,
			Signature.Declaration,
			asFUNCTION(CallMixinWithSignature), asCALL_GENERIC, FASBindFunctionPointers{}, Sig);
		Signature.ModifyScriptFunction(FunctionId);
	}
	else if (Signature.TargetType == FAngelscriptFunctionSignature::EBindTargetType::Method)
	{
		int32 FunctionId = FAngelscriptBinds::BindMethodDirect(InType.GetAngelscriptTypeName(),
			Signature.Declaration,
			asFUNCTION(CallEventWithSignature), asCALL_GENERIC, FASBindFunctionPointers{}, Sig);
		Signature.ModifyScriptFunction(FunctionId);
	}
	else
	{
		checkf(false, TEXT("Bind target type is not supported for BlueprintEvent"));
		return;
	}

#if WITH_EDITOR
	if (!Function->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure) && !Function->HasMetaData(NAME_Event_ScriptCallable))
		FAngelscriptBinds::SetPreviousBindIsCallable(false);
#endif

	GBlueprintEventsByScriptName.FindOrAdd(CastChecked<UClass>(Function->GetOuter())).Add(Signature.ScriptName, Function);

#if AS_CAN_GENERATE_JIT
#if AS_USE_BIND_DB
	SCRIPT_NATIVE_UFUNCTION(Function, FPackageName::ObjectPathToObjectName(DBBind.UnrealPath), false);
#else
	SCRIPT_NATIVE_UFUNCTION(Function, Function->GetName(), false);
#endif
#endif

#if !AS_USE_BIND_DB
	Signature.WriteToDB(DBBind);
#endif
}

template<bool TIsMulticast, bool TErrorIfUnbound>
void CallDelegateEvent(asIScriptGeneric* InGeneric)
{
	asCGeneric* Generic = static_cast<asCGeneric*>(InGeneric);

	auto* Function = (asCScriptFunction*)Generic->GetFunction();
	auto* Sig = (FBlueprintEventSignature*)Function->GetUserData();
	void* Object = Generic->GetObject();
	if (!TIsMulticast)
	{
		FScriptDelegate& ScriptDelegate = *(FScriptDelegate*)Object;
		if (!ScriptDelegate.IsBound())
		{
			if (TErrorIfUnbound)
				FAngelscriptManager::Throw("Executing unbound delegate.");
			return;
		}
	}
	else
	{
		FMulticastScriptDelegate& ScriptDelegate = *(FMulticastScriptDelegate*)Object;
		if (!ScriptDelegate.IsBound())
		{
			if (TErrorIfUnbound)
				FAngelscriptManager::Throw("Executing unbound delegate.");
			return;
		}
	}

	FScriptCall& Call = CurrentCall();
	for (int32 Arg = 0; Arg < Sig->ArgCount; ++Arg)
		Call.PushArgument<false>(Sig->Arguments[Arg], Generic->GetAddressOfArg(Arg));
	if (Sig->ReturnType.IsValid())
	{
		void* ReturnPtr = Generic->GetAddressOfReturnLocation();
		if (Sig->bInitReturn)
			Sig->ReturnType.ConstructValue(ReturnPtr);
		else if (Sig->bZeroReturnPtr)
			*(void**)ReturnPtr = nullptr;
		Call.PushArgument<false,false>(Sig->ReturnType, &ReturnPtr);
	}

	if (!TIsMulticast)
	{
		FScriptDelegate& ScriptDelegate = *(FScriptDelegate*)Object;
		Call.ExecuteDelegate(ScriptDelegate);
	}
	else
	{
		FMulticastScriptDelegate& ScriptDelegate = *(FMulticastScriptDelegate*)Object;
		Call.ExecuteMulticastDelegate(ScriptDelegate);
	}
}

void CallSparseDelegate(asIScriptGeneric* InGeneric)
{
	asCGeneric* Generic = static_cast<asCGeneric*>(InGeneric);

	auto* Function = Generic->GetFunction();
	auto* Sig = (FBlueprintEventSignature*)Function->GetUserData();
	void* Object = Generic->GetObject();

	FSparseDelegate& ScriptDelegate = *(FSparseDelegate*)Object;
	if (!ScriptDelegate.IsBound())
		return;

	FScriptCall& Call = CurrentCall();
	for (int32 Arg = 0; Arg < Sig->ArgCount; ++Arg)
		Call.PushArgument<false>(Sig->Arguments[Arg], Generic->GetAddressOfArg(Arg));
	if (Sig->ReturnType.IsValid())
	{
		void* ReturnPtr = Generic->GetAddressOfReturnLocation();
		if (Sig->bInitReturn)
			Sig->ReturnType.ConstructValue(ReturnPtr);
		else if (Sig->bZeroReturnPtr)
			*(void**)ReturnPtr = nullptr;
		Call.PushArgument<false,false>(Sig->ReturnType, &ReturnPtr);
	}

	USparseDelegateFunction* SparseDelegateFunc = CastChecked<USparseDelegateFunction>(Sig->UnrealFunction);
	UObject* OwningObject = FSparseDelegateStorage::ResolveSparseOwner(ScriptDelegate, SparseDelegateFunc->OwningClassName, SparseDelegateFunc->DelegateName);
	FMulticastScriptDelegate* MulticastDelegate = FSparseDelegateStorage::GetMulticastDelegate(OwningObject, SparseDelegateFunc->DelegateName);
	if (MulticastDelegate != nullptr)
	{
		Call.ExecuteMulticastDelegate(*MulticastDelegate);
	}
	else
	{
		// This probably shouldn't happen, but call an empty delegate to be safe
		FMulticastScriptDelegate EmptyDelegate;
		Call.ExecuteMulticastDelegate(EmptyDelegate);
	}
}

void BindDelegateEvent(
	FAngelscriptBinds& Delegate_,
	UFunction* Function,
#if AS_USE_BIND_DB
	const FAngelscriptDelegateBind& DBBind,
#else
	FAngelscriptDelegateBind& DBBind,
#endif
	bool bIsMulticast, bool bIsSparse)
{
#if AS_USE_BIND_DB
	if (DBBind.Declaration.IsEmpty())
		return;
#endif

	FAngelscriptTypeUsage ReturnType;
	TArray<FAngelscriptTypeUsage> ArgumentTypes;
	TArray<FString> ArgumentNames;
	TArray<FString> ArgumentDefaults;

	bool bAllTypesValid = true;

	// Map all properties in the UFunction to FAngelscriptTypes
	for( TFieldIterator<FProperty> It(Function); It && (It->PropertyFlags & CPF_Parm); ++It )
	{
		FProperty* Property = *It;
		FAngelscriptTypeUsage Type = FAngelscriptTypeUsage::FromProperty(Property);

		if (!Type.IsValid() || !Type.CanCopy() || !Type.CanConstruct() || !Type.CanDestruct())
		{
			bAllTypesValid = false;
			break;
		}

		if( Property->PropertyFlags & CPF_ReturnParm )
		{
			ensure(!ReturnType.IsValid());
			ReturnType = Type;
		}
		else
		{
			ArgumentTypes.Add(Type);

#if !AS_USE_BIND_DB
			ArgumentNames.Add(Property->GetName());

			// This is a hack!
			//  We want to add the &in to the parameter if it is a const reference,
			//  that way we know that this requires an inref.
			if ((Property->PropertyFlags & CPF_OutParm) && (Property->PropertyFlags & CPF_ConstParm))
                                                                                                                                      
#if 0
                                                                                                                                    
				ArgumentNames.Last() = TEXT("in ") + ArgumentNames.Last();
                                                                                                                               
#endif
			{
				ArgumentTypes.Last().bIsReference = true;
				ArgumentTypes.Last().bIsConst = true;
				ArgumentNames.Last() = TEXT("in ") + ArgumentNames.Last();
			}
                                                                                                                             
#else
                                                                                                                             
			if ((Property->PropertyFlags & CPF_OutParm) && (Property->PropertyFlags & CPF_ConstParm))
			{
				ArgumentTypes.Last().bIsReference = true;
				ArgumentTypes.Last().bIsConst = true;
			}
                                                                                                                           
#endif
		}
	}

	// Don't bind things that have types that are unknown to us
	if (!bAllTypesValid)
		return;
	if (ArgumentTypes.Num() > AS_EVENT_MAX_ARGS)
		return;

	auto* Sig = new FBlueprintEventSignature;
	Sig->UnrealFunction = Function;
	Sig->FunctionName = Function->GetFName();
	Sig->ArgCount = ArgumentTypes.Num();
	Sig->ReturnType = ReturnType;
	check(!Sig->ReturnType.bIsReference);
	Sig->ReturnType.bIsReference = true;
	for (int32 i = 0; i < Sig->ArgCount; ++i)
		Sig->Arguments[i] = ArgumentTypes[i];

	if (Sig->ReturnType.IsValid())
	{
		Sig->bInitReturn = Sig->ReturnType.CanConstruct() && Sig->ReturnType.NeedConstruct();
		Sig->bZeroReturnPtr = !Sig->bInitReturn && Sig->ReturnType.Type->IsObjectPointer();
	}

	if (bIsSparse)
	{
#if !AS_USE_BIND_DB
		DBBind.Declaration = FAngelscriptType::BuildFunctionDeclaration(ReturnType, TEXT("Broadcast"), ArgumentTypes, ArgumentNames, ArgumentDefaults, true);
#endif

		Delegate_.GenericMethod(
			DBBind.Declaration,
			&CallSparseDelegate, Sig);
		FAngelscriptBinds::SetPreviousBindUnsafeDuringConstruction(true);
	}
	else if (bIsMulticast)
	{
#if !AS_USE_BIND_DB
		DBBind.Declaration = FAngelscriptType::BuildFunctionDeclaration(ReturnType, TEXT("Broadcast"), ArgumentTypes, ArgumentNames, ArgumentDefaults, true);
#endif

		Delegate_.GenericMethod(
			DBBind.Declaration,
			&CallDelegateEvent<true,false>, Sig);
		FAngelscriptBinds::SetPreviousBindUnsafeDuringConstruction(true);
	}
	else
	{
#if !AS_USE_BIND_DB
		DBBind.Declaration = FAngelscriptType::BuildFunctionDeclaration(FAngelscriptTypeUsage(), TEXT(""), ArgumentTypes, ArgumentNames, ArgumentDefaults, true);
		bool bRemovedReturnType = DBBind.Declaration.RemoveFromStart(TEXT("void ("));
		check(bRemovedReturnType);
#endif

		FString ReturnDecl;
		if (ReturnType.IsValid())
			ReturnDecl = ReturnType.GetAngelscriptDeclaration(FAngelscriptType::EAngelscriptDeclarationMode::FunctionReturnValue);
		else
			ReturnDecl = TEXT("void");

		Delegate_.GenericMethod(
			ReturnDecl + TEXT(" Execute(") + DBBind.Declaration,
			&CallDelegateEvent<false,true>, Sig);
		FAngelscriptBinds::SetPreviousBindUnsafeDuringConstruction(true);

		Delegate_.GenericMethod(
			ReturnDecl + TEXT(" ExecuteIfBound(") + DBBind.Declaration,
			&CallDelegateEvent<false,false>, Sig);
		FAngelscriptBinds::SetPreviousBindUnsafeDuringConstruction(true);
	}
}
                                                                                                  
#include "AngelscriptCoreExtensionPoints.h"
namespace AngelscriptCoreExtensionPoints
{
	UFunction* FindBlueprintEventByScriptName(UClass* Class, const FString& ScriptName)
	{
		return GetBlueprintEventByScriptName(Class, ScriptName);
	}
}
                                                                                                

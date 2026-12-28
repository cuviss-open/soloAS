// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// B3 core: TTask<T>, FTask/FTaskCommon/FTaskEvent, FTaskControlInfo,
// UE::Tasks namespace functions, and the task priority/flag enums.
#include "Bind_TaskSystem.h"
#include "Runtime/Launch/Resources/Version.h"

#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "Shared/ManualBindHelpers.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptManager.h"

// asCString (used by the TemplateCallback error-message channel) is only
// forward-declared in the Runtime public headers; its definition lives in the
// publicly exported ThirdParty/source include path.
#include "as_string.h"

#include "AngelscriptManualBindCoreFoundationOperations.h"
#include "AngelscriptManualBindCoreFoundationPointers.h"

#include "HAL/UnrealMemory.h"
#include "HAL/Event.h"
#include "HAL/PlatformTime.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"

#include "Async/ManualResetEvent.h"

#include <atomic>


namespace Foundation = AngelscriptAutoBind::Foundation;
namespace {
asITypeInfo* FindScriptTypeByDeclaration(const FString& Declaration)
	{
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		if (Engine == nullptr || Declaration.IsEmpty())
		{
			return nullptr;
		}
		const FTCHARToUTF8 DeclarationUtf8(*Declaration);
		const uint32 ModuleCount = Engine->GetModuleCount();
		for (uint32 ModuleIndex = 0; ModuleIndex < ModuleCount; ++ModuleIndex)
		{
			asIScriptModule* Module = Engine->GetModuleByIndex(ModuleIndex);
			if (Module == nullptr)
			{
				continue;
			}
			if (asITypeInfo* Info = Module->GetTypeInfoByDecl(DeclarationUtf8.Get()))
			{
				return Info;
			}
		}
		return nullptr;
	}
bool AreTwoUsagesEquivalent(const FAngelscriptTypeUsage& Usage, const FAngelscriptTypeUsage& Other)
	{
		if (Usage.Type == nullptr || Other.Type == nullptr)
		{
			return false;
		}
		if (Usage.Type != Other.Type)
		{
			return false;
		}
		return Usage.Type->IsTypeEquivalent(Usage, Other);
	}
FString TypeNameToShow(FString Name) { return Name == TEXT("float") ? TEXT("float64") : Name; }
}
namespace AngelscriptAutoBind::Manual
{
int32 GetTypeIdByName(const FString& InName)
{
	// rewrite F1: ResolveTypeByDeclaration replaces the per-module
	// GetTypeIdByDecl loop as the primary channel; the module fallback keeps
	// script-declared types resolvable. The -1 sentinel is kept for
	// byte-identical behavior; the Optional form is the safe variant.
	if (InName.IsEmpty())
	{
		return -1;
	}
	Foundation::FTypeSnapshot Snapshot;
	if (Foundation::ResolveTypeByDeclaration(InName, Snapshot) && Snapshot.Token.IsValid())
	{
		return Snapshot.Token.TypeId;
	}
	if (const asITypeInfo* Info = FindScriptTypeByDeclaration(InName))
	{
		return Info->GetTypeId();
	}
	return -1;
}

int GetTypeIdFromProperty(const FProperty& Property)
{
	// keep-with-fix R1: FromProperty + GetAngelscriptTypeInfo()->GetTypeId()
	// replace the origin's module-loop name round-trip.
	const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromProperty(&const_cast<FProperty&>(Property));
	if (Usage.Type == nullptr)
	{
		return -1;
	}
	if (const asITypeInfo* Info = Usage.Type->GetAngelscriptTypeInfo(Usage))
	{
		return Info->GetTypeId();
	}
	// Object and struct properties resolve through their UStruct directly;
	// FUObjectType carries no asITypeInfo in this Runtime flavor.
	UStruct* PropertyStruct = Usage.GetUnrealStruct();
	if (PropertyStruct == nullptr)
	{
		PropertyStruct = Usage.GetClass();
	}
	if (PropertyStruct == nullptr)
	{
		// keep-with-fix R2: in UE5 every UPROPERTY object member is stored as
		// TObjectPtr, whose wrapper type reports no class and only the generic
		// "TObjectPtr" name (the pointed-to class lives in SubTypes[0]). The
		// origin ran on raw-pointer properties where the per-class type
		// answered directly, so read the class from the property itself.
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
		{
			PropertyStruct = ObjectProperty->PropertyClass;
		}
	}
	if (PropertyStruct != nullptr)
	{
		Foundation::FTypeSnapshot Snapshot;
		if (Foundation::ResolveTypeByUStruct(PropertyStruct, Snapshot) && Snapshot.Token.IsValid())
		{
			return Snapshot.Token.TypeId;
		}
	}
	// Remaining struct types resolve through the Foundation hub by their
	// angelscript name. Primitive types have no script name, so they return
	// -1 exactly like the origin did (its name round-trip produced "").
	const FString TypeName = Usage.Type->GetAngelscriptTypeName(Usage);
	if (TypeName.IsEmpty())
	{
		return -1;
	}
	Foundation::FTypeSnapshot Snapshot;
	if (!Foundation::ResolveTypeByDeclaration(TypeName, Snapshot) || !Snapshot.Token.IsValid())
	{
		return -1;
	}
	return Snapshot.Token.TypeId;
}

TArray<FProperty*> GetUFunctionParamProperties(const UFunction* Function)
{
	if (!Function)
	{
		return {};
	}

	TArray<FProperty*> BindableParams;
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		FProperty* Prop = *It;
		if (!Prop->GetFName().ToString().StartsWith(TEXT("__")))
		{
			BindableParams.Add(Prop);
		}
	}
	return BindableParams;
}

bool InvokeFunction_VerifyArgs(UObject* TargetObject,
                                                   const FName FunctionName,
                                                   void* ReturnParam, int ReturnTypeId,
                                                   bool bWithReturn,
                                                   const TArray<void*>& ArgValues,
                                                   const TArray<int>& ArgTypeIds)
{
	if (ArgValues.Num() != ArgTypeIds.Num())
	{
		UE_LOG(LogTemp, Verbose, TEXT("ArgValues and ArgTypeIds count mismatch."));
		return false;
	}

	UFunction* Function = TargetObject ? TargetObject->FindFunction(FunctionName) : nullptr;
	if (!Function)
	{
		UE_LOG(LogTemp, Verbose, TEXT("Function '%s' not found on '%s'"),
		       *FunctionName.ToString(), *GetNameSafe(TargetObject));
		return false;
	}

	int32 ParamIndex = 0;
	const TArray<FProperty*> BindableParams = GetUFunctionParamProperties(Function);
	for (FProperty* Prop : BindableParams)
	{
		FAngelscriptTypeUsage PropUsage = FAngelscriptTypeUsage::FromProperty(Prop);

		if (Prop->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			if (ReturnTypeId >= 0 && PropUsage.Type != nullptr)
			{
				const FAngelscriptTypeUsage ReturnUsage = FAngelscriptTypeUsage::FromTypeId(
					ReturnTypeId);
				if (!AreTwoTypesEquivalent(PropUsage, ReturnUsage))
				{
					const FString PropTypeNameInAS = TypeNameToShow(
						PropUsage.Type->GetAngelscriptTypeName(PropUsage));
					const FString ReturnTypeNameInAS = TypeNameToShow(
						ReturnUsage.Type != nullptr
							? ReturnUsage.Type->GetAngelscriptTypeName(ReturnUsage)
							: TEXT("?"));
					UE_LOG(LogTemp, Verbose,
					       TEXT(
						       "Return type mismatch for function '%s': Need Type: '%s', Your input type : '%s'"
					       ),
					       *FunctionName.ToString(), *PropTypeNameInAS, *ReturnTypeNameInAS);
					return false;
				}
			}
			continue;
		}

		if (ParamIndex >= ArgValues.Num())
		{
			UE_LOG(LogTemp, Verbose,
			       TEXT("Function '%s' expects more parameters than provided"),
			       *FunctionName.ToString());
			return false;
		}

		const int TypeId = ArgTypeIds[ParamIndex];
		const FAngelscriptTypeUsage ArgUsage = FAngelscriptTypeUsage::FromTypeId(TypeId);
		if (!AreTwoTypesEquivalent(PropUsage, ArgUsage))
		{
			const FString PropTypeNameInAS = TypeNameToShow(
				PropUsage.Type != nullptr
					? PropUsage.Type->GetAngelscriptTypeName(PropUsage)
					: TEXT("?"));
			const FString ArgTypeNameInAS = TypeNameToShow(
				ArgUsage.Type != nullptr
					? ArgUsage.Type->GetAngelscriptTypeName(ArgUsage)
					: TEXT("?"));
			UE_LOG(LogTemp, Verbose,
			       TEXT(
				       "Function '%s' argument %d type mismatch: Need Type: '%s', Your input type : '%s'"
			       ),
			       *FunctionName.ToString(), ParamIndex, *PropTypeNameInAS, *ArgTypeNameInAS);
			return false;
		}

		++ParamIndex;
	}

	if (ParamIndex != ArgValues.Num())
	{
		UE_LOG(LogTemp, Verbose,
		       TEXT("Function '%s' expects %d arguments; %d provided"),
		       *FunctionName.ToString(), ParamIndex, ArgValues.Num());
		return false;
	}

	return InvokeFunctionDynamic(TargetObject, Function, ReturnParam, bWithReturn, ArgValues);
}

bool InvokeFunctionDynamic(UObject* TargetObject, UFunction* Function,
                                               void* ReturnParam, bool bWithReturn,
                                               const TArray<void*>& ArgValues)
{
	if (!TargetObject || !Function)
	{
		return false;
	}

	const TArray<FProperty*> BindableParams = GetUFunctionParamProperties(Function);

	int32 NumInputParams = 0;
	for (FProperty* Prop : BindableParams)
	{
		if (!Prop->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			++NumInputParams;
		}
	}

	if (ArgValues.Num() != NumInputParams)
	{
		UE_LOG(LogTemp, Verbose,
		       TEXT("InvokeFunctionDynamic: argument count mismatch for '%s'. Expected %d, got %d"),
		       *Function->GetName(), NumInputParams, ArgValues.Num());
		return false;
	}

	uint8* Params = static_cast<uint8*>(FMemory_Alloca(Function->ParmsSize));
	FMemory::Memzero(Params, Function->ParmsSize);

	// RAII guard so every InitializeValue is paired with DestroyValue even on
	// early returns or exceptions.
	struct FParamsCleanup
	{
		uint8* Buffer;
		const TArray<FProperty*>& Props;
		bool bInitialized;

		FParamsCleanup(uint8* InBuffer, const TArray<FProperty*>& InProps)
			: Buffer(InBuffer), Props(InProps), bInitialized(false) {}

		~FParamsCleanup()
		{
			if (!bInitialized)
			{
				return;
			}
			for (FProperty* Prop : Props)
			{
				Prop->DestroyValue(Prop->ContainerPtrToValuePtr<void>(Buffer));
			}
		}
	} ParamsCleanup(Params, BindableParams);

	for (FProperty* Prop : BindableParams)
	{
		Prop->InitializeValue(Prop->ContainerPtrToValuePtr<void>(Params));
	}
	ParamsCleanup.bInitialized = true;

	int32 InputIndex = 0;
	for (FProperty* Prop : BindableParams)
	{
		if (Prop->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			continue;
		}

		if (InputIndex < ArgValues.Num() && ArgValues[InputIndex] != nullptr)
		{
			void* DestPtr = Prop->ContainerPtrToValuePtr<void>(Params);
			Prop->CopyCompleteValue(DestPtr, ArgValues[InputIndex]);
		}
		++InputIndex;
	}

	TargetObject->ProcessEvent(Function, Params);

	int32 OutIndex = 0;
	for (FProperty* Prop : BindableParams)
	{
		void* SrcPtr = Prop->ContainerPtrToValuePtr<void>(Params);

		if (Prop->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			if (bWithReturn && ReturnParam != nullptr)
			{
				Prop->CopyCompleteValue(ReturnParam, SrcPtr);
			}
		}
		else
		{
			if (OutIndex < ArgValues.Num() && ArgValues[OutIndex] != nullptr &&
			    ArgValues[OutIndex] != SrcPtr)
			{
				Prop->CopyCompleteValue(ArgValues[OutIndex], SrcPtr);
			}
			++OutIndex;
		}
	}

	return true;
}

bool AreTwoTypesEquivalent(const FAngelscriptTypeUsage& Usage,
                                               const FAngelscriptTypeUsage& Other,
                                               bool bCheckIsReference, bool bCheckIsConst)
{
	if (!AreTwoUsagesEquivalent(Usage, Other))
	{
		return false;
	}
	if (bCheckIsReference && Usage.bIsReference != Other.bIsReference)
	{
		return false;
	}
	if (bCheckIsConst && Usage.bIsConst != Other.bIsConst)
	{
		return false;
	}
	return true;
}
}
using namespace AngelscriptAutoBind::Foundation;

// === FTaskOperations implementation =========================================
namespace
{
	FRWLock GTaskOperationsLock;
	TMap<const asITypeInfo*, FTaskOperations*> GTaskOperationsMap;
}

FTaskOperations* FTaskOperations::GetTaskOperations(asITypeInfo* Meta)
{
	if (Meta == nullptr)
	{
		return nullptr;
	}
	FReadScopeLock Lock(GTaskOperationsLock);
	return GTaskOperationsMap.FindRef(Meta);
}

void FTaskOperations::SetTaskOperations(asITypeInfo* Meta, FTaskOperations* Ops)
{
	if (Meta == nullptr)
	{
		return;
	}
	FWriteScopeLock Lock(GTaskOperationsLock);
	GTaskOperationsMap.Add(Meta, Ops);
}

FTaskOperations::FTaskOperations(const FAngelscriptTypeUsage& SubType)
	: Type(SubType)
	, bValid(SubType.IsValid())
{
	if (bValid)
	{
		TypeSize = SubType.GetValueSize();
		Alignment = SubType.GetValueAlignment();
	}
}

bool FTaskOperations::IsVoid() const
{
	// keep-as-is: the origin resolves FVoid through the reflected struct.
	if (const UStruct* Struct = Type.GetUnrealStruct())
	{
		return Struct == FVoid::StaticStruct();
	}
	return false;
}

bool FTaskOperations::IsSubTypeSuitable() const
{
	return bValid;
}

FTaskOperations* FTaskOperations::ValidateOperations(asITypeInfo* TemplateType, asCString* ErrorMessage)
{
	FTaskOperations* Existing = GetTaskOperations(TemplateType);
	if (Existing != nullptr)
	{
		return Existing;
	}

	const int32 SubTypeId = TemplateType->GetSubTypeId(0);
	const FAngelscriptTypeUsage SubType = FAngelscriptTypeUsage::FromTypeId(SubTypeId);
	if (!SubType.IsValid())
	{
		if (ErrorMessage != nullptr)
		{
			*ErrorMessage = "Failed to resolve TTask subtype";
		}
		return nullptr;
	}

	FTaskOperations* Ops = new FTaskOperations(SubType);
	FTaskOperations::SetTaskOperations(TemplateType, Ops);
	return Ops;
}

// === LaunchGenericTask definition ===========================================
// No static here: the header declares these templates with external linkage
// (a static definition after an extern declaration is a nonstandard extension).
template<typename... TArgs>
FTask_ForBind LaunchGenericTask(
	const FString& DebugName,
	const FTaskControlInfo& ControlInfo,
	UObject* InTarget,
	FName Func,
	TArgs&&... Args)
{
	if (!InTarget || Func.IsNone())
	{
		return FTask_ForBind();
	}
	TWeakObjectPtr<UObject> Target_Weak = InTarget;

	TArray<FBoundArgument> BoundArgs;
	CaptureArgs(BoundArgs, Args...);

	return UE::Tasks::Launch(*DebugName,
		[Target_Weak, Func, BoundArgs = MoveTemp(BoundArgs), DebugName]() mutable -> FSharedPtrAny
		{
			FSharedPtrAny AnyResult{};

			UObject* ThisTarget = Target_Weak.Get();
			// keep-with-fix: the origin checked != nullptr and aborted when the
			// target was valid, so the task never executed.
			if (ThisTarget == nullptr)
			{
				return AnyResult;
			}

			UFunction* Function = ThisTarget->FindFunction(Func);
			if (!Function)
			{
				return AnyResult;
			}

			FProperty* ReturnProp = B3TaskBinds::GetFunctionReturnProperty(Function);
			const bool bWithReturn = ReturnProp != nullptr;
			const int32 ReturnTypeId = bWithReturn ? AngelscriptAutoBind::Manual::GetTypeIdFromProperty(*ReturnProp) : -1;

			FTypeToken ReturnToken;
			FTypeOperationHandle ReturnHandle;
			FTypeOperationsSnapshot ReturnOps;
			void* ReturnPtr = nullptr;
			if (bWithReturn)
			{
				if (!B3TaskBinds::ResolveTokenForTypeId(ReturnTypeId, ReturnToken))
				{
					return AnyResult;
				}
				if (!AcquireTypeOperations(ReturnToken, ReturnHandle, ReturnOps))
				{
					return AnyResult;
				}
				ReturnPtr = FMemory::Malloc(ReturnOps.ValueSize, ReturnOps.ValueAlignment);
				if (!ReturnPtr || !Construct(ReturnHandle, ReturnPtr))
				{
					FMemory::Free(ReturnPtr);
					return AnyResult;
				}
			}

			TArray<void*> ArgValues;
			TArray<int32> ArgTypeIds;
			TArray<void*> TempArgBuffers;
			TArray<FTypeOperationHandle> TempArgHandles;
			ArgValues.Reserve(BoundArgs.Num());
			ArgTypeIds.Reserve(BoundArgs.Num());

			const auto Cleanup = [&](bool bFreeReturn)
			{
				// GetValue below is copy-ASSIGN semantics, so every temp buffer
				// holds a constructed value and must be destructed before free
				// (freeing a raw FString buffer would leak/corrupt).
				for (int32 BufIndex = 0; BufIndex < TempArgBuffers.Num(); ++BufIndex)
				{
					Destruct(TempArgHandles[BufIndex], TempArgBuffers[BufIndex]);
					FMemory::Free(TempArgBuffers[BufIndex]);
				}
				if (bFreeReturn && ReturnPtr)
				{
					Destruct(ReturnHandle, ReturnPtr);
					FMemory::Free(ReturnPtr);
				}
			};

			for (FBoundArgument& Arg : BoundArgs)
			{
				if (Arg.bIsObject)
				{
					UObject* Resolved = Arg.ObjectValue.Get();
					if (!Resolved)
					{
						Cleanup(true);
						return AnyResult;
					}
					ArgValues.Add(&Resolved);
					ArgTypeIds.Add(Arg.TypeId);
				}
				else
				{
					if (!B3TaskBinds::RefreshBoundArgument(Arg))
					{
						Cleanup(true);
						return AnyResult;
					}
					void* Temp = FMemory::Malloc(Arg.ValueSize, Arg.ValueAlignment);
					// GetValue copy-assigns; the destination must be constructed
					// first or non-trivial types (FString) assign into garbage.
					const bool bConstructed = Temp != nullptr && Construct(Arg.Handle, Temp);
					if (!bConstructed || !Arg.Value.GetValue(Arg.Token, Temp)
						|| !IsTypeOperationForToken(Arg.Handle, Arg.Token))
					{
						if (Temp)
						{
							if (bConstructed)
							{
								Destruct(Arg.Handle, Temp);
							}
							FMemory::Free(Temp);
						}
						Cleanup(true);
						return AnyResult;
					}
					ArgValues.Add(Temp);
					ArgTypeIds.Add(Arg.TypeId);
					TempArgBuffers.Add(Temp);
					TempArgHandles.Add(Arg.Handle);
				}
			}

			bool bSuccess = AngelscriptAutoBind::Manual::InvokeFunction_VerifyArgs(
				ThisTarget, Func, ReturnPtr, ReturnTypeId, bWithReturn, ArgValues, ArgTypeIds);
			if (bSuccess && !B3TaskBinds::AreBoundArgumentsCurrent(BoundArgs))
			{
				bSuccess = false;
			}

			if (bSuccess && bWithReturn)
			{
				AnyResult = FSharedPtrAny::MakeCopy(ReturnToken, ReturnPtr);
			}

			Cleanup(true);
			return AnyResult;
		},
		UE::Tasks::Prerequisites(ControlInfo.GetPrerequisites()),
		ControlInfo.Priority,
		ControlInfo.ExtendedPriority,
		ControlInfo.Flags);
}

// === Explicit 0-6 argument launch shims =====================================
static FTask_ForBind LaunchGenericTask_0Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func);
}
static FTask_ForBind LaunchGenericTask_1Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func, A1, T1);
}
static FTask_ForBind LaunchGenericTask_2Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2);
}
static FTask_ForBind LaunchGenericTask_3Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3);
}
static FTask_ForBind LaunchGenericTask_4Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4);
}
static FTask_ForBind LaunchGenericTask_5Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5);
}
static FTask_ForBind LaunchGenericTask_6Param(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5, void* A6, int32 T6)
{
	return LaunchGenericTask(DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5, A6, T6);
}

// === TTask type description =================================================
struct FAngelscriptTaskType final : FAngelscriptType
{
	virtual FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT("TTask"); }
	virtual bool CanQueryPropertyType() const override { return false; }
	virtual bool CanBeTemplateSubType() const override { return false; }
	virtual bool RequiresProperty(const FAngelscriptTypeUsage& Usage) const override { return false; }
	virtual bool HasReferences(const FAngelscriptTypeUsage& Usage) const override { return false; }
	virtual bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	virtual bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }

	virtual void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		const auto& SourceTask = *static_cast<FTask_ForBind*>(SourcePtr);
		new (DestinationPtr) FTask_ForBind(SourceTask);
	}

	virtual bool CanConstruct(const FAngelscriptTypeUsage& Usage) const override
	{
		return Usage.SubTypes.Num() == 1;
	}

	virtual bool NeedConstruct(const FAngelscriptTypeUsage& Usage) const override { return true; }

	virtual void ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		new (DestinationPtr) FTask_ForBind();
	}

	virtual bool CanDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	virtual bool NeedDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }

	virtual void DestructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		static_cast<FTask_ForBind*>(DestinationPtr)->~FTask_ForBind();
	}

	virtual int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override
	{
		return sizeof(FTask_ForBind);
	}

	virtual int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const override
	{
		return alignof(FTask_ForBind);
	}

	virtual bool CanCompare(const FAngelscriptTypeUsage& Usage) const override { return true; }

	virtual bool IsValueEqual(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		const auto& SourceTask = *static_cast<FTask_ForBind*>(SourcePtr);
		const auto& DestTask = *static_cast<FTask_ForBind*>(DestinationPtr);
		return SourceTask == DestTask;
	}

	virtual bool GetDebuggerValue(const FAngelscriptTypeUsage& Usage, void* Address, struct FDebuggerValue& Value) const override
	{
		const auto& Task = *static_cast<FTask_ForBind*>(Address);
		Value.Type = Usage.GetAngelscriptDeclaration();
		Value.Value = FString::Printf(TEXT("TTask [Valid: %s, Completed: %s]"),
			Task.IsValid() ? TEXT("true") : TEXT("false"),
			Task.IsCompleted() ? TEXT("true") : TEXT("false"));
		Value.bHasMembers = Task.IsValid();
		return true;
	}

	virtual bool GetDebuggerScope(const FAngelscriptTypeUsage& Usage, void* Address, struct FDebuggerScope& Scope) const override
	{
		const auto& Task = *static_cast<FTask_ForBind*>(Address);
		if (!Task.IsValid())
		{
			return false;
		}
		FDebuggerValue ValidValue;
		ValidValue.Name = TEXT("IsValid");
		ValidValue.Type = TEXT("bool");
		ValidValue.Value = TEXT("true");
		Scope.Values.Add(MoveTemp(ValidValue));

		FDebuggerValue CompletedValue;
		CompletedValue.Name = TEXT("IsCompleted");
		CompletedValue.Type = TEXT("bool");
		CompletedValue.Value = Task.IsCompleted() ? TEXT("true") : TEXT("false");
		Scope.Values.Add(MoveTemp(CompletedValue));
		return true;
	}
};

// === TTask member binds =====================================================
namespace FAngelscriptTaskBinds
{
	// keep-with-fix: the origin used check() here. Meta comes through the
	// ScriptObjectType first-param channel, which B3 is the first consumer of in
	// this runtime; a missing/unsuitable operations block now throws a script
	// exception (the VM aborts the call) instead of crashing on a null deref.
	static bool GuardOps(asITypeInfo* Meta)
	{
		FTaskOperations* Ops = (Meta != nullptr) ? FTaskOperations::GetTaskOperations(Meta) : nullptr;
		if (Ops != nullptr && Ops->IsSubTypeSuitable())
		{
			return true;
		}
		FAngelscriptManager::Throw("TTask template operations missing or unsuitable");
		return false;
	}

	static bool IsUserInputValid(asITypeInfo* Meta, UObject* TargetObj, const FName TargetFunc)
	{
		if (!TargetObj)
		{
			FAngelscriptManager::Throw("TargetObj is null");
			return false;
		}
		UFunction* Function = TargetObj->FindFunction(TargetFunc);
		if (!Function)
		{
			FAngelscriptManager::Throw("TargetFunc is not found in TargetObj");
			return false;
		}

		const FTaskOperations* Ops = FTaskOperations::GetTaskOperations(Meta);
		if (Ops == nullptr)
		{
			FAngelscriptManager::Throw("TTask template operations are missing (template callback did not store userdata)");
			return false;
		}
		FProperty* ReturnParmProp = B3TaskBinds::GetFunctionReturnProperty(Function);
		if (!ReturnParmProp)
		{
			if (!Ops->IsVoid())
			{
				FAngelscriptManager::Throw("TargetFunc has no ReturnParm so template subtype must be FVoid");
				return false;
			}
		}
		else
		{
			const FAngelscriptTypeUsage ReturnParmUsage = FAngelscriptTypeUsage::FromProperty(ReturnParmProp);
			if (!AngelscriptAutoBind::Manual::AreTwoTypesEquivalent(ReturnParmUsage, Ops->Type))
			{
				FAngelscriptManager::Throw("TargetFunc ReturnParm is not suitable for this template subtype");
				return false;
			}
		}
		return true;
	}

	static void Construct_Default(FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		if (!GuardOps(Meta)) return;
		new (&Task) FTask_ForBind();
	}

	static void CopyConstruct(FAngelscriptTask& Task, asITypeInfo* Meta, const FAngelscriptTask& Other)
	{
		if (!GuardOps(Meta)) return;
		const auto& OtherTask = GetTTask<FTask_ForBind>(Other);
		new (&Task) FTask_ForBind(OtherTask);
	}

	static void Destruct(FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		if (!GuardOps(Meta)) return;
		auto& TaskObj = GetTTask<FTask_ForBind>(Task);
		TaskObj.~FTask_ForBind();
	}

	static FAngelscriptTask& OpAssign(FAngelscriptTask& Task, asITypeInfo* Meta, const FAngelscriptTask& Other)
	{
		if (!GuardOps(Meta)) return Task;
		auto& TaskObj = GetTTask<FTask_ForBind>(Task);
		const auto& OtherTask = GetTTask<FTask_ForBind>(Other);
		TaskObj = OtherTask;
		return Task;
	}

	static bool IsValid(const FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task).IsValid();
	}

	static bool IsCompleted(const FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task).IsCompleted();
	}

	static bool Wait(const FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task).Wait();
	}

	static bool WaitWithTimeout(const FAngelscriptTask& Task, asITypeInfo* Meta, FTimespan Timeout)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task).Wait(Timeout);
	}

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 task handles do not expose retraction [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	static bool TryRetractAndExecute(FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task).TryRetractAndExecute();
	}
#endif
// SOLOAS-COMPAT-END

	static bool OpEquals(const FAngelscriptTask& Task, asITypeInfo* Meta, const FAngelscriptTask& Other)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task) == GetTTask<FTask_ForBind>(Other);
	}

	static bool OpNotEquals(const FAngelscriptTask& Task, asITypeInfo* Meta, const FAngelscriptTask& Other)
	{
		if (!GuardOps(Meta)) return false;
		return GetTTask<FTask_ForBind>(Task) != GetTTask<FTask_ForBind>(Other);
	}

	static FString ToString(const FAngelscriptTask& Task, asITypeInfo* Meta)
	{
		const auto& TaskObj = GetTTask<FTask_ForBind>(Task);
		return FString::Printf(TEXT("TTask [Valid: %s, Completed: %s]"),
			TaskObj.IsValid() ? TEXT("true") : TEXT("false"),
			TaskObj.IsCompleted() ? TEXT("true") : TEXT("false"));
	}

// keep-with-fix: the origin declares one exact-arity signature per overload.
// C++ default arguments do NOT narrow the deduced function-pointer type, so a
// single macro with defaulted trailing parameters would make the bind thunk
// unpack arguments the VM never pushed (reading uninitialized FunctionArgs
// slots). Each arity therefore gets its own exact parameter list.
#define CONSTRUCT_NPARAMS(N) \
	static void Construct_##N##Params(FAngelscriptTask& Task, asITypeInfo* Meta, \
		const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* TargetObj, const FName TargetFunc \
		CTOR_PARAMS_##N) \
	{ \
		if (FTaskOperations::GetTaskOperations(Meta) == nullptr) \
		{ \
			FAngelscriptManager::Throw("TTask template operations missing at construction"); \
			return; \
		} \
		if (!IsUserInputValid(Meta, TargetObj, TargetFunc)) return; \
		FTask_ForBind TempTask = LaunchGenericTask_##N##Param(DebugName, ControlInfo, TargetObj, TargetFunc \
			CONCAT_EXTRA_ARGS(N)); \
		new (&Task) FTask_ForBind(MoveTemp(TempTask)); \
	}

#define CTOR_PARAMS_0
#define CTOR_PARAMS_1 , void* A1, int32 T1
#define CTOR_PARAMS_2 , void* A1, int32 T1, void* A2, int32 T2
#define CTOR_PARAMS_3 , void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3
#define CTOR_PARAMS_4 , void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4
#define CTOR_PARAMS_5 , void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5
#define CTOR_PARAMS_6 , void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5, void* A6, int32 T6

#define CONCAT_EXTRA_ARGS(N) \
	CONCAT_EXTRA_ARGS_##N
#define CONCAT_EXTRA_ARGS_0
#define CONCAT_EXTRA_ARGS_1 , A1, T1
#define CONCAT_EXTRA_ARGS_2 , A1, T1, A2, T2
#define CONCAT_EXTRA_ARGS_3 , A1, T1, A2, T2, A3, T3
#define CONCAT_EXTRA_ARGS_4 , A1, T1, A2, T2, A3, T3, A4, T4
#define CONCAT_EXTRA_ARGS_5 , A1, T1, A2, T2, A3, T3, A4, T4, A5, T5
#define CONCAT_EXTRA_ARGS_6 , A1, T1, A2, T2, A3, T3, A4, T4, A5, T5, A6, T6

	CONSTRUCT_NPARAMS(0)
	CONSTRUCT_NPARAMS(1)
	CONSTRUCT_NPARAMS(2)
	CONSTRUCT_NPARAMS(3)
	CONSTRUCT_NPARAMS(4)
	CONSTRUCT_NPARAMS(5)
	CONSTRUCT_NPARAMS(6)

#undef CTOR_PARAMS_6
#undef CTOR_PARAMS_5
#undef CTOR_PARAMS_4
#undef CTOR_PARAMS_3
#undef CTOR_PARAMS_2
#undef CTOR_PARAMS_1
#undef CTOR_PARAMS_0
#undef CONCAT_EXTRA_ARGS_6
#undef CONCAT_EXTRA_ARGS_5
#undef CONCAT_EXTRA_ARGS_4
#undef CONCAT_EXTRA_ARGS_3
#undef CONCAT_EXTRA_ARGS_2
#undef CONCAT_EXTRA_ARGS_1
#undef CONCAT_EXTRA_ARGS_0
#undef CONCAT_EXTRA_ARGS
#undef CONSTRUCT_NPARAMS
}

// === TTask registration =====================================================
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_TTask(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bTemplate = true;
	Flags.TemplateType = "<T>";
	Flags.ExtraFlags |= asOBJ_TEMPLATE_SUBTYPE_COVARIANT;
	auto ThisBind = FAngelscriptBinds::ValueClass("TTask<class T>", sizeof(FTask_ForBind), Flags);
	FAngelscriptType::Register(ThisBind, new FAngelscriptTaskType());

	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(),
		TEXT("A struct template representing an asynchronous task with result type T\n"
		"Used for managing asynchronous operation\n"
		"Provides methods to check status, wait for completion, and retrieve a result\n"
		"If don't need result, use FVoid as T, and then it can bind to any function\n"));

	ThisBind.Constructor("void f()", &FAngelscriptTaskBinds::Construct_Default);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor("void f(const TTask<T>& Other)", &FAngelscriptTaskBinds::CopyConstruct);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Destructor("void f()", &FAngelscriptTaskBinds::Destruct);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.TemplateCallback("bool f(int&in Type, int&out ErrorMessage)",
		[](asITypeInfo* TemplateType, asCString* ErrorMessage) -> bool
		{
			return FTaskOperations::ValidateOperations(TemplateType, ErrorMessage) != nullptr;
		});

	// EXCLUDED (broken-origin): the origin bound a nested-template
	// TSharedPtr-of-T GetResult on TTask<T>, but the Hazelight declaration
	// parser rejects that return type at RegisterObjectMethod time
	// (asINVALID_DECLARATION: "Expected identifier", in both the ValueClass and
	// the deferred ExistingClass contexts), so the method never actually
	// registered in the original implementation either. Results remain
	// reachable through the FTask view: ToFTask().GetResult() (FSharedPtrAny&).

	ThisBind.Method("TTask<T>& opAssign(const TTask<T>& Other)", &FAngelscriptTaskBinds::OpAssign);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Assignment operator");
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_TTask_Constructors(static_cast<int32>(FAngelscriptBinds::EOrder::Late), []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("TTask<T>");

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc)",
		&FAngelscriptTaskBinds::Construct_0Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1)",
		&FAngelscriptTaskBinds::Construct_1Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2)",
		&FAngelscriptTaskBinds::Construct_2Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3)",
		&FAngelscriptTaskBinds::Construct_3Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4)",
		&FAngelscriptTaskBinds::Construct_4Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5)",
		&FAngelscriptTaskBinds::Construct_5Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Constructor(
		"void f(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5, ?&out A6)",
		&FAngelscriptTaskBinds::Construct_6Params);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_TTask_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("TTask<T>");

	ThisBind.Method("FTask ToFTask() const", [](FAngelscriptTask& Task) -> FTask_ForBind
	{
		return GetTTask<FTask_ForBind>(Task);
	});
	ThisBind.Method("FTask opImplConv() const", [](FAngelscriptTask& Task) -> FTask_ForBind
	{
		return GetTTask<FTask_ForBind>(Task);
	});

	ThisBind.Method("FTaskCommon ToFTaskCommon() const", [](FAngelscriptTask& Task) -> FTaskCommon
	{
		return GetTTask<FTask_ForBind>(Task);
	});
	ThisBind.Method("FTaskCommon opImplConv() const", [](FAngelscriptTask& Task) -> FTaskCommon
	{
		return GetTTask<FTask_ForBind>(Task);
	});

	ThisBind.Method("bool IsValid() const", &FAngelscriptTaskBinds::IsValid);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Returns true if the task handle is valid");

	ThisBind.Method("bool IsCompleted() const", &FAngelscriptTaskBinds::IsCompleted);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Returns true if the task execution is completed");

	ThisBind.Method("bool IsAwaitable() const", [](const FAngelscriptTask& Task)
	{
		return GetTTask<FTask_ForBind>(Task).IsAwaitable();
	});
	SCRIPT_BIND_DOCUMENTATION("return IsValid() && Pimpl->IsAwaitable();\n"
		"returns true if it's valid to wait for the task completion.\n"
		"it's not valid to wait for a task e.g. from inside task's execution, as this would deadlock");

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 task handles do not expose priority accessors [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("ETaskPriority GetPriority() const", [](const FAngelscriptTask& Task)
	{
		return GetTTask<FTask_ForBind>(Task).GetPriority();
	});
	ThisBind.Method("EExtendedTaskPriority GetExtendedPriority() const", [](const FAngelscriptTask& Task)
	{
		return GetTTask<FTask_ForBind>(Task).GetExtendedPriority();
	});
#endif
// SOLOAS-COMPAT-END

	ThisBind.Method("bool Wait() const", &FAngelscriptTaskBinds::Wait);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Waits for task completion without timeout\n@return true if the task is completed");

	ThisBind.Method("bool Wait(FTimespan Timeout) const", &FAngelscriptTaskBinds::WaitWithTimeout);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Waits for task completion with timeout\n@return true if the task is completed");

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 task handles do not expose retraction [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("bool TryRetractAndExecute()", &FAngelscriptTaskBinds::TryRetractAndExecute);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Tries to finish the task on the current thread if not already started");
#endif
// SOLOAS-COMPAT-END

	ThisBind.Method("bool opEquals(const TTask<T>& Other) const", &FAngelscriptTaskBinds::OpEquals);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Method("bool opNotEquals(const TTask<T>& Other) const", &FAngelscriptTaskBinds::OpNotEquals);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();

	ThisBind.Method("FString ToString() const", &FAngelscriptTaskBinds::ToString);
	FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
	SCRIPT_BIND_DOCUMENTATION("Returns string representation of the task");
});

// === UE::Tasks namespace functions ==========================================
static FTask_ForBind MakeCompletedTask_1Param(void* A1, int32 T1)
{
	if (!A1 || T1 < 0)
	{
		return FTask_ForBind();
	}

	FTypeToken Token;
	if (!B3TaskBinds::ResolveTokenForTypeId(T1, Token))
	{
		return FTask_ForBind();
	}

	FSharedPtrAny Value = FSharedPtrAny::MakeCopy(Token, A1);
	if (!Value.IsValid())
	{
		return FTask_ForBind();
	}

	return UE::Tasks::Launch(
		UE_SOURCE_LOCATION,
		[Value]() mutable -> FSharedPtrAny
		{
			return Value;
		},
		UE::Tasks::ETaskPriority::Default,
		UE::Tasks::EExtendedTaskPriority::Inline);
}

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_UE_Tasks_GlobalFunction(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	FAngelscriptBinds::FNamespace ns("UE_Tasks");

	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject InTarget, FName Func)",
		&LaunchGenericTask_0Param);
	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, FName Func, ?&out A1)",
		&LaunchGenericTask_1Param);
	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, FName Func, ?&out A1, ?&out A2)",
		&LaunchGenericTask_2Param);
	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, FName Func, ?&out A1, ?&out A2, ?&out A3)",
		&LaunchGenericTask_3Param);
	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, FName Func, ?&out A1, ?&out A2, ?&out A3, ?&out A4)",
		&LaunchGenericTask_4Param);
	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, FName Func, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5)",
		&LaunchGenericTask_5Param);
	FAngelscriptBinds::BindGlobalFunction(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, FName Func, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5, ?&out A6)",
		&LaunchGenericTask_6Param);

	FAngelscriptBinds::BindGlobalFunction(
		"void AddNested(const FTask& Nested)", [](const FTask& Nested)
	{
		UE::Tasks::AddNested(Nested);
	});
	SCRIPT_GLOBAL_DOCUMENTATION("Adds the nested task to the task that is being currently executed by the current thread. A parent task is not flagged completed\n"
		"until all nested tasks are completed. It's similar to explicitly waiting for a sub-task at the end of its parent task, except explicit waiting\n"
		"blocks the worker executing the parent task until the sub-task is completed. With nested tasks, the worker won't be blocked");

	FAngelscriptBinds::BindGlobalFunction(
		"bool Wait(const TArray<FTask>& Tasks, FTimespan InTimeout = FTimespan::MaxValue())", [](const TArray<FTask>& Tasks, FTimespan InTimeout)
	{
		return UE::Tasks::Wait(Tasks, InTimeout);
	});
	SCRIPT_GLOBAL_DOCUMENTATION("wait for multiple tasks, with timeout\n"
		"@param TaskCollectionType - an iterable collection of `TTask<T>`, e.g. `TArray<FTask>`");

	FAngelscriptBinds::BindGlobalFunction(
		"int32 WaitAny(const TArray<FTask>& Tasks, FTimespan Timeout = FTimespan::MaxValue())",
		[](const TArray<FTask>& Tasks, FTimespan Timeout) -> int32
	{
		if (UNLIKELY(Tasks.Num() == 0))
		{
			return INDEX_NONE;
		}

		for (int32 Index = 0; Index < Tasks.Num(); ++Index)
		{
			if (Tasks[Index].IsCompleted())
			{
				return Index;
			}
		}

		struct FSharedData
		{
			UE::FManualResetEvent Event;
			std::atomic<int32> CompletedTaskIndex{ 0 };
		};
		TSharedRef<FSharedData> SharedData = MakeShared<FSharedData>();

		for (int32 Index = 0; Index < Tasks.Num(); ++Index)
		{
			UE::Tasks::Launch(UE_SOURCE_LOCATION,
				[SharedData, Index]
				{
					SharedData->CompletedTaskIndex.store(Index, std::memory_order_relaxed);
					SharedData->Event.Notify();
				},
				UE::Tasks::Prerequisites(Tasks[Index]),
				UE::Tasks::ETaskPriority::Default,
				UE::Tasks::EExtendedTaskPriority::Inline);
		}

		if (SharedData->Event.WaitFor(UE::FMonotonicTimeSpan::FromMilliseconds(Timeout.GetTotalMilliseconds())))
		{
			return SharedData->CompletedTaskIndex.load(std::memory_order_relaxed);
		}
		return INDEX_NONE;
	});
	SCRIPT_GLOBAL_DOCUMENTATION("Blocks the current thread until any of the given tasks is completed.\n"
		"Is slightly more efficient than `Any().Wait()`.\n"
		"Returns the index of the first completed task, or `INDEX_NONE` on timeout");

	FAngelscriptBinds::BindGlobalFunction(
		"FTask Any(const TArray<FTask>& Tasks)", [](const TArray<FTask>& Tasks) -> FTask_ForBind
	{
		if (UNLIKELY(Tasks.Num() == 0))
		{
			return FTask_ForBind();
		}

		struct FSharedData
		{
			UE::FManualResetEvent Event;
		};
		TSharedRef<FSharedData> SharedData = MakeShared<FSharedData>();

		for (const FTask_ForBind& Task : Tasks)
		{
			UE::Tasks::Launch(UE_SOURCE_LOCATION,
				[SharedData]()
				{
					SharedData->Event.Notify();
				},
				UE::Tasks::Prerequisites(Task),
				UE::Tasks::ETaskPriority::Default,
				UE::Tasks::EExtendedTaskPriority::Inline);
		}

		return UE::Tasks::Launch(UE_SOURCE_LOCATION,
			[SharedData]() mutable -> FSharedPtrAny
			{
				SharedData->Event.Wait();
				return FSharedPtrAny();
			},
			UE::Tasks::ETaskPriority::Default,
			UE::Tasks::EExtendedTaskPriority::Inline);
	});
	SCRIPT_GLOBAL_DOCUMENTATION("Returns a task that gets completed as soon as any of the given tasks gets completed");

	FAngelscriptBinds::BindGlobalFunction(
		"FTask MakeCompletedTask(?&in InValue)", &MakeCompletedTask_1Param);
	SCRIPT_GLOBAL_DOCUMENTATION("creates and returns an already completed task holding a result value constructed from given args");
});

// === FTaskCommon / FTask / FTaskEvent =======================================
template<typename TaskHandle>
static void Bind_FTaskCommon_Common(FAngelscriptBinds& ThisBind)
{
	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(TaskHandle, IsValid));
	SCRIPT_BIND_DOCUMENTATION("Returns true if the task handle is valid");

	ThisBind.Method("bool IsCompleted() const", METHOD_TRIVIAL(TaskHandle, IsCompleted));
	SCRIPT_BIND_DOCUMENTATION("Returns true if the task execution is completed");

	ThisBind.Method("bool IsAwaitable() const", METHOD_TRIVIAL(TaskHandle, IsAwaitable));
	SCRIPT_BIND_DOCUMENTATION("return IsValid() && Pimpl->IsAwaitable();\n"
		"returns true if it's valid to wait for the task completion.\n"
		"it's not valid to wait for a task e.g. from inside task's execution, as this would deadlock");

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 task handles do not expose priority accessors [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("ETaskPriority GetPriority() const", METHOD_TRIVIAL(TaskHandle, GetPriority));
	ThisBind.Method("EExtendedTaskPriority GetExtendedPriority() const", METHOD_TRIVIAL(TaskHandle, GetExtendedPriority));
#endif
// SOLOAS-COMPAT-END

	ThisBind.Method("bool Wait() const", [](const TaskHandle& This)
	{
		return This.Wait();
	});
	SCRIPT_BIND_DOCUMENTATION("Waits for task completion without timeout");

	ThisBind.Method("bool Wait(FTimespan Timeout) const", [](const TaskHandle& This, FTimespan Timeout)
	{
		return This.Wait(Timeout);
	});
	SCRIPT_BIND_DOCUMENTATION("Waits for task completion with timeout");

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 task handles do not expose retraction [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
	ThisBind.Method("bool TryRetractAndExecute()", METHOD_TRIVIAL(TaskHandle, TryRetractAndExecute));
	SCRIPT_BIND_DOCUMENTATION("Tries to finish the task on the current thread if not already started");
#endif
// SOLOAS-COMPAT-END
}

MANUAL_BIND_PLAIN_STRUCT(FTask)
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FTask(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FTask");

	ThisBind.Constructor("void f()", [](FTask* Address)
	{
		new(Address) FTask();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FTask");

	// keep-with-fix: the origin never registered a destructor for FTask, so
	// script-side FTask values silently leaked their shared task handle (and
	// with it the FSharedPtrAny result owner). The Foundation live-owner gate
	// at module shutdown catches this; register the destructor the handle
	// semantics require.
	ThisBind.Destructor("void f()", [](FTask* This)
	{
		This->~FTask();
	});

	ThisBind.Method("FTaskCommon ToFTaskCommon() const", [](FTask& Task) -> FTaskCommon
	{
		return Task;
	});
	ThisBind.Method("FTaskCommon opImplConv() const", [](FTask& Task) -> FTaskCommon
	{
		return Task;
	});
	ThisBind.Method("bool opEquals(const FTask& Other) const", [](const FTask& A, const FTask& B)
	{
		return A == B;
	});
	ThisBind.Method("bool opNotEquals(const FTask& Other) const", [](const FTask& A, const FTask& B)
	{
		return A != B;
	});

	Bind_FTaskCommon_Common<FTask>(ThisBind);

	ThisBind.Method("FSharedPtrAny& GetResult()", [](FTask& This) -> FSharedPtrAny&
	{
		return This.GetResult();
	});
});

struct FManualAngelscriptType_FTaskEvent : TManualCppType_WithoutConstruct_WithoutCopy<FTaskEvent>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT("FTaskEvent"); }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage);
		OutCppForm.CppHeader = TEXT("#include \"Tasks/Bind_TaskSystem.h\"");
		return true;
	}
};
AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTaskEvent_Declaration(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bPOD = false;
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<FTaskEvent>("FTaskEvent", Flags);
	FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_FTaskEvent());
	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT(""));
});
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FTaskEvent(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FTaskEvent");

	ThisBind.Constructor("void f(const FString& DebugName)", [](FTaskEvent* This, const FString& DebugName)
	{
		new(This) FTaskEvent(*DebugName);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	// StaticJIT must call the binding: native construction needs *DebugName, not FString.

	// keep-with-fix: same missing-destructor leak as FTask; FTaskEvent owns a
	// shared event state that must be released when the script value dies.
	ThisBind.Destructor("void f()", [](FTaskEvent* This)
	{
		// UObject teardown can precede a timer or other producer that owns the signal.
		if (IsGarbageCollecting() && This->IsValid() && !This->IsCompleted())
		{
			This->Trigger();
		}
		This->~FTaskEvent();
	});

	ThisBind.Method("FTaskCommon ToFTaskCommon() const", [](FTaskEvent& This) -> FTaskCommon
	{
		return This;
	});
	ThisBind.Method("FTaskCommon opImplConv() const", [](FTaskEvent& This) -> FTaskCommon
	{
		return This;
	});
	ThisBind.Method("bool opEquals(const FTaskEvent& Other) const", [](const FTaskEvent& A, const FTaskEvent& B)
	{
		return A == B;
	});
	ThisBind.Method("bool opNotEquals(const FTaskEvent& Other) const", [](const FTaskEvent& A, const FTaskEvent& B)
	{
		return A != B;
	});
	ThisBind.Method("void AddPrerequisites(const TArray<FTaskCommon>& Prerequisites)", [](FTaskEvent& This, const TArray<FTaskCommon>& Prerequisites)
	{
		This.AddPrerequisites(Prerequisites);
	});
	SCRIPT_BIND_DOCUMENTATION("all prerequisites must be added before triggering the event");

	ThisBind.Method("void Trigger()", [](FTaskEvent& This)
	{
		This.Trigger();
	});
	SCRIPT_BIND_DOCUMENTATION("event can be triggered multiple times");

	Bind_FTaskCommon_Common<FTaskEvent>(ThisBind);
});

struct FManualAngelscriptType_FTaskCommon : TManualCppType<FTaskCommon>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT("FTaskCommon"); }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage);
		OutCppForm.CppHeader = TEXT("#include \"Tasks/Bind_TaskSystem.h\"");
		return true;
	}
};
AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTaskCommon_Declaration(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bPOD = false;
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<FTaskCommon>("FTaskCommon", Flags);
	FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_FTaskCommon());
	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT(""));
});
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FTaskCommon(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FTaskCommon");

	ThisBind.Constructor("void f()", [](FTaskCommon* Address)
	{
		new(Address) FTaskCommon();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FTaskCommon");

	// keep-with-fix: same missing-destructor leak as FTask.
	ThisBind.Destructor("void f()", [](FTaskCommon* This)
	{
		This->~FTaskCommon();
	});

	ThisBind.Method("FTaskCommon& opAssign(const FTask& Other)", [](FTaskCommon& This, const FTask& Other) -> FTaskCommon&
	{
		This = Other;
		return This;
	});
	ThisBind.Method("FTaskCommon& opAssign(const FTaskEvent& Other)", [](FTaskCommon& This, const FTaskEvent& Other) -> FTaskCommon&
	{
		This = Other;
		return This;
	});
	ThisBind.Method("bool opEquals(const FTaskCommon& Other) const", [](const FTaskCommon& A, const FTaskCommon& B)
	{
		return A == B;
	});
	ThisBind.Method("bool opNotEquals(const FTaskCommon& Other) const", [](const FTaskCommon& A, const FTaskCommon& B)
	{
		return A != B;
	});

	Bind_FTaskCommon_Common<FTaskCommon>(ThisBind);
});

// === FTaskControlInfo =======================================================
struct FManualAngelscriptType_FTaskControlInfo : TManualCppType<FTaskControlInfo>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT("FTaskControlInfo"); }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage);
		OutCppForm.CppHeader = TEXT("#include \"Tasks/Bind_TaskSystem.h\"");
		return true;
	}
};
AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTaskControlInfo_Declaration(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bPOD = false;
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<FTaskControlInfo>("FTaskControlInfo", Flags);
	FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_FTaskControlInfo());
	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT("Can add PrerequisiteTasks or Events \n"
	"Other flags：\n"
	"ETaskPriority Priority = ETaskPriority::Normal;\n"
	"EExtendedTaskPriority ExtendedPriority = EExtendedTaskPriority::None;\n"
	"ETaskFlags Flags = ETaskFlags::None;"));
});
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FTaskControlInfo(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FTaskControlInfo");

	ThisBind.Constructor("void f()", [](FTaskControlInfo* Address)
	{
		new(Address) FTaskControlInfo();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FTaskControlInfo");

	// keep-with-fix: PrerequisiteTasks is a TArray of shared handles; the value
	// needs a real destructor or every script-side copy leaks its array.
	ThisBind.Destructor("void f()", [](FTaskControlInfo* This)
	{
		This->~FTaskControlInfo();
	});

	ThisBind.Property("TArray<FTaskCommon> PrerequisiteTasks", &FTaskControlInfo::PrerequisiteTasks);
	ThisBind.Property("ETaskPriority Priority", &FTaskControlInfo::Priority);
	ThisBind.Property("EExtendedTaskPriority ExtendedPriority", &FTaskControlInfo::ExtendedPriority);
	ThisBind.Property("ETaskFlags Flags", &FTaskControlInfo::Flags);
});

// === Enums ==================================================================
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_ETaskPriority(static_cast<int32>(FAngelscriptBinds::EOrder::Early), []
{
	auto TaskPriority_ = FAngelscriptBinds::Enum("ETaskPriority");
	TaskPriority_["High"] = (int8)UE::Tasks::ETaskPriority::High;
	TaskPriority_["Normal"] = (int8)UE::Tasks::ETaskPriority::Normal;
	TaskPriority_["Default"] = (int8)UE::Tasks::ETaskPriority::Default;
	TaskPriority_["ForegroundCount"] = (int8)UE::Tasks::ETaskPriority::ForegroundCount;
	TaskPriority_["BackgroundHigh"] = (int8)UE::Tasks::ETaskPriority::BackgroundHigh;
	TaskPriority_["BackgroundNormal"] = (int8)UE::Tasks::ETaskPriority::BackgroundNormal;
	TaskPriority_["BackgroundLow"] = (int8)UE::Tasks::ETaskPriority::BackgroundLow;
	TaskPriority_["Count"] = (int8)UE::Tasks::ETaskPriority::Count;
	TaskPriority_["Inherit"] = (int8)UE::Tasks::ETaskPriority::Inherit;
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_EExtendedTaskPriority(static_cast<int32>(FAngelscriptBinds::EOrder::Early), []
{
	auto ExtPri_ = FAngelscriptBinds::Enum("EExtendedTaskPriority");
	ExtPri_["None"] = (int8)UE::Tasks::EExtendedTaskPriority::None;
	ExtPri_["Inline"] = (int8)UE::Tasks::EExtendedTaskPriority::Inline;
	ExtPri_["TaskEvent"] = (int8)UE::Tasks::EExtendedTaskPriority::TaskEvent;

// SOLOAS-COMPAT-BEGIN(<5.6) Named priorities require the older task graph frontend [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || ENGINE_MINOR_VERSION >= 6 || TASKGRAPH_NEW_FRONTEND
	ExtPri_["GameThreadNormalPri"] = (int8)UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri;
	ExtPri_["GameThreadHiPri"] = (int8)UE::Tasks::EExtendedTaskPriority::GameThreadHiPri;
	ExtPri_["GameThreadNormalPriLocalQueue"] = (int8)UE::Tasks::EExtendedTaskPriority::GameThreadNormalPriLocalQueue;
	ExtPri_["GameThreadHiPriLocalQueue"] = (int8)UE::Tasks::EExtendedTaskPriority::GameThreadHiPriLocalQueue;

	ExtPri_["RenderThreadNormalPri"] = (int8)UE::Tasks::EExtendedTaskPriority::RenderThreadNormalPri;
	ExtPri_["RenderThreadHiPri"] = (int8)UE::Tasks::EExtendedTaskPriority::RenderThreadHiPri;
	ExtPri_["RenderThreadNormalPriLocalQueue"] = (int8)UE::Tasks::EExtendedTaskPriority::RenderThreadNormalPriLocalQueue;
	ExtPri_["RenderThreadHiPriLocalQueue"] = (int8)UE::Tasks::EExtendedTaskPriority::RenderThreadHiPriLocalQueue;

	ExtPri_["RHIThreadNormalPri"] = (int8)UE::Tasks::EExtendedTaskPriority::RHIThreadNormalPri;
	ExtPri_["RHIThreadHiPri"] = (int8)UE::Tasks::EExtendedTaskPriority::RHIThreadHiPri;
	ExtPri_["RHIThreadNormalPriLocalQueue"] = (int8)UE::Tasks::EExtendedTaskPriority::RHIThreadNormalPriLocalQueue;
	ExtPri_["RHIThreadHiPriLocalQueue"] = (int8)UE::Tasks::EExtendedTaskPriority::RHIThreadHiPriLocalQueue;
#endif
// SOLOAS-COMPAT-END

	ExtPri_["Count"] = (int8)UE::Tasks::EExtendedTaskPriority::Count;
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_ETaskFlags(static_cast<int32>(FAngelscriptBinds::EOrder::Early), []
{
	auto TaskFlags_ = FAngelscriptBinds::Enum("ETaskFlags");
	TaskFlags_["None"] = (int32)UE::Tasks::ETaskFlags::None;
	TaskFlags_["DoNotRunInsideBusyWait"] = (int32)UE::Tasks::ETaskFlags::DoNotRunInsideBusyWait;
});

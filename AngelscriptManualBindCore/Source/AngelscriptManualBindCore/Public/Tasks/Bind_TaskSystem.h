// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// B3: UE::Tasks task-system binding family.
//
// SDK-internal replacements versus the origin:
// - asCObjectType / plainUserData are gone; FTaskOperations hangs on the public
//   asITypeInfo::SetUserData/GetUserData surface and receives asITypeInfo* via
//   PreviousBindPassScriptObjectTypeAsFirstParam.
// - The broken Launch/Pipe lambda null-target guard is fixed.
// - FAtomic value construction uses the actual AtomicType instead of hard-coded
//   FAtomicInt.
// - MakeCompletedTask and the Launch/ParallelFor return paths build FSharedPtrAny
//   through the Foundation type operation surface rather than the origin's
//   bugged Bind_Helper memory helpers.
#pragma once

#include "CoreMinimal.h"
#include "UObject/UnrealType.h"
#include "UObject/Class.h"
#include "UObject/FieldIterator.h"

#include "AngelscriptType.h"
#include "AngelscriptManager.h"
#include "AngelscriptInclude.h"

#include "Tasks/Task.h"
#include "Tasks/Pipe.h"
// UE-AS fork 5.7 has no per-type task-event or cancellation-token headers:
// FTaskEvent and FCancellationToken both live in Tasks/Task.h.

#include "Async/ParallelFor.h"

#include "AngelscriptManualBindCoreFoundationAny.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"


#include "HAL/UnrealMemory.h"

#include "Bind_TaskSystem.generated.h"

// === FVoid: dummy result type for TTask<void> / void UFUNCTIONs =============
// BlueprintType matches the origin (FRawPtr.h); without it the struct is not
// exposed to Angelscript.
USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCORE_API FVoid
{
	GENERATED_BODY()
};

// === AngelScript-side TTask shell (memory layout == UE::Tasks::TTask<...>) ===
struct FAngelscriptTask { };

// === Cached per-template-instance metadata for TTask<T> =====================
struct FTaskOperations
{
	FAngelscriptTypeUsage Type;
	int32 TypeSize = 0;
	int32 Alignment = 0;
	bool bValid = false;

	explicit FTaskOperations(const FAngelscriptTypeUsage& SubType);

	FORCEINLINE static FTaskOperations* GetTaskOperations(asITypeInfo* Meta)
	{
		return reinterpret_cast<FTaskOperations*>(Meta->GetUserData());
	}

	FString GetSubTypeName() const
	{
		return Type.GetFriendlyTypeName();
	}

	bool IsVoid() const;
	bool IsSubTypeSuitable() const;

	static FTaskOperations* ValidateOperations(asITypeInfo* TemplateType, asCString* ErrorMessage);
};

// === Type aliases shared by all B3 implementation files =====================
using FTask_ForBind = UE::Tasks::TTask<FSharedPtrAny>;
using FTask = FTask_ForBind;
using FTaskEvent = UE::Tasks::FTaskEvent;
using FTaskCommon = UE::Tasks::Private::FTaskHandle;
using FPipe = UE::Tasks::FPipe;
using FCancellationToken = UE::Tasks::FCancellationToken;

struct FTaskControlInfo
{
	FTaskControlInfo() = default;

	TArray<FTaskCommon> PrerequisiteTasks{};
	UE::Tasks::ETaskPriority Priority = UE::Tasks::ETaskPriority::Normal;
	UE::Tasks::EExtendedTaskPriority ExtendedPriority = UE::Tasks::EExtendedTaskPriority::None;
	UE::Tasks::ETaskFlags Flags = UE::Tasks::ETaskFlags::None;

	const TArray<FTaskCommon>& GetPrerequisites() const
	{
		return PrerequisiteTasks;
	}
};

// Safe pipe wrapper: keeps the underlying FPipe alive until all tasks finish.
struct FPipeSafe
{
private:
	FString DebugNameCopy;
	TSharedPtr<FPipe> Pipe;

public:
	FPipeSafe() = delete;
	FPipeSafe(const FPipeSafe&) = default;
	FPipeSafe& operator=(const FPipeSafe&) = default;
	FPipeSafe(FPipeSafe&&) = delete;
	FPipeSafe& operator=(FPipeSafe&&) = delete;

	explicit FPipeSafe(const FString& Name)
		: DebugNameCopy(Name)
		, Pipe(MakeShared<FPipe>(*DebugNameCopy))
	{
	}

	~FPipeSafe()
	{
		if (!Pipe.IsValid())
		{
			return;
		}
		TSharedPtr<FPipe> PipeToKeepAlive = Pipe;
		Pipe.Reset();
		// Keep the pipe alive until its last task is done.
		UE::Tasks::Launch(TEXT("ExtendPipeAliveTask"), [PipeToKeepAlive]()
		{
			PipeToKeepAlive->WaitUntilEmpty();
		});
	}

	bool HasWork() const { return Pipe->HasWork(); }
	bool WaitUntilEmpty(FTimespan Timeout = FTimespan::MaxValue()) const { return Pipe->WaitUntilEmpty(Timeout); }
	bool IsInContext() const { return Pipe->IsInContext(); }
	FPipe& GetPipeRef() const { return *Pipe.Get(); }
};

struct FParallelForControlInfo
{
	int32 Num = 1;
	int32 MinBatchSize = 1;
	EParallelForFlags Flags = EParallelForFlags::None;
};

// === Reinterpret helpers: FAngelscriptTask storage == FTask_ForBind =========
template<class T = FTask_ForBind>
static T& GetTTask(FAngelscriptTask& Task)
{
	return *reinterpret_cast<T*>(&Task);
}

template<class T = FTask_ForBind>
static const T& GetTTask(const FAngelscriptTask& Task)
{
	return *reinterpret_cast<const T*>(&Task);
}

// === Argument capture helpers used by Launch and Pipe launch ================
struct FBoundArgument
{
	int32 TypeId = -1;
	AngelscriptAutoBind::Foundation::FTypeToken Token;
	AngelscriptAutoBind::Foundation::FTypeOperationHandle Handle;
	int32 ValueSize = 0;
	int32 ValueAlignment = 0;
	FSharedPtrAny Value;
	FAngelscriptTypeUsage NativeUsage;
	FString NativeDeclaration;
	TSharedPtr<void, ESPMode::ThreadSafe> NativeSnapshot;
	TWeakObjectPtr<UObject> ObjectValue;
	bool bIsObject = false;
};

namespace B3TaskBinds
{
	inline bool IsReloadStableNativeValue(const FAngelscriptTypeUsage& Usage)
	{
		if (!Usage.IsValid() || Usage.HasReferences())
		{
			return false;
		}
		asITypeInfo* Info = Usage.Type->GetAngelscriptTypeInfo(Usage);
		if (Info && (Info->GetModule() != nullptr || (Info->GetFlags() & asOBJ_SCRIPT_OBJECT) != 0))
		{
			return false;
		}
		for (const FAngelscriptTypeUsage& SubType : Usage.SubTypes)
		{
			if (!IsReloadStableNativeValue(SubType))
			{
				return false;
			}
		}
		return true;
	}

	inline bool RefreshBoundArgument(FBoundArgument& Arg)
	{
		using namespace AngelscriptAutoBind::Foundation;
		if (IsTypeOperationForToken(Arg.Handle, Arg.Token))
		{
			return true;
		}
		if (!Arg.NativeSnapshot.IsValid())
		{
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeByDeclaration(Arg.NativeDeclaration, Snapshot))
		{
			return false;
		}
		const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Snapshot.Token.TypeId);
		if (!IsReloadStableNativeValue(Usage) || !Usage.EqualsUnqualified(Arg.NativeUsage))
		{
			return false;
		}
		FTypeOperationHandle Handle;
		FTypeOperationsSnapshot Ops;
		if (!AcquireTypeOperations(Snapshot.Token, Handle, Ops)
			|| Ops.ValueSize != Arg.ValueSize || Ops.ValueAlignment != Arg.ValueAlignment)
		{
			return false;
		}
		FSharedPtrAny Value = FSharedPtrAny::MakeCopy(Snapshot.Token, Arg.NativeSnapshot.Get());
		if (!Value.IsValid() || !IsTypeOperationForToken(Handle, Snapshot.Token))
		{
			return false;
		}
		Arg.TypeId = Snapshot.Token.TypeId;
		Arg.Token = Snapshot.Token;
		Arg.Handle = Handle;
		Arg.Value = MoveTemp(Value);
		return true;
	}

	inline bool AreBoundArgumentsCurrent(const TArray<FBoundArgument>& Args)
	{
		for (const FBoundArgument& Arg : Args)
		{
			if (!Arg.bIsObject
				&& !AngelscriptAutoBind::Foundation::IsTypeOperationForToken(Arg.Handle, Arg.Token))
			{
				return false;
			}
		}
		return true;
	}

	inline FProperty* GetFunctionReturnProperty(UFunction* Function)
	{
		if (!Function)
		{
			return nullptr;
		}
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				return *It;
			}
		}
		return nullptr;
	}

	inline bool ResolveTokenForTypeId(int32 TypeId, AngelscriptAutoBind::Foundation::FTypeToken& OutToken)
	{
		AngelscriptAutoBind::Foundation::FTypeSnapshot Snapshot;
		if (!AngelscriptAutoBind::Foundation::ResolveTypeById(TypeId, Snapshot) || !Snapshot.Token.IsValid())
		{
			return false;
		}
		OutToken = Snapshot.Token;
		return true;
	}
}

inline bool TryCaptureArgument(FBoundArgument& OutArg, void* ValuePtr, int32 InTypeId)
{
	if (!ValuePtr || InTypeId < 0)
	{
		return false;
	}

	AngelscriptAutoBind::Foundation::FTypeSnapshot Snapshot;
	if (!AngelscriptAutoBind::Foundation::ResolveTypeById(InTypeId, Snapshot) || !Snapshot.Token.IsValid())
	{
		return false;
	}

	OutArg.TypeId = InTypeId;
	OutArg.Token = Snapshot.Token;

	UClass* Class = nullptr;
	if (AngelscriptAutoBind::Foundation::TryGetUClass(Snapshot.Token, Class) && Class != nullptr)
	{
		OutArg.bIsObject = true;
		OutArg.ObjectValue = *static_cast<UObject**>(ValuePtr);
		return true;
	}

	AngelscriptAutoBind::Foundation::FTypeOperationHandle Handle;
	AngelscriptAutoBind::Foundation::FTypeOperationsSnapshot Ops;
	if (!AngelscriptAutoBind::Foundation::AcquireTypeOperations(Snapshot.Token, Handle, Ops))
	{
		return false;
	}
	OutArg.Handle = Handle;
	OutArg.ValueSize = Ops.ValueSize;
	OutArg.ValueAlignment = Ops.ValueAlignment;
	OutArg.Value = FSharedPtrAny::MakeCopy(Snapshot.Token, ValuePtr);
	const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(InTypeId);
	if (B3TaskBinds::IsReloadStableNativeValue(Usage))
	{
		// The owner captures its destructor strategy across epochs. Rehydration
		// still requires equivalent native type identity and a fresh operation lease.
		OutArg.NativeSnapshot = AngelscriptAutoBind::Foundation::MakeSharedCopy(Handle, ValuePtr);
		OutArg.NativeUsage = Usage;
		OutArg.NativeDeclaration = Usage.GetAngelscriptDeclaration();
	}
	return OutArg.Value.IsValid();
}

inline void CaptureArgs(TArray<FBoundArgument>& OutArgs) {}

template<typename TKey, typename TValue, typename... TRest>
inline void CaptureArgs(TArray<FBoundArgument>& OutArgs, TKey ValuePtr, TValue TypeIdValue, TRest... Rest)
{
	static_assert(std::is_pointer_v<TKey>, "Argument value must be a pointer");
	static_assert(std::is_convertible_v<TValue, int32>, "Argument type id must be convertible to int32");

	FBoundArgument Arg;
	if (TryCaptureArgument(Arg, static_cast<void*>(ValuePtr), static_cast<int32>(TypeIdValue)))
	{
		OutArgs.Add(Arg);
	}

	if constexpr (sizeof...(Rest) > 0)
	{
		CaptureArgs(OutArgs, Rest...);
	}
}

// === Launch / pipe launch core (declarations; definitions in Core/Pipes cpp) =
template<typename... TArgs>
FTask_ForBind LaunchGenericTask(
	const FString& DebugName,
	const FTaskControlInfo& ControlInfo,
	UObject* InTarget,
	FName Func,
	TArgs&&... Args);

template<typename... TArgs>
FTask_ForBind PipeLaunchGenericTask(
	FPipe& Pipe,
	const FString& DebugName,
	const FTaskControlInfo& ControlInfo,
	UObject* InTarget,
	FName Func,
	TArgs&&... Args);

namespace AngelscriptAutoBind::Manual
{
ANGELSCRIPTMANUALBINDCORE_API int32 GetTypeIdByName(const FString& InName);
ANGELSCRIPTMANUALBINDCORE_API int GetTypeIdFromProperty(const FProperty& Property);
ANGELSCRIPTMANUALBINDCORE_API TArray<FProperty*> GetUFunctionParamProperties(const UFunction* Function);
ANGELSCRIPTMANUALBINDCORE_API bool InvokeFunction_VerifyArgs(UObject* TargetObject,
                                                   const FName FunctionName,
                                                   void* ReturnParam, int ReturnTypeId,
                                                   bool bWithReturn,
                                                   const TArray<void*>& ArgValues,
                                                   const TArray<int>& ArgTypeIds);
ANGELSCRIPTMANUALBINDCORE_API bool InvokeFunctionDynamic(UObject* TargetObject, UFunction* Function,
                                               void* ReturnParam, bool bWithReturn,
                                               const TArray<void*>& ArgValues);
ANGELSCRIPTMANUALBINDCORE_API bool AreTwoTypesEquivalent(const FAngelscriptTypeUsage& Usage,
                                               const FAngelscriptTypeUsage& Other,
                                               bool bCheckIsReference = false, bool bCheckIsConst = false);
}

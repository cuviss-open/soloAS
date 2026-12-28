// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// B3 pipes: FPipe, FPipeSafe and their Launch overloads.
#include "Bind_TaskSystem.h"

#include "Shared/ManualBindHelpers.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"

using namespace AngelscriptAutoBind::Foundation;

// === Local plain-struct helper for FPipeSafe ================================
// FPipeSafe is copyable but has no default constructor.
template<typename NativeType>
struct TManualCppType_WithoutDefaultConstruct_WithCopy : public FAngelscriptType
{
	bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		*(NativeType*)DestinationPtr = *(NativeType*)SourcePtr;
	}

	bool CanCompare(const FAngelscriptTypeUsage& Usage) const override
	{
		return TModels<CEqualityComparable, NativeType>::Value;
	}
	bool IsValueEqual(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		if constexpr (TModels<CEqualityComparable, NativeType>::Value)
		{
			return *(NativeType*)DestinationPtr == *(NativeType*)SourcePtr;
		}
		return false;
	}

	bool CanConstruct(const FAngelscriptTypeUsage& Usage) const override { return false; }
	bool NeedConstruct(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override {}

	bool CanDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void DestructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		((NativeType*)DestinationPtr)->~NativeType();
	}

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override { return sizeof(NativeType); }
	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const override { return alignof(NativeType); }

	bool CanHashValue(const FAngelscriptTypeUsage& Usage) const override
	{
		return TModels<CGetTypeHashable, NativeType>::Value;
	}
	uint32 GetHash(const FAngelscriptTypeUsage& Usage, const void* Address) const override
	{
		if constexpr (TModels<CGetTypeHashable, NativeType>::Value)
		{
			return GetTypeHash(*(NativeType*)Address);
		}
		return 0;
	}
};

#define B3_DECLARE_PLAIN_TYPE(TypeToBind, TypeTemplate) \
	struct FManualAngelscriptType_##TypeToBind : TypeTemplate<TypeToBind> \
	{ \
		virtual FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT(#TypeToBind); } \
		virtual bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override \
		{ \
			OutCppForm.CppType = GetAngelscriptTypeName(Usage); \
			return true; \
		} \
	};

#define B3_BIND_PLAIN_STRUCT_NO_DEFAULT_CONSTRUCT_WITH_COPY(TypeToBind, Documentation) \
	B3_DECLARE_PLAIN_TYPE(TypeToBind, TManualCppType_WithoutDefaultConstruct_WithCopy) \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind##_Declaration(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, [] \
	{ \
		FBindFlags Flags; \
		Flags.bPOD = false; \
		FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<TypeToBind>(#TypeToBind, Flags); \
		FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_##TypeToBind()); \
		FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT(Documentation)); \
	});

// === FPipe ==================================================================
MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FPipe)
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FPipe_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FPipe");

	ThisBind.Constructor("void f(const FString& DebugName)", [](FPipe* This, const FString& DebugName)
	{
		new(This) FPipe(*DebugName);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FPipe");

	ThisBind.Destructor("void f()", [](FPipe* This)
	{
		This->~FPipe();
	});

	ThisBind.Method("bool HasWork() const", METHODPR_TRIVIAL(bool, FPipe, HasWork, () const));
	ThisBind.Method("bool WaitUntilEmpty(FTimespan Timeout = FTimespan::MaxValue())", METHODPR_TRIVIAL(bool, FPipe, WaitUntilEmpty, (FTimespan)));
	ThisBind.Method("bool IsInContext() const", METHODPR_TRIVIAL(bool, FPipe, IsInContext, () const));
});

// === FPipeSafe ==============================================================
B3_BIND_PLAIN_STRUCT_NO_DEFAULT_CONSTRUCT_WITH_COPY(FPipeSafe,
	"FPipe safe version, has same api as FPipe\n"
	"A pipe must be alive until its last task is completed. Otherwise, maybe crash!\n"
	"We don't need to care above issue when use this safe version.\n"
	"Can add PrerequisiteTasks or Events \n"
	"Other flags：\n"
	"ETaskPriority Priority = ETaskPriority::Normal;\n"
	"EExtendedTaskPriority ExtendedPriority = EExtendedTaskPriority::None;\n"
	"ETaskFlags Flags = ETaskFlags::None;")

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FPipeSafe_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FPipeSafe");

	ThisBind.Constructor("void f(const FString& DebugName)", [](FPipeSafe* This, const FString& DebugName)
	{
		new(This) FPipeSafe(*DebugName);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FPipeSafe");

	ThisBind.Destructor("void f()", [](FPipeSafe* This)
	{
		This->~FPipeSafe();
	});

	ThisBind.Constructor("void f(const FPipeSafe& Other)", [](FPipeSafe* This, const FPipeSafe& Other)
	{
		new(This) FPipeSafe(Other);
	});

	ThisBind.Method("FPipeSafe& opAssign(const FPipeSafe& Other)", [](FPipeSafe& This, const FPipeSafe& Other) -> FPipeSafe&
	{
		This = Other;
		return This;
	});

	ThisBind.Method("bool HasWork() const", METHODPR_TRIVIAL(bool, FPipeSafe, HasWork, () const));
	ThisBind.Method("bool WaitUntilEmpty(FTimespan Timeout = FTimespan::MaxValue())", METHODPR_TRIVIAL(bool, FPipeSafe, WaitUntilEmpty, (FTimespan) const));
	ThisBind.Method("bool IsInContext() const", METHODPR_TRIVIAL(bool, FPipeSafe, IsInContext, () const));
});

// === PipeLaunchGenericTask definition =======================================
// No static here: the header declares this template with external linkage.
template<typename... TArgs>
FTask_ForBind PipeLaunchGenericTask(
	FPipe& Pipe,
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

	return Pipe.Launch(*DebugName,
		[Target_Weak, Func, BoundArgs = MoveTemp(BoundArgs)]() mutable -> FSharedPtrAny
		{
			FSharedPtrAny AnyResult{};

			UObject* ThisTarget = Target_Weak.Get();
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
					if (!IsTypeOperationForToken(Arg.Handle, Arg.Token))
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

// === Pipe launch shims ======================================================
static FTask_ForBind PipeLaunchGenericTask_0Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func);
}
static FTask_ForBind PipeLaunchGenericTask_1Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func, A1, T1);
}
static FTask_ForBind PipeLaunchGenericTask_2Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2);
}
static FTask_ForBind PipeLaunchGenericTask_3Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3);
}
static FTask_ForBind PipeLaunchGenericTask_4Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4);
}
static FTask_ForBind PipeLaunchGenericTask_5Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5);
}
static FTask_ForBind PipeLaunchGenericTask_6Param(FPipe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5, void* A6, int32 T6)
{
	return PipeLaunchGenericTask(Pipe, DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5, A6, T6);
}

static FTask_ForBind PipeLaunchGenericTask_0ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func)
{
	return PipeLaunchGenericTask_0Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func);
}
static FTask_ForBind PipeLaunchGenericTask_1ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1)
{
	return PipeLaunchGenericTask_1Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func, A1, T1);
}
static FTask_ForBind PipeLaunchGenericTask_2ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2)
{
	return PipeLaunchGenericTask_2Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2);
}
static FTask_ForBind PipeLaunchGenericTask_3ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3)
{
	return PipeLaunchGenericTask_3Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3);
}
static FTask_ForBind PipeLaunchGenericTask_4ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4)
{
	return PipeLaunchGenericTask_4Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4);
}
static FTask_ForBind PipeLaunchGenericTask_5ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5)
{
	return PipeLaunchGenericTask_5Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5);
}
static FTask_ForBind PipeLaunchGenericTask_6ParamSafe(FPipeSafe& Pipe, const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject* InTarget, FName Func, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5, void* A6, int32 T6)
{
	return PipeLaunchGenericTask_6Param(Pipe.GetPipeRef(), DebugName, ControlInfo, InTarget, Func, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5, A6, T6);
}

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FPipe_Launch(static_cast<int32>(FAngelscriptBinds::EOrder::Late), []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FPipe");

	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc)",
		&PipeLaunchGenericTask_0Param);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1)",
		&PipeLaunchGenericTask_1Param);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2)",
		&PipeLaunchGenericTask_2Param);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3)",
		&PipeLaunchGenericTask_3Param);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4)",
		&PipeLaunchGenericTask_4Param);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5)",
		&PipeLaunchGenericTask_5Param);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5, ?&out A6)",
		&PipeLaunchGenericTask_6Param);
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FPipeSafe_Launch(static_cast<int32>(FAngelscriptBinds::EOrder::Late), []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FPipeSafe");

	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc)",
		&PipeLaunchGenericTask_0ParamSafe);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1)",
		&PipeLaunchGenericTask_1ParamSafe);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2)",
		&PipeLaunchGenericTask_2ParamSafe);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3)",
		&PipeLaunchGenericTask_3ParamSafe);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4)",
		&PipeLaunchGenericTask_4ParamSafe);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5)",
		&PipeLaunchGenericTask_5ParamSafe);
	ThisBind.Method(
		"FTask Launch(const FString& DebugName, const FTaskControlInfo& ControlInfo, UObject TargetObj, const FName TargetFunc, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5, ?&out A6)",
		&PipeLaunchGenericTask_6ParamSafe);
});

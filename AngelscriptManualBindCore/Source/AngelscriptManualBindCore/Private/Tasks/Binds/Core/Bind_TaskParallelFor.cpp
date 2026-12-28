// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// B3 parallel: ParallelFor overloads, FParallelForControlInfo and EParallelForFlags.
#include "Bind_TaskSystem.h"

#include "Shared/ManualBindHelpers.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptExecutionQuiescence.h"

#include "Async/ParallelFor.h"
#include "UObject/StructOnScope.h"

namespace
{
struct FPreparedParallelCall
{
	TWeakObjectPtr<UObject> Target;
	TWeakObjectPtr<UFunction> Function;
	TUniquePtr<FStructOnScope> Parameters;
	FProperty* ReturnProperty = nullptr;
	AngelscriptAutoBind::Foundation::FTypeToken ReturnToken;
	TArray<TPair<FObjectPropertyBase*, TWeakObjectPtr<UObject>>> ObjectArguments;
	bool bExecuted = false;

	static TSharedPtr<FPreparedParallelCall, ESPMode::ThreadSafe> Prepare(
		UObject* InTarget,
		FName FunctionName,
		const TArray<FBoundArgument>& Args,
		bool bFirstParamIsIndex,
		int32 Index)
	{
		// Resolve reflection and copy Foundation values into this index's native parameter block before dispatch.
		if (!InTarget || FunctionName.IsNone() || !B3TaskBinds::AreBoundArgumentsCurrent(Args))
		{
			return nullptr;
		}

		UFunction* InFunction = InTarget->FindFunction(FunctionName);
		if (!InFunction)
		{
			return nullptr;
		}

		const TArray<FProperty*> Properties = AngelscriptAutoBind::Manual::GetUFunctionParamProperties(InFunction);
		int32 InputIndex = 0;
		for (FProperty* Property : Properties)
		{
			if (Property->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				continue;
			}

			int32 TypeId = -1;
			if (bFirstParamIsIndex && InputIndex == 0)
			{
				TypeId = AngelscriptAutoBind::Manual::GetTypeIdByName(TEXT("int"));
			}
			else
			{
				const int32 ArgumentIndex = InputIndex - int32(bFirstParamIsIndex);
				if (!Args.IsValidIndex(ArgumentIndex))
				{
					return nullptr;
				}
				TypeId = Args[ArgumentIndex].TypeId;
			}

			const FAngelscriptTypeUsage PropertyUsage = FAngelscriptTypeUsage::FromProperty(Property);
			const FAngelscriptTypeUsage ArgumentUsage = FAngelscriptTypeUsage::FromTypeId(TypeId);
			if (!PropertyUsage.IsValid() || !ArgumentUsage.IsValid()
				|| !AngelscriptAutoBind::Manual::AreTwoTypesEquivalent(PropertyUsage, ArgumentUsage))
			{
				return nullptr;
			}
			++InputIndex;
		}
		if (InputIndex != Args.Num() + int32(bFirstParamIsIndex))
		{
			return nullptr;
		}

		auto Call = MakeShared<FPreparedParallelCall, ESPMode::ThreadSafe>();
		Call->Target = InTarget;
		Call->Function = InFunction;
		Call->Parameters = MakeUnique<FStructOnScope>(InFunction);
		Call->ReturnProperty = B3TaskBinds::GetFunctionReturnProperty(InFunction);
		if (Call->ReturnProperty)
		{
			const int32 ReturnTypeId = AngelscriptAutoBind::Manual::GetTypeIdFromProperty(*Call->ReturnProperty);
			if (!B3TaskBinds::ResolveTokenForTypeId(ReturnTypeId, Call->ReturnToken))
			{
				return nullptr;
			}
		}

		InputIndex = 0;
		for (FProperty* Property : Properties)
		{
			if (Property->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				continue;
			}

			void* Destination = Property->ContainerPtrToValuePtr<void>(Call->Parameters->GetStructMemory());
			if (bFirstParamIsIndex && InputIndex == 0)
			{
				FIntProperty* IndexProperty = CastField<FIntProperty>(Property);
				if (!IndexProperty)
				{
					return nullptr;
				}
				IndexProperty->SetPropertyValue(Destination, Index);
			}
			else
			{
				const FBoundArgument& Argument = Args[InputIndex - int32(bFirstParamIsIndex)];
				if (Argument.bIsObject)
				{
					FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property);
					if (!ObjectProperty || !Argument.ObjectValue.IsValid())
					{
						return nullptr;
					}
					Call->ObjectArguments.Emplace(ObjectProperty, Argument.ObjectValue);
				}
				else if (!Argument.Value.GetValue(Argument.Token, Destination))
				{
					return nullptr;
				}
			}
			++InputIndex;
		}
		return Call;
	}

	bool Execute()
	{
		// Workers use only native snapshots and ProcessEvent; Foundation values were consumed by Prepare.
		FAngelscriptExecutionReadScope ExecutionScope;
		if (IsAngelscriptExecutionShutdownStarted())
		{
			return false;
		}

		UObject* Object = Target.Get();
		UFunction* Callable = Function.Get();
		if (!Object || !Callable || !Parameters.IsValid())
		{
			return false;
		}

		for (const auto& Argument : ObjectArguments)
		{
			UObject* ArgumentObject = Argument.Value.Get();
			if (!ArgumentObject)
			{
				return false;
			}
			Argument.Key->SetObjectPropertyValue(
				Argument.Key->ContainerPtrToValuePtr<void>(Parameters->GetStructMemory()), ArgumentObject);
		}

		Object->ProcessEvent(Callable, Parameters->GetStructMemory());
		bExecuted = true;
		return true;
	}

	FSharedPtrAny CopyResultOnGameThread() const
	{
		// ParallelFor joins before this method runs, so type operations and result ownership stay on the caller thread.
		if (!bExecuted || !ReturnProperty)
		{
			return FSharedPtrAny();
		}
		const void* Source = ReturnProperty->ContainerPtrToValuePtr<void>(Parameters->GetStructMemory());
		return FSharedPtrAny::MakeCopy(ReturnToken, Source);
	}
};
}

// === ParallelFor core =======================================================
template<typename... TArgs>
static TArray<FSharedPtrAny> ParallelForGeneric(
	const FString& DebugName,
	const FParallelForControlInfo& ControlInfo,
	UObject* InTarget,
	FName Func,
	bool bFirstParamIsIndex,
	TArgs&&... Args)
{
	check(ControlInfo.Num > 0);

	TArray<FSharedPtrAny> AllResults;
	AllResults.SetNum(ControlInfo.Num);
	TArray<FBoundArgument> BoundArgs;
	CaptureArgs(BoundArgs, Args...);
	TArray<TSharedPtr<FPreparedParallelCall, ESPMode::ThreadSafe>> Calls;
	Calls.Reserve(ControlInfo.Num);
	for (int32 Index = 0; Index < ControlInfo.Num; ++Index)
	{
		auto Call = FPreparedParallelCall::Prepare(InTarget, Func, BoundArgs, bFirstParamIsIndex, Index);
		if (!Call)
		{
			return AllResults;
		}
		Calls.Add(MoveTemp(Call));
	}

	::ParallelFor(*DebugName, ControlInfo.Num, ControlInfo.MinBatchSize,
		[&Calls](int32 Index)
		{
			Calls[Index]->Execute();
		}, ControlInfo.Flags);
	for (int32 Index = 0; Index < Calls.Num(); ++Index)
	{
		AllResults[Index] = Calls[Index]->CopyResultOnGameThread();
	}
	return AllResults;
}

// === Explicit 0-6 argument shims ============================================
static TArray<FSharedPtrAny> ParallelForGeneric_0Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex);
}
static TArray<FSharedPtrAny> ParallelForGeneric_1Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex, void* A1, int32 T1)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex, A1, T1);
}
static TArray<FSharedPtrAny> ParallelForGeneric_2Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex, void* A1, int32 T1, void* A2, int32 T2)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex, A1, T1, A2, T2);
}
static TArray<FSharedPtrAny> ParallelForGeneric_3Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex, A1, T1, A2, T2, A3, T3);
}
static TArray<FSharedPtrAny> ParallelForGeneric_4Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex, A1, T1, A2, T2, A3, T3, A4, T4);
}
static TArray<FSharedPtrAny> ParallelForGeneric_5Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5);
}
static TArray<FSharedPtrAny> ParallelForGeneric_6Param(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject* InTarget, FName Func, bool bFirstParamIsIndex, void* A1, int32 T1, void* A2, int32 T2, void* A3, int32 T3, void* A4, int32 T4, void* A5, int32 T5, void* A6, int32 T6)
{
	return ParallelForGeneric(DebugName, ControlInfo, InTarget, Func, bFirstParamIsIndex, A1, T1, A2, T2, A3, T3, A4, T4, A5, T5, A6, T6);
}

// === Global ParallelFor registration ========================================
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_ParallelFor_GlobalFunction(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex)",
		&ParallelForGeneric_0Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")

	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex, ?&out A1)",
		&ParallelForGeneric_1Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")

	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex, ?&out A1, ?&out A2)",
		&ParallelForGeneric_2Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")

	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex, ?&out A1, ?&out A2, ?&out A3)",
		&ParallelForGeneric_3Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")

	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex, ?&out A1, ?&out A2, ?&out A3, ?&out A4)",
		&ParallelForGeneric_4Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")

	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5)",
		&ParallelForGeneric_5Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")

	FAngelscriptBinds::BindGlobalFunction(
		"TArray<FSharedPtrAny> ParallelFor(const FString& DebugName, const FParallelForControlInfo& ControlInfo, UObject InTarget, FName Func, bool bFirstParamIsIndex, ?&out A1, ?&out A2, ?&out A3, ?&out A4, ?&out A5, ?&out A6)",
		&ParallelForGeneric_6Param);
	SCRIPT_GLOBAL_DOCUMENTATION("bFirstParamIsIndex if true, will copy Index to function automatically")
});

// === FParallelForControlInfo ================================================
struct FManualAngelscriptType_FParallelForControlInfo : TManualCppType<FParallelForControlInfo>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT("FParallelForControlInfo"); }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage);
		OutCppForm.CppHeader = TEXT("#include \"Tasks/Bind_TaskSystem.h\"");
		return true;
	}
};
AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FParallelForControlInfo_Declaration(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bPOD = false;
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<FParallelForControlInfo>("FParallelForControlInfo", Flags);
	FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_FParallelForControlInfo());
	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT("Num ; number of calls of Body; Body(0), Body(1)....Body(Num - 1)\n"
	"MinBatchSize ; Minimum Size of a Batch (will only launch DivUp(Num, MinBatchSize) Workers\n"
	"Flags ; Used to customize the behavior of the ParallelFor if needed."));
});
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FParallelForControlInfo(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FParallelForControlInfo");

	ThisBind.Constructor("void f()", [](FParallelForControlInfo* Address)
	{
		new(Address) FParallelForControlInfo();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FParallelForControlInfo");

	ThisBind.Property("int32 Num", &FParallelForControlInfo::Num);
	ThisBind.Property("int32 MinBatchSize", &FParallelForControlInfo::MinBatchSize);
	ThisBind.Property("EParallelForFlags Flags", &FParallelForControlInfo::Flags);
});

// === EParallelForFlags ======================================================
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_EParallelForFlags(static_cast<int32>(FAngelscriptBinds::EOrder::Early), []
{
	auto Flags = FAngelscriptBinds::Enum("EParallelForFlags");
	Flags["None"] = (int32)EParallelForFlags::None;
	Flags["ForceSingleThread"] = (int32)EParallelForFlags::ForceSingleThread;
	Flags["Unbalanced"] = (int32)EParallelForFlags::Unbalanced;
	Flags["PumpRenderingThread"] = (int32)EParallelForFlags::PumpRenderingThread;
	Flags["BackgroundPriority"] = (int32)EParallelForFlags::BackgroundPriority;
});

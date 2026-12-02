// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationInvocation.h"

#include "AngelscriptManualBindCoreFoundationSDK.h"
#include "AngelscriptManager.h"
#include "UObject/Object.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundationInvocation, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		FScriptInvocationResult NotExecuted()
		{
			return FScriptInvocationResult{};
		}

		bool IsUsableObject(const UObject* Object)
		{
			if (!IsValid(Object) || Object->IsUnreachable()
				|| Object->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
			{
				return false;
			}

			// Keep this Foundation-only seam independent of Engine's UWorld headers;
			// UWorld is a UObject and this pointer is borrowed for this check only.
			const UObject* World = reinterpret_cast<const UObject*>(Object->GetWorld());
			return IsValid(World) && !World->IsUnreachable()
				&& !World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed);
		}
	}

	bool ValidateScriptReferenceArguments(void* BorrowedFunction, const TArray<FScriptReferenceArgument>& Arguments)
	{
		if (!IsInGameThread() || BorrowedFunction == nullptr) return false;
		asIScriptFunction* Function = static_cast<asIScriptFunction*>(BorrowedFunction);
		if (Function->GetParamCount() != uint32(Arguments.Num())) return false;
		for (int32 I = 0; I < Arguments.Num(); ++I)
		{
			const auto& Argument = Arguments[I];
			if (Argument.Address == nullptr) return false;
			const bool bReference = IsReferenceDeclaration(Argument.Declaration);
			const bool bInput = bReference && Argument.Declaration.StartsWith(TEXT("const "));
			FString Type = Argument.Declaration;
			if (bReference)
			{
				if (bInput) Type.RightChopInline(6);
				Type.LeftChopInline(bInput ? 3 : 4);
			}
			else if (Argument.Declaration != TEXT("float") && Argument.Declaration != TEXT("bool"))
			{
				return false;
			}
			asIScriptEngine* Engine = Function->GetEngine();
			if (Engine == nullptr) return false;
			int ExpectedType = INDEX_NONE;
			if (!bReference && Argument.Declaration == TEXT("float"))
			{
				ExpectedType = Engine->GetEngineProperty(asEP_FLOAT_IS_FLOAT64) != 0
					? asTYPEID_FLOAT64 : asTYPEID_FLOAT32;
			}
			else if (!bReference && Argument.Declaration == TEXT("bool"))
			{
				ExpectedType = asTYPEID_BOOL;
			}
			else
			{
				FTCHARToUTF8 TypeUtf8(*Type);
				ExpectedType = Engine->GetTypeIdByDecl(TypeUtf8.Get());
			}
			int ActualType = -1;
			asDWORD Flags = asTM_NONE;
			const int ParamStatus = Function->GetParam(I, &ActualType, &Flags);
			if (ExpectedType < 0 || ParamStatus < 0 || ActualType != ExpectedType) return false;
			if (!bReference)
			{
				if ((Flags & ~static_cast<asDWORD>(asTM_CONST)) != asTM_NONE) return false;
				continue;
			}
			asITypeInfo* Info = Engine->GetTypeInfoById(ActualType);
			const bool bValueReference = Info != nullptr && (Info->GetFlags() & asOBJ_VALUE) != 0;
			const bool bConstArrayInput = Info != nullptr
				&& Argument.Declaration.StartsWith(TEXT("const TArray<"))
				&& Argument.Declaration.EndsWith(TEXT(">&in"));
			if (!bValueReference && !bConstArrayInput) return false;
			if ((Flags & asTM_INOUTREF) != (bInput ? asTM_INREF : asTM_OUTREF)
				|| (bInput && (Flags & asTM_CONST) == 0)) return false;
		}
		return true;
	}

	bool ValidateScriptReturn(void* BorrowedFunction, const FScriptReturnStorage& Return)
	{
		if (!IsInGameThread() || BorrowedFunction == nullptr) return false;
		auto* Function = static_cast<asIScriptFunction*>(BorrowedFunction);
		FTCHARToUTF8 Declaration(*Return.Declaration);
		const int Expected = Function->GetEngine()->GetTypeIdByDecl(Declaration.Get());
		asDWORD Flags = asTM_NONE;
		const int Actual = Function->GetReturnTypeId(&Flags);
		if (Expected < 0 || Actual != Expected || Flags != asTM_NONE) return false;
		if (Return.Kind == EScriptReturnKind::None) return Return.Declaration == TEXT("void");
		if (!Return.Destination || !Return.Copy) return false;
		if (Return.Kind == EScriptReturnKind::Bool)
			return Return.Declaration == TEXT("bool") && Return.Size == sizeof(bool);
		if (Return.Kind == EScriptReturnKind::Int32)
			return Return.Declaration == TEXT("int32") && Return.Size == sizeof(int32);
		auto* Type = Function->GetEngine()->GetTypeInfoById(Actual);
		if (Type == nullptr) return false;
		if (Return.Kind == EScriptReturnKind::Value)
			return (Type->GetFlags() & asOBJ_VALUE) != 0 && uint32(Type->GetSize()) == Return.Size;
		if (Return.Kind == EScriptReturnKind::Object)
			return (Type->GetFlags() & asOBJ_REF) != 0 && (Type->GetFlags() & asOBJ_SCRIPT_OBJECT) == 0
				&& Return.Size == sizeof(UObject*);
		return false;
	}

	FScriptInvocationResult InvokeScriptFunction(
		const FScriptInvocationRequest& Request)
	{
		if (!IsInGameThread() || Request.Object == nullptr || Request.Function == nullptr)
		{
			return NotExecuted();
		}

		UObject* Object = static_cast<UObject*>(Request.Object);
		if (!IsUsableObject(Object)
			|| !FAngelscriptManager::IsInitialized()
			|| FAngelscriptManager::bIsHotReloading
			|| !FAngelscriptManager::bIsInitialCompileFinished
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			return NotExecuted();
		}

		asIScriptFunction* Function = static_cast<asIScriptFunction*>(Request.Function);
		if (!ValidateScriptReferenceArguments(Function, Request.Arguments)) return NotExecuted();
		// Preserve the audited enum/DWord path; generated returns use the declared ABI.
		if (Request.Return.Kind != EScriptReturnKind::None && Request.RequestedReturn != Request.Return.Kind) return NotExecuted();
		if ((Request.RequestedReturn != EScriptReturnKind::DWord || Request.Return.Kind != EScriptReturnKind::None)
			&& !ValidateScriptReturn(Function, Request.Return)) return NotExecuted();
		FAngelscriptGameThreadContext Context(Object);
		AS_NAMESPACE_QUALIFIER asCContext* RawContext = Context;
		if (RawContext == nullptr)
		{
			return NotExecuted();
		}

		asIScriptContext* PublicContext = RawContext;
		Context.PrepareExternal(Function);
		if (PublicContext->GetState() != asEXECUTION_PREPARED)
		{
			return FScriptInvocationResult{
				EScriptInvocationStatus::Failed,
				EScriptReturnKind::None,
				0};
		}

		if (PublicContext->SetObject(Object) < 0)
		{
			return FScriptInvocationResult{
				EScriptInvocationStatus::Failed,
				EScriptReturnKind::None,
				0};
		}

		for (int32 I = 0; I < Request.Arguments.Num(); ++I)
		{
			const FScriptReferenceArgument& Argument = Request.Arguments[I];
			int32 SetArgumentResult = asERROR;
			if (IsReferenceDeclaration(Argument.Declaration))
			{
				SetArgumentResult = PublicContext->SetArgAddress(I, Argument.Address);
			}
			else if (Argument.Declaration == TEXT("float"))
			{
				asIScriptEngine* Engine = Function->GetEngine();
				if (Engine == nullptr)
					return FScriptInvocationResult{EScriptInvocationStatus::Failed, EScriptReturnKind::None, 0};
				const float Value = *static_cast<const float*>(Argument.Address);
				SetArgumentResult = Engine->GetEngineProperty(asEP_FLOAT_IS_FLOAT64) != 0
					? PublicContext->SetArgDouble(I, static_cast<double>(Value))
					: PublicContext->SetArgFloat(I, Value);
			}
			else if (Argument.Declaration == TEXT("bool"))
			{
				SetArgumentResult = PublicContext->SetArgByte(I, *static_cast<const bool*>(Argument.Address) ? 1 : 0);
			}
			if (SetArgumentResult < 0)
				return FScriptInvocationResult{EScriptInvocationStatus::Failed, EScriptReturnKind::None, 0};
		}
		Context.ExecuteExternal();
		if (PublicContext->GetState() != asEXECUTION_FINISHED)
		{
			return FScriptInvocationResult{
				EScriptInvocationStatus::Failed,
				EScriptReturnKind::None,
				0};
		}

		FScriptInvocationResult Result;
		Result.Status = EScriptInvocationStatus::Executed;
		if (Request.RequestedReturn == EScriptReturnKind::DWord)
		{
			Result.ReturnKind = EScriptReturnKind::DWord;
			Result.ReturnValue = PublicContext->GetReturnDWord();
		}
		if (Request.Return.Kind != EScriptReturnKind::None)
		{
			const bool BoolValue = Request.Return.Kind == EScriptReturnKind::Bool
				&& PublicContext->GetReturnByte() != 0;
			const int32 Int32Value = Request.Return.Kind == EScriptReturnKind::Int32
				? static_cast<int32>(PublicContext->GetReturnDWord()) : 0;
			const void* Value = Request.Return.Kind == EScriptReturnKind::Bool
				? &BoolValue : Request.Return.Kind == EScriptReturnKind::Int32
					? &Int32Value : PublicContext->GetReturnObject();
			if (Value == nullptr && Request.Return.Kind == EScriptReturnKind::Value)
				return FScriptInvocationResult{EScriptInvocationStatus::Failed, EScriptReturnKind::None, 0};
			// Copy while the context still owns the temporary return value.
			Request.Return.Copy(Request.Return.Destination, Value);
			Result.ReturnKind = Request.Return.Kind;
		}
		return Result;
	}

	FGameplayTagContainerInvocationResult InvokeGameplayTagContainerOutFunction(
		const FGameplayTagContainerInvocationRequest& Request)
	{
		FGameplayTagContainerInvocationResult Result;
		if (!IsInGameThread() || Request.Object == nullptr || Request.Function == nullptr
			|| Request.OutTags == nullptr)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation not-executed stage=request-validation object-present=%s function-present=%s output-present=%s"),
				Request.Object != nullptr ? TEXT("true") : TEXT("false"),
				Request.Function != nullptr ? TEXT("true") : TEXT("false"),
				Request.OutTags != nullptr ? TEXT("true") : TEXT("false"));
			return Result;
		}

		UObject* Object = static_cast<UObject*>(Request.Object);
		if (!IsUsableObject(Object))
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation not-executed stage=object-validation"));
			return Result;
		}
		if (!FAngelscriptManager::IsInitialized()
			|| FAngelscriptManager::bIsHotReloading
			|| !FAngelscriptManager::bIsInitialCompileFinished
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation not-executed stage=runtime-readiness"));
			return Result;
		}

		asIScriptFunction* Function = static_cast<asIScriptFunction*>(Request.Function);
		FAngelscriptGameThreadContext Context(Object);
		AS_NAMESPACE_QUALIFIER asCContext* RawContext = Context;
		if (RawContext == nullptr)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation not-executed stage=context-create"));
			return Result;
		}

		asIScriptContext* PublicContext = RawContext;
		Context.PrepareExternal(Function);
		const int32 PrepareState = PublicContext->GetState();
		if (PrepareState != asEXECUTION_PREPARED)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation failed stage=prepare state=%d"), PrepareState);
			Result.Status = EScriptInvocationStatus::Failed;
			return Result;
		}
		const int32 SetObjectResult = PublicContext->SetObject(Object);
		if (SetObjectResult < 0)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation failed stage=set-object result=%d"), SetObjectResult);
			Result.Status = EScriptInvocationStatus::Failed;
			return Result;
		}
		const int32 SetArgAddressResult = PublicContext->SetArgAddress(0, Request.OutTags);
		if (SetArgAddressResult < 0)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation failed stage=set-arg-address index=0 result=%d"), SetArgAddressResult);
			Result.Status = EScriptInvocationStatus::Failed;
			return Result;
		}

		Context.ExecuteExternal();
		Result.Status = PublicContext->GetState() == asEXECUTION_FINISHED
			? EScriptInvocationStatus::Executed
			: EScriptInvocationStatus::Failed;
		if (Result.Status == EScriptInvocationStatus::Failed)
		{
			UE_LOG(LogAngelscriptAutoBindFoundationInvocation, Verbose,
				TEXT("GameplayTagContainer typed invocation failed stage=execute state=%d"), PublicContext->GetState());
		}
		return Result;
	}
}

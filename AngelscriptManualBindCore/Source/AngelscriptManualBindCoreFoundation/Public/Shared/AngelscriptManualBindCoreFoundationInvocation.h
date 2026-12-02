// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"


namespace AngelscriptAutoBind::Foundation
{
	/** Result of one borrowed, game-thread-only script call. */
	enum class EScriptInvocationStatus : uint8
	{
		NotExecuted,
		Executed,
		Failed,
	};

	/** Supported return ABI requested from the script function. */
	enum class EScriptReturnKind : uint8
	{
		None,
		DWord,
		Bool,
		Int32,
		Value,
		Object,
	};

	/** Borrowed arguments: value references, const TArray inputs, and float/bool values, never retained. */
	struct FScriptReferenceArgument
	{
		FString Declaration;
		void* Address = nullptr;
	};

	/** Return ABI is part of the descriptor; storage is borrowed for this call only. */
	struct FScriptReturnStorage
	{
		FString Declaration = TEXT("void");
		EScriptReturnKind Kind = EScriptReturnKind::None;
		void* Destination = nullptr;
		uint32 Size = 0;
		void (*Copy)(void*, const void*) = nullptr;
	};

	inline FString MakeSignature(const FString& Return, const TArray<FString>& Parameters)
	{
		return Return + TEXT("(") + FString::Join(Parameters, TEXT(",")) + TEXT(")");
	}

	inline FString MakeVoidSignature(const TArray<FString>& Parameters)
	{
		return TEXT("void(") + FString::Join(Parameters, TEXT(",")) + TEXT(")");
	}

	inline bool IsReferenceDeclaration(const FString& Declaration)
	{
		return (Declaration.StartsWith(TEXT("const ")) && Declaration.EndsWith(TEXT("&in")))
			|| (!Declaration.StartsWith(TEXT("const ")) && Declaration.EndsWith(TEXT("&out")));
	}

	/** Opaque borrowed invocation inputs. Neither pointer is retained. */
	struct FScriptInvocationRequest
	{
		void* Object = nullptr;
		void* Function = nullptr;
		EScriptReturnKind RequestedReturn = EScriptReturnKind::None;
		TArray<FScriptReferenceArgument> Arguments;
		FScriptReturnStorage Return;
	};

	/** Value-only invocation result. The return value is meaningful only for DWord. */
	struct FScriptInvocationResult
	{
		EScriptInvocationStatus Status = EScriptInvocationStatus::NotExecuted;
		EScriptReturnKind ReturnKind = EScriptReturnKind::None;
		uint64 ReturnValue = 0;
	};

	/** Explicit invocation path for the one supported GameplayTags out-reference. */
	struct FGameplayTagContainerInvocationRequest
	{
		void* Object = nullptr;
		void* Function = nullptr;
		void* OutTags = nullptr;
	};

	struct FGameplayTagContainerInvocationResult
	{
		EScriptInvocationStatus Status = EScriptInvocationStatus::NotExecuted;
	};

	/** Exact public-SDK value-reference ABI validation; no function pointer is retained. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ValidateScriptReferenceArguments(
		void* Function, const TArray<FScriptReferenceArgument>& Arguments);

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ValidateScriptReturn(
		void* Function, const FScriptReturnStorage& Return);

	/**
	 * Executes one externally prepared Angelscript function against a UObject.
	 * Inputs are borrowed for the duration of the call and are never retained.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FScriptInvocationResult InvokeScriptFunction(
		const FScriptInvocationRequest& Request);

	/** Executes the audited void(FGameplayTagContainer&out) call shape only. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FGameplayTagContainerInvocationResult
		InvokeGameplayTagContainerOutFunction(
			const FGameplayTagContainerInvocationRequest& Request);
}

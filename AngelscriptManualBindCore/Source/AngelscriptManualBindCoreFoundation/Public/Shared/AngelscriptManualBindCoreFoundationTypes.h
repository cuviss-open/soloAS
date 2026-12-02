// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

class FProperty;
class UClass;
class UStruct;

namespace AngelscriptAutoBind::Foundation
{
	enum class EFoundationQueryStatus : uint8
	{
		Ready,
		Invalid,
		RuntimeNotReady,
		Unknown,
		NoTypeInfo,
		NoAngelscriptType,
		NoProperty,
		StaleEpoch,
		Unsupported,
	};

	struct FRuntimeEpochToken
	{
		uint64 Epoch = 0;

		bool IsValid() const { return Epoch != 0; }
	};

	/** Compact value identity for one Runtime engine epoch; never stores an SDK pointer or string. */
	struct FTypeToken
	{
		int32 TypeId = -1;
		/** Low 32 bits of the Runtime epoch; truncation is deliberate (see GetRuntimeEpochLow). */
		uint32 Epoch = 0;

		bool IsValid() const { return Epoch != 0 && TypeId >= 0; }
		bool operator==(const FTypeToken& Other) const
		{
			return Epoch == Other.Epoch && TypeId == Other.TypeId;
		}
		bool operator!=(const FTypeToken& Other) const { return !(*this == Other); }
	};
	static_assert(sizeof(FTypeToken) == 8, "FTypeToken must stay an integer pair");

	/** Value-only view of the Runtime type system, safe to pass across module boundaries. */
	struct FTypeSnapshot
	{
		EFoundationQueryStatus Status = EFoundationQueryStatus::Invalid;
		FTypeToken Token;
		FString RequestedDeclaration;
		FString CanonicalDeclaration;
		int32 TypeId = -1;
		int32 ValueSize = 0;
		bool bIsPrimitive = false;
		bool bIsPOD = false;
		bool bIsScriptType = false;
		bool bHasRuntimeTypeInfo = false;
		bool bHasUserData = false;
		bool bCanCreateProperty = false;
	};

	/** Value-only view of a borrowed reflected property at one Runtime epoch. */
	struct FPropertySnapshot
	{
		EFoundationQueryStatus Status = EFoundationQueryStatus::Invalid;
		FRuntimeEpochToken Epoch;
		FTypeToken TypeToken;
		FString Name;
		FString Declaration;
		FString ScriptDeclaration;
		int32 TypeId = -1;
		int32 Offset = 0;
		int32 ValueSize = 0;
		bool bIsReference = false;
		bool bIsPrivate = false;
		bool bIsProtected = false;
		bool bIsPOD = false;
		bool bCanCreateProperty = false;
	};

	enum class ETypeRelation : uint8
	{
		Same,
		Derived,
		Implements,
		NotRelated,
		Unknown,
		Stale,
	};

	enum class EPrimitiveType : uint8
	{
		Unknown,
		Void,
		Bool,
		Int8,
		Int16,
		Int32,
		Int64,
		UInt8,
		UInt16,
		UInt32,
		UInt64,
		Float,
		Double,
	};

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool BeginRuntimeEpoch(uint64 Epoch);
	/** Epoch access is game-thread only; Runtime engine replacement requires a larger epoch. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API uint64 GetRuntimeEpoch();
	/**
	 * Low 32 bits of the current Runtime epoch. Value types carry only this truncated
	 * form; a collision requires four billion epoch transitions inside one process.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API uint32 GetRuntimeEpochLow();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FRuntimeEpochToken GetCurrentRuntimeEpochToken();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsCurrentRuntimeEpoch(const FRuntimeEpochToken& Token);
	/** Cold diagnostic: canonical declaration for a current token; empty when stale or unresolved. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FString GetTokenDeclaration(const FTypeToken& Token);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ResolveTypeByDeclaration(
		const FString& Declaration,
		FTypeSnapshot& OutSnapshot);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ResolveTypeByToken(
		const FTypeToken& Token,
		FTypeSnapshot& OutSnapshot);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ResolveTypeByUStruct(
		const UStruct* Struct,
		FTypeSnapshot& OutSnapshot);
	/** Returns borrowed reflection handles owned by Unreal; callers do not retain ownership. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool TryGetUClass(
		const FTypeToken& Token,
		UClass*& OutClass);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool TryGetUStruct(
		const FTypeToken& Token,
		UStruct*& OutStruct);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API ETypeRelation QueryTypeRelation(
		const FTypeToken& Left,
		const FTypeToken& Right);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool GetBaseTypes(
		const FTypeToken& Token,
		TArray<FTypeToken>& OutTypes);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool GetInterfaceTypes(
		const FTypeToken& Token,
		TArray<FTypeToken>& OutTypes);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool GetDerivedTypes(
		const FTypeToken& Token,
		TArray<FTypeToken>& OutTypes);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool QueryProperty(
		const FRuntimeEpochToken& ExpectedEpoch,
		const FProperty* Property,
		FPropertySnapshot& OutSnapshot);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FString GetPrimitiveTypeDeclaration(EPrimitiveType Type);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool FormatSignature(
		const FString& Format,
		const TArray<FString>& TypeNames,
		FString& OutSignature);
}

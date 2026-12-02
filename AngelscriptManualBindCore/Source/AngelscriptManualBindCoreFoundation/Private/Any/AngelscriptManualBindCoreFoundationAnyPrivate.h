// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationAny.h"
#include "AngelscriptManualBindCoreFoundationBindings.h"
#include "AngelscriptManualBindCoreFoundationOperationsPrivate.h"

namespace AngelscriptAutoBind::Foundation
{
	/** C++ callbacks for the concrete, ordinary value-first Any ABI. */
	struct FFoundationAnyBinds
	{
		static void ConstructBuffer(FAnyBuffer* Address);
		static void CopyConstructBuffer(FAnyBuffer* Address, const FAnyBuffer& Other);
		static void DestructBuffer(FAnyBuffer* Address);
		static FAnyBuffer& AssignBuffer(FAnyBuffer& Value, const FAnyBuffer& Other);
		static bool IsValidBuffer(const FAnyBuffer& Value);
		static bool IsCurrentBuffer(const FAnyBuffer& Value);
		static void ResetBuffer(FAnyBuffer& Value);
		static bool SetBufferInt(FAnyBuffer& Value, int32 Input);
		static bool GetBufferInt(const FAnyBuffer& Value, int32& Output);
		static bool SetBufferValue(FAnyBuffer& Value, void* Input, int32 TypeId);
		static bool GetBufferValue(const FAnyBuffer& Value, void* Output, int32 TypeId);
		static bool EqualsBufferByValue(const FAnyBuffer& Value, const FAnyBuffer& Other);

		static void ConstructShared(FSharedPtrAny* Address);
		static void CopyConstructShared(FSharedPtrAny* Address, const FSharedPtrAny& Other);
		static void DestructShared(FSharedPtrAny* Address);
		static FSharedPtrAny& AssignShared(FSharedPtrAny& Value, const FSharedPtrAny& Other);
		static bool IsValidShared(const FSharedPtrAny& Value);
		static bool IsCurrentShared(const FSharedPtrAny& Value);
		static void ResetShared(FSharedPtrAny& Value);
		static int32 GetSharedRefCount(const FSharedPtrAny& Value);
		static bool SetSharedInt(FSharedPtrAny& Value, int32 Input);
		static bool GetSharedInt(const FSharedPtrAny& Value, int32& Output);
		static bool SetSharedString(FSharedPtrAny& Value, const FString& Input);
		static bool GetSharedString(const FSharedPtrAny& Value, FString& Output);
		static bool SetSharedValue(FSharedPtrAny& Value, void* Input, int32 TypeId);
		static bool GetSharedValue(const FSharedPtrAny& Value, void* Output, int32 TypeId);
		static bool EqualsSharedByValue(const FSharedPtrAny& Value, const FSharedPtrAny& Other);
		static bool EqualsSharedByReference(const FSharedPtrAny& Value, const FSharedPtrAny& Other);

		static void ConstructAny(FAny* Address);
		static void CopyConstructAny(FAny* Address, const FAny& Other);
		static void DestructAny(FAny* Address);
		static FAny& AssignAny(FAny& Value, const FAny& Other);
		static int32 GetAnyMode(const FAny& Value);
		static bool IsValidAny(const FAny& Value);
		static bool IsCurrentAny(const FAny& Value);
		static bool IsTypedNullAny(const FAny& Value);
		static void ResetAny(FAny& Value);
		static bool SetAnyInt(FAny& Value, int32 Input);
		static bool GetAnyInt(const FAny& Value, int32& Output);
		static bool SetAnyString(FAny& Value, const FString& Input);
		static bool GetAnyString(const FAny& Value, FString& Output);
		static bool SetAnyValue(FAny& Value, void* Input, int32 TypeId);
		static bool GetAnyValue(const FAny& Value, void* Output, int32 TypeId);
		static bool SetAnyWeakObjectValue(FAny& Value, void* Input, int32 TypeId);
		static bool SetAnyStrongObjectValue(FAny& Value, void* Input, int32 TypeId);
		static bool GetAnyObjectValue(const FAny& Value, void* Output, int32 TypeId);
	};

	/** Stable failure reasons used by the Any vertical slice and its tests. */
	namespace AnyReason
	{
		inline constexpr const TCHAR* OffThread = TEXT("fany-off-thread");
		inline constexpr const TCHAR* RuntimeNotReady = TEXT("fany-runtime-not-ready");
		inline constexpr const TCHAR* UnknownType = TEXT("fany-unknown-type");
		inline constexpr const TCHAR* UObjectRejected = TEXT("fany-uobject-rejected");
		inline constexpr const TCHAR* StaleEpoch = TEXT("fany-stale-epoch");
		inline constexpr const TCHAR* Sealed = TEXT("fany-operations-sealed");
		inline constexpr const TCHAR* LifecycleUnavailable = TEXT("fany-lifecycle-unavailable");
		inline constexpr const TCHAR* CopyUnavailable = TEXT("fany-copy-unavailable");
		inline constexpr const TCHAR* TypeMismatch = TEXT("fany-exact-type-mismatch");
		inline constexpr const TCHAR* InvalidValue = TEXT("fany-invalid-value");
		inline constexpr const TCHAR* UnsupportedShape = TEXT("fany-unsupported-shape");
	}

	/** Resolves module-owned script values without the global declaration table. */
	bool ResolveAnyTypeToken(int32 TypeId, FTypeToken& OutToken);

	bool ResolveAnyOperations(
		const FTypeToken& Token,
		bool bRequireCopy,
		FTypeOperationsSnapshot& OutSnapshot,
		FString& OutReason);
	bool ResolveAnyOperationsByDeclaration(
		const TCHAR* Declaration,
		bool bRequireCopy,
		FTypeToken& OutToken,
		FTypeOperationsSnapshot& OutSnapshot,
		FString& OutReason);

	bool IsAnyInlineBufferShape(const FTypeOperationsSnapshot& Snapshot);

	void SetAnyFailureReason(FString* OutReason, const TCHAR* Reason);

	/** Pure capability reason mapping; collision decisions must not be conflated. */
	FString BuildAnyCapabilityReason(
		bool bTypeRegistered,
		bool bMethodsRegistered,
		const TCHAR* FailureReason,
		const TCHAR* CollisionDecision);

	/** Registers the first concrete non-UObject erased-value types. */
	TArray<FFoundationBindingCapability> RegisterNativeAnyBindings();
	/** True only while the complete Foundation entry owns the current binding pass. */
	bool IsBindingPassPending();
}

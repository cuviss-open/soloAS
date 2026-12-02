// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind::Foundation
{
	enum class ENativeDelegateKind : uint8
	{
		Single,
		Multicast
	};

	/** Feature bits carried by a target-independent native delegate descriptor. */
	enum class ENativeDelegateFeature : uint32
	{
		None = 0,
		ValueOwned = 1u << 0,
		NativeInvoke = 1u << 1,
		ScriptCallback = 1u << 2,
		ReturnValue = 1u << 3,
		/** AS-only out-result adapter used by TryExecute; not a native C++ out parameter. */
		ReturnResultOutAdapter = 1u << 4
	};

	FORCEINLINE ENativeDelegateFeature operator|(ENativeDelegateFeature Left, ENativeDelegateFeature Right)
	{
		return static_cast<ENativeDelegateFeature>(
			static_cast<uint32>(Left) | static_cast<uint32>(Right));
	}

	/** Canonical identity and capability metadata for one concrete C++ typedef. */
	struct FNativeDelegateDescriptor
	{
		FString DependencyKey;
		FString QualifiedCppTypedef;
		FString OwnerModule;
		FString ScriptName;
		FString CanonicalScriptSignature;
		FString StableFingerprint;
		ENativeDelegateKind Kind = ENativeDelegateKind::Single;
		ENativeDelegateFeature Features = ENativeDelegateFeature::None;
	};

	/** Stable shape categories which are rejected by the first native delegate substrate. */
	enum class ENativeDelegateUnsupportedShape : uint8
	{
		Payload,
		Reference,
		OutParameter,
		InOutParameter,
		Container,
		NestedDelegate,
		FunctionPointer,
		RawPointer,
		UnverifiedSmartPointer,
		SparseEvent,
		WorkerThreadScript,
		MulticastReturn,
		ExternalOwnerUnknown
	};

	struct FNativeDelegateSupportResult
	{
		bool bSupported = false;
		FString Reason;
	};

	/** Result of the non-destructive AS type-name ownership preflight. */
	struct FNativeDelegateTypePreflight
	{
		bool bAllowed = false;
		bool bOccupied = false;
		FString ExistingTypeName;
		FString Owner;
		FString Reason;
		FString CollisionDecision;
	};

	/** Returns the immutable built-in descriptor set on the game thread. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API const TArray<FNativeDelegateDescriptor>&
		GetNativeDelegateDescriptors();

	/** Returns a stable rejection reason for an unsupported delegate shape. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FNativeDelegateSupportResult
		ClassifyNativeDelegateShape(ENativeDelegateUnsupportedShape Shape);

	/**
	 * Checks type ownership without registering or replacing anything. Occupied
	 * names fail closed; only the known Runtime delegate names report reflected
	 * ownership, while other occupied names retain an unknown owner.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FNativeDelegateTypePreflight
		PreflightNativeDelegateType(const ANSICHAR* ScriptName);
}

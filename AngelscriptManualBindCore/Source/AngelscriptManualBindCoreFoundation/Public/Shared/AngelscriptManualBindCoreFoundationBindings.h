// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"

class UScriptStruct;

namespace AngelscriptAutoBind::Foundation
{
	struct FFoundationBindingCapability
	{
		FString DependencyKey;
		FString Family;
		bool bRegistered = false;
		bool bScriptUsable = false;
		FString Reason;
		/** Value registration is distinct from native invocation and script callbacks. */
		bool bValueUsable = false;
		bool bNativeInvokeUsable = false;
		bool bScriptCallbackAvailable = false;
		FString ScriptName;
		FString CanonicalSignature;
		FString Fingerprint;
		FString Origin;
		FString OwnerModule;
		uint64 RegisteredEpoch = 0;
		FString CollisionDecision;
	};

	/** Runtime-neutral description of one reflected struct value type. */
	struct FReflectedStructTypeRegistrationRequest
	{
		FString ScriptName;
		UScriptStruct* ScriptStruct = nullptr;
		bool bReflectionIsPOD = false;
	};

	/** Result of installing or validating one reflected struct value type. */
	struct FReflectedStructTypeRegistrationResult
	{
		bool bRegistered = false;
		FTypeSnapshot Type;
		FString Reason;
	};

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void ConfigureBindingEnabled(bool bEnabled);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsBindingEnabled();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool RegisterBindings();
	/** Registers Foundation-owned concrete native delegate value types. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API TArray<FFoundationBindingCapability> RegisterNativeDelegateBindings();
	/** Registers Foundation-owned non-UObject erased-value types. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API TArray<FFoundationBindingCapability> RegisterNativeAnyBindings();
	/**
	 * Installs one reflected struct value type through the Foundation-owned
	 * Runtime bind surface. The request contains no Runtime or SDK types.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool RegisterReflectedStructType(
		const FReflectedStructTypeRegistrationRequest& Request,
		uint64 Epoch,
		FReflectedStructTypeRegistrationResult& OutResult);
	/** Adds a binding-pass capability batch, replacing records for reported stable keys. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void AppendBindingCapabilities(
		const TArray<FFoundationBindingCapability>& Capabilities);
	/**
	 * Finalizes the pending Foundation binding pass for the current Runtime epoch.
	 * This is game-thread-only and requires that the pass was observed on the
	 * current Angelscript engine; a missing or failed pass is never fabricated.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool FinalizeBindingPassEpoch(uint64 Epoch);
	/** Returns capabilities on the game thread; off-thread callers receive a stable empty snapshot. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API const TArray<FFoundationBindingCapability>& GetBindingCapabilities();

#if WITH_DEV_AUTOMATION_TESTS
	/** Starts an isolated binding pass for fail-closed automation coverage. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool BeginBindingPassForTest();
	/** Returns a non-mutating capability snapshot evaluated at a synthetic epoch for automation tests. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API TArray<FFoundationBindingCapability>
		GetBindingCapabilitiesForTestEpoch(uint64 SyntheticEpoch);
#endif
}

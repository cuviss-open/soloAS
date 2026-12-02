// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

class UClass;
class UObject;

namespace AngelscriptAutoBind
{
#if WITH_DEV_AUTOMATION_TESTS
	struct FGeneratedMethodDescriptor;
	struct FGeneratedVirtualOverrideDescriptor;
	struct FGeneratedValueTypeDescriptor;

	/** Validates only generated descriptor shape; it does not touch Adapter state. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ValidateGeneratedMethodDescriptorShapeForTesting(
		const FGeneratedMethodDescriptor& Descriptor,
		uint64 ExpectedEpoch,
		FString& OutReason);

	/** Validates only the value-only generated virtual override descriptor shape. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ValidateGeneratedVirtualOverrideDescriptorShapeForTesting(
		const FGeneratedVirtualOverrideDescriptor& Descriptor,
		FString& OutReason);

	/** Clears only pending virtual override submissions for deterministic tests. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API void ResetGeneratedVirtualOverrideSubmissionsForTesting();

	/** Validates only the state-independent portion of a generated value type shape. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ValidateGeneratedValueTypeDescriptorShapeForTesting(
		const FGeneratedValueTypeDescriptor& Descriptor,
		FString& OutReason);

	/** Value-only evidence for a generated UObject/AngelScript bridge fixture. */
	struct FGeneratedBridgeScriptProbe
	{
		bool bFixtureFound = false;
		bool bFixtureIsScriptClass = false;
		bool bShadowsBridgeClass = false;
		bool bDirectObjectAssociation = false;
		bool bPublishedDescriptorAssociation = false;
		bool bExactVoidMethod = false;
		FString Reason;
	};

	/**
	 * Inspects one fixture by its script name and validates all public UE-AS fork
	 * manager/class seams needed by the generated bridge integration test.
	 * AngelScript SDK pointers remain private to the Adapter implementation.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool HasDirectScriptClassIdentity(const UClass* Class);

	ANGELSCRIPTMANUALBINDCOREADAPTER_API FGeneratedBridgeScriptProbe ProbeGeneratedBridgeScript(
		const FString& FixtureScriptClassName,
		const FString& BridgeScriptClassName,
		UClass* ExpectedObjectClass,
		const FString& VoidMethodName);

	/** Executes a script int/DWord getter without exposing an AngelScript handle. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ExecuteGeneratedBridgeDWordGetter(
		UObject* Object,
		const FString& GetterName,
		uint64& OutValue);

	/** Exercises the production P4d Adapter recursion guard with a pure C++ callback. */
	using FInputTriggerSupportedEventsAdapterTestCallback = TFunction<bool(uint8&, FString&)>;
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ExerciseInputTriggerSupportedEventsAdapterProductionRouteForTesting(
		FInputTriggerSupportedEventsAdapterTestCallback Callback,
		uint8& OutValue,
		FString& OutDiagnostic);

#endif
}

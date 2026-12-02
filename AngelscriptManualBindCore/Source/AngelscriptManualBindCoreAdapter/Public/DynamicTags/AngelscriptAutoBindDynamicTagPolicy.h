// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreFoundationPointerTags.h"

namespace AngelscriptAutoBind::Foundation
{
	class FScriptBorrowedPointer;
	class FScriptSharedPointer;
	class FScriptWeakPointer;
	struct FScriptUniquePointer;
}

namespace AngelscriptAutoBind
{
	/** Core-neutral operation requested from the installed dynamic-tag policy. */
	enum class EDynamicTagPolicyOperation : uint8
	{
		IssueExactFactory,
		IssueFreshOwnRTTI,
		IssueUnknown,
		Upcast,
		Downcast,
		MergeObservation,
		/** Validates an opaque wire against the Core session before attachment. */
		ValidateWire,
		RecordLogicalDelivery
	};

	/** Evidence names are parsed by Core; Adapter only transports the string. */
	struct FDynamicTagPolicyRequest
	{
		EDynamicTagPolicyOperation Operation = EDynamicTagPolicyOperation::IssueUnknown;
		FString FamilyKey;
		FString StaticTypeKey;
		FString DynamicTypeKey;
		FString Evidence;
		uint64 Epoch = 0;
		Foundation::FPointerTagWire Input;
		Foundation::FPointerTagWire SecondaryInput;
		bool bEmptyDelivery = false;
	};

	/** Opaque result; Core owns the meaning of a successful wire. */
	struct FDynamicTagPolicyResult
	{
		bool bSuccess = false;
		Foundation::FPointerTagWire Wire;
		FString Reason;
	};

	using FDynamicTagPolicyCallback = TFunction<bool(
		const FDynamicTagPolicyRequest&, FDynamicTagPolicyResult&)>;

#if WITH_DEV_AUTOMATION_TESTS
	using FDynamicTagPolicyTestBody = TFunction<void()>;
#endif

	/**
	 * Private ownership capability for the installed policy. Callers may carry
	 * the handle returned by InstallDynamicTagPolicy but cannot manufacture a
	 * valid value by assigning its opaque token.
	 */
	struct FDynamicTagPolicyOwnerHandle
	{
		bool IsValid() const { return Value != 0; }

	private:
		uint64 Value = 0;
		friend ANGELSCRIPTMANUALBINDCOREADAPTER_API bool InstallDynamicTagPolicy(
			FDynamicTagPolicyCallback Callback,
			FDynamicTagPolicyOwnerHandle& OutOwner);
		friend ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ClearDynamicTagPolicy(
			const FDynamicTagPolicyOwnerHandle& Owner);
#if WITH_DEV_AUTOMATION_TESTS
		friend ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RunDynamicTagPolicyOverrideForTesting(
			FDynamicTagPolicyCallback Override,
			FDynamicTagPolicyTestBody Body);
#endif
	};

	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool InstallDynamicTagPolicy(
		FDynamicTagPolicyCallback Callback,
		FDynamicTagPolicyOwnerHandle& OutOwner);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ClearDynamicTagPolicy(
		const FDynamicTagPolicyOwnerHandle& Owner);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool IsDynamicTagPolicyInstalled();
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RequestDynamicTagPolicy(
		const FDynamicTagPolicyRequest& Request,
		FDynamicTagPolicyResult& OutResult);

#if WITH_DEV_AUTOMATION_TESTS
	/** Runs an isolated transport test while restoring the Core-owned policy. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RunDynamicTagPolicyOverrideForTesting(
		FDynamicTagPolicyCallback Override,
		FDynamicTagPolicyTestBody Body);
	/** Returns the monotonic owner allocator cursor without touching installed policy state. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API uint64 GetDynamicTagPolicyOwnerCounterForTesting();
	/** Sets the isolated owner allocator cursor for boundary tests. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API void SetDynamicTagPolicyOwnerCounterForTesting(uint64 Value);
	/** Allocates an owner token through the production CAS path without installing a policy. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool AllocateDynamicTagPolicyOwnerForTesting(uint64& OutOwner);
#endif

	/** Attaches only a wire accepted by the currently installed Core policy. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool AttachPointerTag(
		Foundation::FScriptBorrowedPointer& Pointer,
		const Foundation::FPointerTagWire& Wire);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool AttachPointerTag(
		Foundation::FScriptSharedPointer& Pointer,
		const Foundation::FPointerTagWire& Wire);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool AttachPointerTag(
		Foundation::FScriptWeakPointer& Pointer,
		const Foundation::FPointerTagWire& Wire);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool AttachPointerTag(
		Foundation::FScriptUniquePointer& Pointer,
		const Foundation::FPointerTagWire& Wire);

	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ReadPointerTag(
		const Foundation::FScriptBorrowedPointer& Pointer,
		Foundation::FPointerTagWire& OutWire);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ReadPointerTag(
		const Foundation::FScriptSharedPointer& Pointer,
		Foundation::FPointerTagWire& OutWire);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ReadPointerTag(
		const Foundation::FScriptWeakPointer& Pointer,
		Foundation::FPointerTagWire& OutWire);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ReadPointerTag(
		const Foundation::FScriptUniquePointer& Pointer,
		Foundation::FPointerTagWire& OutWire);
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptAutoBindDynamicTagPolicy.h"
#include "AngelscriptAutoBindDynamicTags.h"

namespace AngelscriptAutoBind
{
	/**
	 * Core-owned dynamic tag session. Adapter transports only the opaque wire;
	 * this table is the sole owner of family, type, serial, and evidence meaning.
	 */
	class FAutoBindDynamicTagPolicySession final
	{
	public:
		FAutoBindDynamicTagPolicySession();
		~FAutoBindDynamicTagPolicySession();

		bool InstallPolicy();
		bool ShutdownPolicy();
		bool IsSealed() const { return bSealed; }
		bool IsInstalled() const { return bInstalled; }

		/** Private-module test seam; policy callers use Adapter's neutral API. */
		FAutoBindDynamicTagLedger& GetLedgerForTesting() { return Ledger; }

#if WITH_DEV_AUTOMATION_TESTS
		/** Evaluates a request without replacing the module's installed Adapter policy. */
		bool HandleRequestForTesting(
			const FDynamicTagPolicyRequest& Request,
			FDynamicTagPolicyResult& OutResult);
		/** Publishes a controlled stale-epoch variant for session accounting tests. */
		bool PublishTestTagVariantForTesting(
			const Foundation::FPointerTagWire& SourceWire,
			const FAutoBindFamilyToken& Family,
			uint64 Epoch,
			Foundation::FPointerTagWire& OutWire);
		/** Isolates shutdown behavior without touching the module's installed policy. */
		void SealForTesting();
#endif

	private:
		bool HandleRequest(
			const FDynamicTagPolicyRequest& Request,
			FDynamicTagPolicyResult& OutResult);
		bool ResolveWire(
			const Foundation::FPointerTagWire& Wire,
			FAutoBindDynamicTag& OutTag,
			FString& OutReason) const;
		bool PublishTag(const FAutoBindDynamicTag& Tag, Foundation::FPointerTagWire& OutWire);
		bool ParseEvidence(const FString& Value, EAutoBindDynamicKnownness& OutEvidence) const;
		static FString MakeCapabilityKey(uint64 Session, uint64 Capability);

		FAutoBindDynamicTagLedger Ledger;
		TMap<FString, FAutoBindDynamicTag> CapabilityTable;
		uint64 Session = 0;
		uint64 NextCapability = 1;
		FDynamicTagPolicyOwnerHandle PolicyOwner;
		bool bSealed = false;
		bool bInstalled = false;
	};
}

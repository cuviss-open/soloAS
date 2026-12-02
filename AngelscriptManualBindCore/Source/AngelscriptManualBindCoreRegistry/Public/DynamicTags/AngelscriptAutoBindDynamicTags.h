// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptAutoBindTypeFamily.h"

namespace AngelscriptAutoBind
{
#if WITH_DEV_AUTOMATION_TESTS
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API void SetAutoBindDynamicTagSerialForTesting(uint64 Value);
#endif

	/** Stable source labels used in reports and diagnostics. */
	enum class EAutoBindDynamicTagSource : uint8
	{
		Unknown,
		Propagated,
		FreshOwnRTTI,
		ExactFactory
	};

	enum class EAutoBindDynamicTagFailureReason : uint8
	{
		None,
		InvalidIdentity,
		UnknownTag,
		StaleEpoch,
		CrossFamily,
		NotDerived,
		InvalidTarget,
		FamilyNotOptedIn,
		DescriptorNotFrozen,
		Conflict,
		OffThread,
		SerialExhausted
	};

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API const TCHAR* LexAutoBindDynamicTagFailureReason(EAutoBindDynamicTagFailureReason Reason);

	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicFamilyDescriptor
	{
		FAutoBindFamilyToken FamilyToken;
		uint64 Epoch = 0;
		bool bOptIn = false;
		bool bFrozen = false;
		TSharedPtr<const FAutoBindTypeFamilyGraph> FrozenGraph;
		TArray<FAutoBindTypeToken> Types;

		bool IsValid() const;
	};

	/** Wrapper handle: copies share one immutable identity allocation. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicTag
	{
		bool IsEmpty() const { return !Identity.IsValid() || !Identity->IsValid(); }
		bool IsKnown() const { return Identity.IsValid() && Identity->Knownness != EAutoBindDynamicKnownness::Unknown && !Identity->DynamicToken.Value.IsEmpty(); }
		const TSharedPtr<const FAutoBindTagIdentity>& GetIdentity() const { return Identity; }
		const FAutoBindTypeToken& GetStaticViewToken() const { return StaticViewToken; }

	private:
		friend class FAutoBindDynamicTagLedger;
		TSharedPtr<const FAutoBindTagIdentity> Identity;
		FAutoBindTypeToken StaticViewToken;
	};

	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicCastResult
	{
		bool bSuccess = false;
		EAutoBindDynamicTagFailureReason Reason = EAutoBindDynamicTagFailureReason::None;
		FAutoBindFamilyToken FamilyToken;
		uint64 Epoch = 0;
		FAutoBindDynamicTag Result;
	};

	/** Denominator rules are explicit: only non-empty logical deliveries count. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicFamilyStats
	{
		FAutoBindFamilyToken FamilyToken;
		uint64 Epoch = 0;
		int32 LogicalDeliveries = 0;
		int32 KnownDeliveries = 0;
		int32 UnknownDeliveries = 0;
		int32 DowncastAttempts = 0;
		int32 DowncastSuccesses = 0;
		int32 DowncastRejects = 0;
		int32 UnknownRejects = 0;
		int32 StaleRejects = 0;
		int32 CrossFamilyRejects = 0;
		int32 NotDerivedRejects = 0;
		int32 InvalidRejects = 0;

		bool IsAvailable() const { return LogicalDeliveries > 0; }
		bool IsConserved() const { return LogicalDeliveries >= 0 && KnownDeliveries >= 0 && UnknownDeliveries >= 0
			&& DowncastAttempts >= 0 && DowncastSuccesses >= 0 && DowncastRejects >= 0
			&& UnknownRejects >= 0 && StaleRejects >= 0 && CrossFamilyRejects >= 0
			&& NotDerivedRejects >= 0 && InvalidRejects >= 0
			&& KnownDeliveries + UnknownDeliveries == LogicalDeliveries
			&& DowncastSuccesses + DowncastRejects == DowncastAttempts
			&& UnknownRejects + StaleRejects + CrossFamilyRejects + NotDerivedRejects + InvalidRejects == DowncastRejects; }
	};

	/** Runtime-neutral, frozen family policy and dynamic-tag ledger. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicTagLedger final
	{
	public:
		FAutoBindDynamicTagLedger();
		bool RegisterFamily(const FAutoBindDynamicFamilyDescriptor& Descriptor);
		bool FreezeDescriptors();
		bool IsFrozen() const;
		void ResetForTesting();

		bool MakeExactFactoryTag(const FAutoBindFamilyToken& Family, uint64 Epoch,
			const FAutoBindTypeToken& StaticType, const FAutoBindTypeToken& DynamicType,
			FAutoBindDynamicTag& OutTag);
		bool MakeFreshRTTITag(const FAutoBindFamilyToken& Family, uint64 Epoch,
			const FAutoBindTypeToken& StaticType, const FAutoBindTypeToken& DynamicType,
			FAutoBindDynamicTag& OutTag);
		bool MakeUnknownTag(const FAutoBindFamilyToken& Family, uint64 Epoch,
			const FAutoBindTypeToken& StaticType, FAutoBindDynamicTag& OutTag);

		FAutoBindDynamicCastResult Upcast(const FAutoBindDynamicTag& Tag, const FAutoBindTypeToken& BaseType) const;
		FAutoBindDynamicCastResult Downcast(const FAutoBindDynamicTag& Tag, const FAutoBindTypeToken& DerivedType,
			const FAutoBindFamilyToken* RequestedFamily = nullptr, uint64 RequestedEpoch = 0);

		/** Merge by returning a new tag that shares the old immutable identity or a new identity on conflict. */
		bool MergeObservation(const FAutoBindDynamicTag& InputTag, const FAutoBindTypeToken& DynamicType,
			EAutoBindDynamicKnownness Evidence, FAutoBindDynamicTag& OutTag);

		/** Copy and upcast are not deliveries; this only records a logical API exit. */
		bool RecordLogicalDelivery(const FAutoBindDynamicTag& Tag, bool bEmpty = false);
		const FAutoBindDynamicFamilyStats* FindStats(const FAutoBindFamilyToken& Family, uint64 Epoch) const;
		FString GetLastDiagnostic() const { return IsOwnerThread() ? LastDiagnostic : FString(); }

#if WITH_DEV_AUTOMATION_TESTS
		/** Controlled test-only variant constructor; production callers cannot forge identity. */
		bool MakeTestTagVariant(const FAutoBindDynamicTag& Source, const FAutoBindFamilyToken& Family,
			uint64 Epoch, FAutoBindDynamicTag& OutTag);
#endif

	private:
		const FAutoBindDynamicFamilyDescriptor* FindDescriptor(const FAutoBindFamilyToken& Family) const;
		bool ValidateTag(const FAutoBindDynamicTag& Tag, EAutoBindDynamicTagFailureReason& OutReason) const;
		bool ValidateTagInput(const FAutoBindFamilyToken& Family, uint64 Epoch,
			const FAutoBindTypeToken& StaticType, const FAutoBindTypeToken* DynamicType,
			EAutoBindDynamicTagFailureReason& OutReason) const;
		bool IsOwnerThread() const;
		void SetDiagnostic(EAutoBindDynamicTagFailureReason Reason);
		void RecordDowncastResult(const FAutoBindDynamicCastResult& Result);

		TArray<FAutoBindDynamicFamilyDescriptor> Descriptors;
		TArray<FAutoBindDynamicFamilyStats> Statistics;
		TMap<FString, FAutoBindFamilyToken> TypeOwners;
		uint32 OwnerThreadId = 0;
		bool bFrozen = false;
		FString LastDiagnostic;
	};
}

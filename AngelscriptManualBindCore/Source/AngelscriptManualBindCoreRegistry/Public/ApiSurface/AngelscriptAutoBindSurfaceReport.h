// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind
{
	enum class EAutoBindSurfaceBucket : uint8
	{
		AutoBind,
		Existing,
		ReflectedFallback,
		Curated,
		Unsupported,
		Unresolved
	};

	/** Module-level conservation counts. Every discovered symbol has one bucket. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindSurfaceCounts
	{
		int32 AutoBind = 0;
		int32 Existing = 0;
		int32 ReflectedFallback = 0;
		int32 Curated = 0;
		int32 Unsupported = 0;
		int32 Unresolved = 0;
		/** Independent collector total; it must equal Discovered(). */
		int32 DiscoveredCount = 0;

		int32 Discovered() const;
		bool IsConserved() const;
		int32& At(EAutoBindSurfaceBucket Bucket);
		int32 At(EAutoBindSurfaceBucket Bucket) const;
	};

	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindSurfaceDiagnostic
	{
		FString Code;
		FString Message;
	};

	/** Per-family dynamic-tag accounting. Copies and upcasts are excluded. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindDynamicFamilyReport
	{
		FString FamilyToken;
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

	/** Portable successful or failed generation snapshot for one target module. */
	struct ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindSurfaceSnapshot
	{
		FString Module;
		FString EngineProfile;
		FString FrontendVersion;
		uint64 GenerationEpoch = 0;
		FAutoBindSurfaceCounts Counts;
		int32 UnknownDynamicTagCount = 0;
		int32 RelationEdgeCount = 0;
		TArray<FAutoBindDynamicFamilyReport> DynamicFamilyReports;
		FString InputDigest;
		bool bSuccess = false;
		TArray<FAutoBindSurfaceDiagnostic> Diagnostics;
	};

	/**
	 * Keeps the last successful module snapshot while retaining failed epochs.
	 * A failed generation can never replace a successful report.
	 */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindSurfaceReportLedger final
	{
	public:
		bool PublishSuccess(const FAutoBindSurfaceSnapshot& Snapshot);
		bool RecordFailure(const FAutoBindSurfaceSnapshot& Snapshot, FString Reason);
		const FAutoBindSurfaceSnapshot* FindLastSuccess(const FString& Module) const;
		const TArray<FAutoBindSurfaceSnapshot>& GetFailedEpochs() const { return FailedEpochs; }
		const TArray<FAutoBindSurfaceDiagnostic>& GetDiagnostics() const { return Diagnostics; }
		void ResetForTesting();

	private:
		TMap<FString, FAutoBindSurfaceSnapshot> LastSuccessful;
		TArray<FAutoBindSurfaceSnapshot> FailedEpochs;
		TArray<FAutoBindSurfaceDiagnostic> Diagnostics;
	};

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool ValidateSurfaceSnapshot(
		const FAutoBindSurfaceSnapshot& Snapshot,
		TArray<FAutoBindSurfaceDiagnostic>* OutDiagnostics = nullptr);
}

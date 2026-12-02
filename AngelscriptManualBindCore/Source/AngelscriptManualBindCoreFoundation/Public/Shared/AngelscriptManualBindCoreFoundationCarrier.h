// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

class UClass;
class UObject;
class UWorld;

namespace AngelscriptAutoBind::Foundation
{
	/**
	 * Native-only callbacks used by a generated carrier pair registration.
	 *
	 * These callbacks are lifecycle glue for generated C++ state. Foundation
	 * never invokes Angelscript from them. Invalidation and rebind callbacks
	 * execute on the game thread; DestroyOpaqueState also executes on the game
	 * thread, including when the last pair handle was released by a worker.
	 */
	using FCarrierPairInvalidateCallback = void (*)(void* OpaqueState);
	using FCarrierPairRebindCallback = void (*)(
		void* OpaqueState,
		UObject* OldCarrier,
		UObject* NewCarrier);
	using FCarrierPairDestroyCallback = void (*)(void* OpaqueState);

	/**
	 * Type-erased registration data for one generated struct/carrier family.
	 *
	 * Carrier is the UObject held alive by the pair's FGCObject referencer.
	 * OpaqueState is optional generated native state and is never interpreted by
	 * Foundation. CarrierClass and Family are identity guards; both must remain
	 * stable for the lifetime of the registration. No implicit conversion or
	 * script callback is part of this contract.
	 */
	struct ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairRegistration
	{
		FName Family;
		UObject* Carrier = nullptr;
		UClass* CarrierClass = nullptr;
		UWorld* World = nullptr;
		void* OpaqueState = nullptr;
		FCarrierPairInvalidateCallback OnInvalidated = nullptr;
		FCarrierPairRebindCallback OnRebound = nullptr;
		FCarrierPairDestroyCallback DestroyOpaqueState = nullptr;
		/** Optional Foundation epoch; zero captures the current epoch when available, otherwise remains unbound. */
		uint64 FoundationEpoch = 0;
	};

	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairHandle;
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairWeakHandle;
	class FCarrierPairRuntime;

	/** Creates a pair only on the game thread and only for a valid non-CDO carrier. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairHandle CreateCarrierPair(
		const FCarrierPairRegistration& Registration,
		FString* OutReason = nullptr);

	/**
	 * Explicit strong handle for one struct/carrier pair.
	 *
	 * The handle owns the type-erased struct-side lifetime token. The carrier is
	 * strongly reachable through an internal FGCObject, while the carrier side
	 * may retain only FCarrierPairWeakHandle. Creation, carrier lookup, rebind,
	 * and invalidation are game-thread-only. Copying a handle copies the same
	 * control block; it never creates another pair.
	 */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairHandle
	{
	public:
		FCarrierPairHandle();
		FCarrierPairHandle(const FCarrierPairHandle& Other);
		FCarrierPairHandle(FCarrierPairHandle&& Other) noexcept;
		FCarrierPairHandle& operator=(const FCarrierPairHandle& Other);
		FCarrierPairHandle& operator=(FCarrierPairHandle&& Other) noexcept;
		~FCarrierPairHandle();

		bool IsValid() const;
		bool IsCurrent() const;
		bool IsInvalidated() const;
		bool IsWorldInvalidated() const;
		bool IsSealed() const;
		uint64 GetIdentity() const;
		FName GetFamily() const;

		/** Returns the current carrier only on the game thread, or nullptr. */
		UObject* GetCarrier() const;
		UClass* GetCarrierClass() const;

		/** Explicitly rebinds this pair to a valid replacement carrier. */
		bool Rebind(UObject* NewCarrier);
		/** Invalidates this pair and clears its carrier weak link. */
		bool Invalidate();

		FCarrierPairWeakHandle GetWeak() const;

	private:
		TSharedPtr<void, ESPMode::ThreadSafe> State;
		friend class FCarrierPairWeakHandle;
		friend class FCarrierPairRuntime;
		friend ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairHandle CreateCarrierPair(
			const FCarrierPairRegistration& Registration,
			FString* OutReason);
	};

	/**
	 * Non-owning carrier-side backlink. Pinning only copies the existing pair
	 * control block; it cannot create or recreate a pair after invalidation.
	 */
	class ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FCarrierPairWeakHandle
	{
	public:
		FCarrierPairWeakHandle();
		FCarrierPairWeakHandle(const FCarrierPairWeakHandle& Other);
		FCarrierPairWeakHandle(FCarrierPairWeakHandle&& Other) noexcept;
		FCarrierPairWeakHandle& operator=(const FCarrierPairWeakHandle& Other);
		FCarrierPairWeakHandle& operator=(FCarrierPairWeakHandle&& Other) noexcept;
		~FCarrierPairWeakHandle();

		bool IsValid() const;
		FCarrierPairHandle Pin() const;
		void Reset();

	private:
		TWeakPtr<void, ESPMode::ThreadSafe> State;
		explicit FCarrierPairWeakHandle(const TSharedPtr<void, ESPMode::ThreadSafe>& InState);
		friend class FCarrierPairHandle;
	};

	/** Invalidates all pairs currently attached to Carrier, for BeginDestroy hooks. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API int32 InvalidateCarrierPairs(UObject* Carrier);

	/** Foundation-owned lifecycle entry points for the carrier substrate. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void InitializeCarrierRuntime();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void SealCarrierRuntime();
	/**
	 * Game-thread-only. When initialized, seals and invalidates the carrier
	 * runtime, then attempts shutdown.
	 *
	 * A live pair handle, including a handle whose last reference is owned by a
	 * worker, makes this return false. A failed shutdown leaves the runtime
	 * initialized and sealed with its release ticker alive; the worker release is
	 * queued and must be drained on the game thread before retrying shutdown.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool ShutdownCarrierRuntime();
	/**
	 * Drains worker-owned pair releases on the game thread, including after a
	 * failed shutdown.
	 */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void DrainCarrierReleases();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsCarrierRuntimeQuiescent();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool CanShutdownCarrierRuntime();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsCarrierRuntimeSealed();

	/** Foundation-owned delegate entry points; both are game-thread-only. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void HandleCarrierWorldCleanup(UWorld* World);
	#if WITH_EDITOR
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void HandleCarrierObjectsReinstanced(
		const TMap<UObject*, UObject*>& ReplacementMap);
	#endif

	/** Read-only lifecycle accounting for diagnostics and focused automation. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API int32 GetLiveCarrierPairCount();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API int32 GetPendingCarrierReleases();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API int32 GetActiveCarrierReleaseProducers();

#if WITH_DEV_AUTOMATION_TESTS
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void SetCarrierRuntimeSealedForTest(bool bSealed);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void SetCarrierReinstancingForTest(bool bReinstancing);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsCarrierRuntimeRegisteredForTest();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool IsCarrierRuntimeStoppedForTest();
#endif
}

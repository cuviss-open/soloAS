// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationCarrier.h"

#include "Containers/Queue.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Misc/ScopeLock.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectPtr.h"
#include "UObject/ObjectKey.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include <atomic>

namespace AngelscriptAutoBind::Foundation
{
	class FCarrierPairState;

	/** TSharedPtr deleter which defers FGCObject destruction to the game thread. */
	struct FCarrierPairDeleter
	{
		void operator()(FCarrierPairState* State) const;
	};

	struct FCarrierReleaseItem
	{
		FCarrierPairState* State = nullptr;

		FCarrierReleaseItem() = default;
		explicit FCarrierReleaseItem(FCarrierPairState* InState)
			: State(InState)
		{
		}
		FCarrierReleaseItem(const FCarrierReleaseItem&) = delete;
		FCarrierReleaseItem& operator=(const FCarrierReleaseItem&) = delete;
		FCarrierReleaseItem(FCarrierReleaseItem&& Other) noexcept
			: State(Other.State)
		{
			Other.State = nullptr;
		}
		FCarrierReleaseItem& operator=(FCarrierReleaseItem&& Other) noexcept
		{
			if (this != &Other)
			{
				State = Other.State;
				Other.State = nullptr;
			}
			return *this;
		}
	};

	class FCarrierPairState final : public FGCObject
	{
	public:
		explicit FCarrierPairState(const FCarrierPairRegistration& Registration, uint64 InIdentity);
		virtual ~FCarrierPairState() override;

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override;

		bool IsValid() const;
		bool IsCurrent() const;
		bool IsInvalidated() const;
		bool IsWorldInvalidated() const;
		bool IsSealed() const;
		UObject* GetCarrier() const;
		UClass* GetCarrierClass() const;
		FName GetFamily() const;
		uint64 GetIdentity() const { return Identity; }

		bool Rebind(
			UObject* NewCarrier,
			bool bFromReinstance = false,
			UClass* ReplacementClass = nullptr);
		bool Invalidate(bool bWorldCleanup = false);
		bool MatchesCarrier(UObject* Candidate) const;
		bool MatchesWorld(UWorld* Candidate) const;
		UObject* PeekCarrierForReinstance() const;
		UClass* PeekCarrierClassForReinstance() const;
		FObjectKey PeekCarrierKeyForReinstance() const;
		FObjectKey PeekCarrierClassKeyForReinstance() const;

	private:
		bool IsValidCarrier(UObject* Candidate) const;
		bool RebindInternal(
			UObject* NewCarrier,
			bool bFromReinstance,
			UClass* ReplacementClass);
		void DestroyOpaqueState();

		mutable FCriticalSection Mutex;
		FName Family;
		/** Persistent GC edges; both members outlive parallel/incremental tracing. */
		TObjectPtr<UObject> Carrier = nullptr;
		TObjectPtr<UClass> CarrierClass = nullptr;
		TWeakObjectPtr<UWorld> World;
		FObjectKey CarrierKey;
		FObjectKey CarrierClassKey;
		void* OpaqueState = nullptr;
		FCarrierPairInvalidateCallback OnInvalidated = nullptr;
		FCarrierPairRebindCallback OnRebound = nullptr;
		FCarrierPairDestroyCallback DestroyOpaque = nullptr;
		const uint64 Identity = 0;
		const uint64 FoundationEpoch = 0;
		std::atomic<bool> bInvalidated{false};
		std::atomic<bool> bWorldInvalidated{false};
		std::atomic<bool> bOpaqueDestroyed{false};
	};

	class FCarrierPairRuntime
	{
	public:
		void Initialize();
		void Seal();
		bool Shutdown();
		bool CanCreate() const;
		bool IsInitialized() const { return IsInGameThread() && bInitialized; }
		bool IsSealed() const { return bSealed.load(std::memory_order_acquire); }

		FCarrierPairHandle Create(
			const FCarrierPairRegistration& Registration,
			FString* OutReason);
		int32 InvalidateCarrier(UObject* Carrier);
		void HandleWorldCleanup(UWorld* World);
	#if WITH_EDITOR
		void HandleObjectsReinstanced(const FCoreUObjectDelegates::FReplacementObjectMap& Map);
	#endif

		void EnqueueRelease(FCarrierPairState* State);
		void DrainReleases();
		void OnStateDestroyed();
		bool IsQuiescent() const;
		bool CanShutdown() const;

		int32 GetLivePairCount() const
		{
			return LivePairs.load(std::memory_order_acquire);
		}
		int32 GetPendingReleases() const
		{
			return PendingReleases.load(std::memory_order_acquire);
		}
		int32 GetActiveReleaseProducers() const
		{
			return ActiveReleaseProducers.load(std::memory_order_acquire);
		}

#if WITH_DEV_AUTOMATION_TESTS
		void SetSealedForTest(bool bInSealed)
		{
			if (IsInGameThread())
			{
				bSealed.store(bInSealed, std::memory_order_release);
			}
		}
		void SetReinstancingForTest(bool bInReinstancing)
		{
			if (IsInGameThread())
			{
				bReinstancing.store(bInReinstancing, std::memory_order_release);
			}
		}
		bool IsStoppedForTest() const
		{
			return IsInGameThread() && !bInitialized && !WorldCleanupHandle.IsValid()
				&& !ReleaseTickerHandle.IsValid()
#if WITH_EDITOR
				&& !ObjectsReinstancedHandle.IsValid()
#endif
				;
		}
#endif

	private:
		friend class FCarrierPairState;

		void HandleWorldCleanupDelegate(UWorld* World, bool bSessionEnded, bool bCleanupResources);
		void RemoveDelegates();
		void InvalidateAll(bool bWorldCleanup);
		void PruneLifecycleRecordsLocked() const;
		bool IsWorldCleaned(UWorld* World) const;
		void MarkStateCreated(const TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>& State);

		mutable FCriticalSection RegistryMutex;
		mutable TArray<TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>> Registry;
		mutable TArray<TWeakObjectPtr<UWorld>> CleanedWorlds;
		TQueue<FCarrierReleaseItem, EQueueMode::Mpsc> Pending;
		TQueue<FCarrierReleaseItem, EQueueMode::Mpsc> Quarantine;
		std::atomic<int32> LivePairs{0};
		std::atomic<int32> PendingReleases{0};
		std::atomic<int32> ActiveReleaseProducers{0};
		std::atomic<int32> QuarantineReleases{0};
		std::atomic<bool> bSealed{false};
		std::atomic<bool> bReinstancing{false};
		bool bCleanedWorldOverflow = false;
		bool bInitialized = false;
		uint64 NextIdentity = 1;
		FDelegateHandle WorldCleanupHandle;
#if WITH_EDITOR
		FDelegateHandle ObjectsReinstancedHandle;
#endif
		FTSTicker::FDelegateHandle ReleaseTickerHandle;
		static constexpr int32 MaxCleanedWorlds = 64;
	};

	FCarrierPairRuntime& GetCarrierRuntime();
}

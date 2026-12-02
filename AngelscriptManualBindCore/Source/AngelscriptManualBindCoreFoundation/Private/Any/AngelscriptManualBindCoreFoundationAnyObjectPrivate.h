// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationAnyPrivate.h"

#include "Containers/Queue.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"
#include "UObject/GCObject.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectBase.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

namespace AngelscriptAutoBind::Foundation
{
	/** A move-only queue item whose UObject reference is released on the game thread. */
	struct FAnyStrongReleaseItem
	{
		TStrongObjectPtr<UObject> Object;

		FAnyStrongReleaseItem() = default;
		explicit FAnyStrongReleaseItem(TStrongObjectPtr<UObject>&& InObject)
			: Object(MoveTemp(InObject))
		{
		}
		FAnyStrongReleaseItem(const FAnyStrongReleaseItem&) = delete;
		FAnyStrongReleaseItem& operator=(const FAnyStrongReleaseItem&) = delete;
		FAnyStrongReleaseItem(FAnyStrongReleaseItem&& Other) noexcept
			: Object(MoveTemp(Other.Object))
		{
		}
		FAnyStrongReleaseItem& operator=(FAnyStrongReleaseItem&& Other) noexcept
		{
			if (this != &Other)
			{
				checkf(!Object.IsValid() || IsInGameThread(),
					TEXT("FAny strong release item cannot overwrite an owned item off the game thread"));
				if (Object.IsValid())
				{
					Object.Reset();
				}
				Object = MoveTemp(Other.Object);
			}
			return *this;
		}
		~FAnyStrongReleaseItem()
		{
			checkf(!Object.IsValid() || IsInGameThread(),
				TEXT("FAny strong release item must be destroyed on the game thread while owning"));
		}

		void ReleaseOnGameThread()
		{
			if (IsInGameThread())
			{
				Object.Reset();
			}
		}
	};

	/** Traces UObject properties held in boxed AngelScript value structs. */
	class FAnyBoxedScriptStructReference final : public FGCObject
	{
	public:
		struct FEntry
		{
			FCriticalSection ValueMutex;
			TObjectPtr<const UScriptStruct> Struct;
			const void* Address = nullptr;
		};

		TSharedPtr<FEntry, ESPMode::ThreadSafe> AddOwner(const void* Address, UScriptStruct* Struct);
		void ReleaseOwner(const void* Address, TSharedPtr<void, ESPMode::ThreadSafe>& Owner);
		void ResetForReload();
		bool IsEmpty() const;

		void AddReferencedObjects(FReferenceCollector& Collector) override;
		FString GetReferencerName() const override;

	private:
		mutable FCriticalSection Mutex;
		TMap<const void*, TSharedPtr<FEntry, ESPMode::ThreadSafe>> Entries;
	};

	/**
	 * Shared lifetime and accounting services for the FAny object modes.
	 * Per-value object state no longer exists: FAny stores an inline slot and
	 * this runtime only owns release queues and counters. Script struct boxes are
	 * destroyed before compilation retires their module; other values invalidate via
	 * the Runtime epoch, and stale declared classes are guarded at access time.
	 */
	class FAnyObjectRuntime
	{
	public:
		void Initialize();
		bool Shutdown();
		bool CanCreate() const;
		bool IsInitialized() const { return bInitialized; }
		bool IsWeakLifecycleReady() const;
		bool IsStrongLifecycleReady() const;
		bool IsQuiescent() const;
		bool CanShutdown() const;
		bool IsReinstancing() const;
		void BeginReleaseProducer();
		void EndReleaseProducer();
		/** Accounts one activated object-mode FAny alternative (game thread only). */
		void OnStateCreated();
		void OnStateDestroyed();
		void AddStrongReference();
		void EnqueueStrongRelease(TStrongObjectPtr<UObject>&& Object);
		void ReleaseStrongOnGameThread(TStrongObjectPtr<UObject>&& Object);
		void DrainReleases();
		TSharedPtr<FAnyBoxedScriptStructReference::FEntry, ESPMode::ThreadSafe> AddBoxedScriptStructOwner(
			const void* Address, UScriptStruct* Struct);
		void ReleaseBoxedScriptStructOwner(
			const void* Address,
			TSharedPtr<void, ESPMode::ThreadSafe>& Owner);

		int32 GetLiveStrongRefs() const
		{
			return LiveStrongRefs.load(std::memory_order_acquire);
		}
		int32 GetPendingStrongReleases() const
		{
			return PendingStrongReleases.load(std::memory_order_acquire);
		}
		int32 GetLiveObjectStates() const
		{
			return LiveObjectStates.load(std::memory_order_acquire);
		}
		int32 GetActiveReleaseProducers() const
		{
			return ActiveReleaseProducers.load(std::memory_order_acquire);
		}
		int32 GetQuarantineStrongReleases() const
		{
			return QuarantineStrongReleases.load(std::memory_order_acquire);
		}
		bool HasReleaseFailure() const
		{
			return bReleaseFailure.load(std::memory_order_acquire);
		}

#if WITH_DEV_AUTOMATION_TESTS
		void SetSealedForTest(bool bInSealed);
		void SetReinstancingForTest(bool bInReinstancing);
		void SetForcePrimaryEnqueueFailureForTest(bool bForceFailure);
		void ClearReleaseFailureForTest();
#endif

	private:
		TQueue<FAnyStrongReleaseItem, EQueueMode::Mpsc> Pending;
		TQueue<FAnyStrongReleaseItem, EQueueMode::Mpsc> Quarantine;
		TUniquePtr<FAnyBoxedScriptStructReference> BoxedScriptStructReferences;
		FDelegateHandle BoxedPreCompileHandle;
		std::atomic<int32> LiveStrongRefs{0};
		std::atomic<int32> PendingStrongReleases{0};
		std::atomic<int32> LiveObjectStates{0};
		std::atomic<int32> ActiveReleaseProducers{0};
		std::atomic<int32> QuarantineStrongReleases{0};
		std::atomic<bool> bSealed{false};
		std::atomic<bool> bReinstancing{false};
		std::atomic<bool> bReleaseFailure{false};
		std::atomic<bool> bForcePrimaryEnqueueFailure{false};
		FTSTicker::FDelegateHandle ReleaseTickerHandle;
		bool bInitialized = false;
	};

	FAnyObjectRuntime& GetAnyObjectRuntime();
	void InitializeAnyObjectRuntime();
	bool ShutdownAnyObjectRuntime();
	void DrainAnyObjectReleases();
	bool IsAnyObjectRuntimeQuiescent();
	bool CanShutdownAnyObjectRuntime();

	/**
	 * Shared admission check for both object slots: runtime ready, declared
	 * class matches the token, and a non-null object satisfies the safe upcast.
	 */
	bool ValidateAnyObjectAdmission(
		const FTypeToken& Token,
		UClass* DeclaredClass,
		UObject* Object);

	bool ResolveAnyUObjectArgument(
		void* Input,
		int32 TypeId,
		FTypeToken& OutToken,
		UClass*& OutClass,
		UObject*& OutObject,
		FString& OutReason);
	bool ResolveAnyUObjectOutput(
		void* Output,
		int32 TypeId,
		FTypeToken& OutToken,
		UClass*& OutClass,
		UObject**& OutAddress,
		FString& OutReason);
	void SetAnyObjectFailureReason(FString* OutReason, const TCHAR* Reason);
}

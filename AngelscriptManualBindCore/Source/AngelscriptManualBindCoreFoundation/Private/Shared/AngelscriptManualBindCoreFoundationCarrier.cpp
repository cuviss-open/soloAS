// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationCarrier.h"
#include "Compat/SoloASRuntimeCompat.h"
#include "AngelscriptManualBindCoreFoundationCarrierPrivate.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"

#include "UObject/Class.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundationCarrier, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		FCarrierPairRuntime GCarrierRuntime;

		void SetCarrierReason(FString* OutReason, const TCHAR* Reason)
		{
			if (OutReason != nullptr)
			{
				*OutReason = Reason == nullptr ? TEXT("carrier-invalid") : Reason;
			}
		}

		bool HasRejectedObjectFlags(const UObject* Object)
		{
			return Object != nullptr && (Object->HasAnyFlags(
				RF_ClassDefaultObject | RF_ArchetypeObject | RF_BeginDestroyed
				| RF_FinishDestroyed) || Object->IsUnreachable());
		}

		bool IsUsableWorld(const UWorld* World)
		{
			return World != nullptr && ::IsValid(World)
				&& !HasRejectedObjectFlags(World)
				&& !World->bIsTearingDown
				&& !World->IsBeingCleanedUp()
				&& !SoloASBridge::Compat::IsWorldRetired(*World);
		}

		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> PinCarrierState(
			const TSharedPtr<void, ESPMode::ThreadSafe>& OpaqueState)
		{
			return OpaqueState.IsValid()
				? StaticCastSharedPtr<FCarrierPairState>(OpaqueState)
				: TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>();
		}

		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> PinCarrierState(
			const TWeakPtr<void, ESPMode::ThreadSafe>& OpaqueState)
		{
			TSharedPtr<void, ESPMode::ThreadSafe> Pinned = OpaqueState.Pin();
			return PinCarrierState(Pinned);
		}

	#if WITH_EDITOR
		bool FindReplacementByKey(
			const FCoreUObjectDelegates::FReplacementObjectMap& Map,
			const FObjectKey& Key,
			UObject*& OutOldObject,
			UObject*& OutNewObject)
		{
			for (const TPair<UObject*, UObject*>& Replacement : Map)
			{
				if (FObjectKey(Replacement.Key) == Key)
				{
					OutOldObject = Replacement.Key;
					OutNewObject = Replacement.Value;
					return true;
				}
			}
			return false;
		}
	#endif
	}

	FCarrierPairHandle::FCarrierPairHandle() = default;

	FCarrierPairHandle::FCarrierPairHandle(const FCarrierPairHandle& Other)
		: State(Other.State)
	{
	}

	FCarrierPairHandle::FCarrierPairHandle(FCarrierPairHandle&& Other) noexcept
		: State(MoveTemp(Other.State))
	{
	}

	FCarrierPairHandle& FCarrierPairHandle::operator=(const FCarrierPairHandle& Other)
	{
		if (this != &Other)
		{
			State = Other.State;
		}
		return *this;
	}

	FCarrierPairHandle& FCarrierPairHandle::operator=(FCarrierPairHandle&& Other) noexcept
	{
		if (this != &Other)
		{
			State = MoveTemp(Other.State);
		}
		return *this;
	}

	FCarrierPairHandle::~FCarrierPairHandle() = default;

	bool FCarrierPairHandle::IsValid() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() && Pinned->IsValid();
	}

	bool FCarrierPairHandle::IsCurrent() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() && Pinned->IsCurrent();
	}

	bool FCarrierPairHandle::IsInvalidated() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return !Pinned.IsValid() || Pinned->IsInvalidated();
	}

	bool FCarrierPairHandle::IsWorldInvalidated() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() && Pinned->IsWorldInvalidated();
	}

	bool FCarrierPairHandle::IsSealed() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() && Pinned->IsSealed();
	}

	uint64 FCarrierPairHandle::GetIdentity() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() ? Pinned->GetIdentity() : 0;
	}

	FName FCarrierPairHandle::GetFamily() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() ? Pinned->GetFamily() : NAME_None;
	}

	UObject* FCarrierPairHandle::GetCarrier() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() ? Pinned->GetCarrier() : nullptr;
	}

	UClass* FCarrierPairHandle::GetCarrierClass() const
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() ? Pinned->GetCarrierClass() : nullptr;
	}

	bool FCarrierPairHandle::Rebind(UObject* NewCarrier)
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() && Pinned->Rebind(NewCarrier);
	}

	bool FCarrierPairHandle::Invalidate()
	{
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> Pinned = PinCarrierState(State);
		return Pinned.IsValid() && Pinned->Invalidate();
	}

	FCarrierPairWeakHandle FCarrierPairHandle::GetWeak() const
	{
		return FCarrierPairWeakHandle(State);
	}

	FCarrierPairWeakHandle::FCarrierPairWeakHandle() = default;

	FCarrierPairWeakHandle::FCarrierPairWeakHandle(
		const TSharedPtr<void, ESPMode::ThreadSafe>& InState)
		: State(InState)
	{
	}

	FCarrierPairWeakHandle::FCarrierPairWeakHandle(const FCarrierPairWeakHandle& Other)
		: State(Other.State)
	{
	}

	FCarrierPairWeakHandle::FCarrierPairWeakHandle(FCarrierPairWeakHandle&& Other) noexcept
		: State(MoveTemp(Other.State))
	{
	}

	FCarrierPairWeakHandle& FCarrierPairWeakHandle::operator=(
		const FCarrierPairWeakHandle& Other)
	{
		if (this != &Other)
		{
			State = Other.State;
		}
		return *this;
	}

	FCarrierPairWeakHandle& FCarrierPairWeakHandle::operator=(
		FCarrierPairWeakHandle&& Other) noexcept
	{
		if (this != &Other)
		{
			State = MoveTemp(Other.State);
		}
		return *this;
	}

	FCarrierPairWeakHandle::~FCarrierPairWeakHandle() = default;

	bool FCarrierPairWeakHandle::IsValid() const
	{
		TSharedPtr<void, ESPMode::ThreadSafe> Pinned = State.Pin();
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> CarrierState = PinCarrierState(Pinned);
		return CarrierState.IsValid() && !CarrierState->IsInvalidated();
	}

	FCarrierPairHandle FCarrierPairWeakHandle::Pin() const
	{
		FCarrierPairHandle Result;
		Result.State = State.Pin();
		return Result;
	}

	void FCarrierPairWeakHandle::Reset()
	{
		State.Reset();
	}

	FCarrierPairState::FCarrierPairState(
		const FCarrierPairRegistration& Registration,
		uint64 InIdentity)
		: Family(Registration.Family)
		, Carrier(Registration.Carrier)
		, CarrierClass(Registration.CarrierClass)
		, World(Registration.World)
		, CarrierKey(Registration.Carrier)
		, CarrierClassKey(Registration.CarrierClass)
		, OpaqueState(Registration.OpaqueState)
		, OnInvalidated(Registration.OnInvalidated)
		, OnRebound(Registration.OnRebound)
		, DestroyOpaque(Registration.DestroyOpaqueState)
		, Identity(InIdentity)
		, FoundationEpoch(Registration.FoundationEpoch)
	{
	}

	FCarrierPairState::~FCarrierPairState()
	{
		DestroyOpaqueState();
		GetCarrierRuntime().OnStateDestroyed();
	}

	void FCarrierPairState::AddReferencedObjects(FReferenceCollector& Collector)
	{
		FScopeLock Lock(&Mutex);
		// These persistent TObjectPtr members are stable for the whole GC trace.
		// Do not inspect thread state or object validity here: the collector owns
		// the decision while object flags may be changing.
		Collector.AddReferencedObject(Carrier);
		Collector.AddReferencedObject(CarrierClass);
	}

	FString FCarrierPairState::GetReferencerName() const
	{
		return FString::Printf(
			TEXT("AngelscriptManualBindCoreFoundation.CarrierPair.%s.%llu"),
			*Family.ToString(),
			static_cast<unsigned long long>(Identity));
	}

	bool FCarrierPairState::IsValid() const
	{
		if (!IsInGameThread() || bInvalidated.load(std::memory_order_acquire))
		{
			return false;
		}
		FScopeLock Lock(&Mutex);
		const UObject* Object = Carrier.Get();
		return Object != nullptr && IsValidCarrier(const_cast<UObject*>(Object));
	}

	bool FCarrierPairState::IsCurrent() const
	{
		return IsValid() && GetCarrierRuntime().CanCreate()
			&& (FoundationEpoch == 0
				|| IsCurrentRuntimeEpoch(FRuntimeEpochToken{FoundationEpoch}))
			&& !bWorldInvalidated.load(std::memory_order_acquire);
	}

	bool FCarrierPairState::IsInvalidated() const
	{
		return bInvalidated.load(std::memory_order_acquire);
	}

	bool FCarrierPairState::IsWorldInvalidated() const
	{
		return bWorldInvalidated.load(std::memory_order_acquire);
	}

	bool FCarrierPairState::IsSealed() const
	{
		return GetCarrierRuntime().IsSealed();
	}

	UObject* FCarrierPairState::GetCarrier() const
	{
		if (!IsInGameThread() || bInvalidated.load(std::memory_order_acquire))
		{
			return nullptr;
		}
		FScopeLock Lock(&Mutex);
		UObject* Object = Carrier.Get();
		return Object != nullptr && !HasRejectedObjectFlags(Object) ? Object : nullptr;
	}

	UClass* FCarrierPairState::GetCarrierClass() const
	{
		if (!IsInGameThread() || bInvalidated.load(std::memory_order_acquire))
		{
			return nullptr;
		}
		FScopeLock Lock(&Mutex);
		return CarrierClass.Get();
	}

	FName FCarrierPairState::GetFamily() const
	{
		return Family;
	}

	bool FCarrierPairState::IsValidCarrier(UObject* Candidate) const
	{
		return IsInGameThread() && ::IsValid(Candidate)
			&& !HasRejectedObjectFlags(Candidate)
			&& CarrierClass != nullptr && Candidate->IsA(CarrierClass.Get());
	}

	bool FCarrierPairState::Rebind(
		UObject* NewCarrier,
		bool bFromReinstance,
		UClass* ReplacementClass)
	{
		if (!IsInGameThread() || bInvalidated.load(std::memory_order_acquire)
			|| (FoundationEpoch != 0
				&& !IsCurrentRuntimeEpoch(FRuntimeEpochToken{FoundationEpoch}))
				|| !bFromReinstance && !GetCarrierRuntime().CanCreate()
			|| bFromReinstance && (!GetCarrierRuntime().IsInitialized()
				|| GetCarrierRuntime().IsSealed()))
		{
			return false;
		}
		return RebindInternal(NewCarrier, bFromReinstance, ReplacementClass);
	}

	bool FCarrierPairState::RebindInternal(
		UObject* NewCarrier,
		bool bFromReinstance,
		UClass* ReplacementClass)
	{
		(void)bFromReinstance;
		const bool bReplacementValid = ReplacementClass != nullptr
			? ::IsValid(NewCarrier) && !HasRejectedObjectFlags(NewCarrier)
				&& NewCarrier->IsA(ReplacementClass)
			: IsValidCarrier(NewCarrier);
		if (!bReplacementValid)
		{
			return false;
		}
		UObject* OldCarrier = nullptr;
		FCarrierPairRebindCallback Callback = nullptr;
		void* CallbackState = nullptr;
		UWorld* PreviousWorld = nullptr;
		{
			FScopeLock Lock(&Mutex);
			if (bInvalidated.load(std::memory_order_acquire))
			{
				return false;
			}
			PreviousWorld = World.GetEvenIfUnreachable();
		}
		UWorld* ResolvedContext = NewCarrier->GetWorld();
		UWorld* EffectiveWorld = ResolvedContext != nullptr ? ResolvedContext : PreviousWorld;
		if (EffectiveWorld != nullptr
			&& (!IsUsableWorld(EffectiveWorld)
				|| GetCarrierRuntime().IsWorldCleaned(EffectiveWorld)))
		{
			return false;
		}
		{
			FScopeLock Lock(&Mutex);
			if (bInvalidated.load(std::memory_order_acquire))
			{
				return false;
			}
			OldCarrier = CarrierKey.ResolveObjectPtrEvenIfUnreachable();
			if (OldCarrier == nullptr)
			{
				OldCarrier = Carrier.Get();
			}
			Carrier = NewCarrier;
			CarrierKey = FObjectKey(NewCarrier);
			World = EffectiveWorld;
			if (ReplacementClass != nullptr)
			{
				CarrierClass = ReplacementClass;
				CarrierClassKey = FObjectKey(ReplacementClass);
			}
			Callback = OnRebound;
			CallbackState = OpaqueState;
		}
		if (Callback != nullptr)
		{
			Callback(CallbackState, OldCarrier, NewCarrier);
		}
		return true;
	}

	bool FCarrierPairState::Invalidate(bool bWorldCleanup)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		FCarrierPairInvalidateCallback Callback = nullptr;
		void* CallbackState = nullptr;
		{
			FScopeLock Lock(&Mutex);
			if (bInvalidated.exchange(true, std::memory_order_acq_rel))
			{
				return false;
			}
			if (bWorldCleanup)
			{
				bWorldInvalidated.store(true, std::memory_order_release);
			}
			Carrier = nullptr;
			Callback = OnInvalidated;
			CallbackState = OpaqueState;
		}
		if (Callback != nullptr)
		{
			Callback(CallbackState);
		}
		return true;
	}

	bool FCarrierPairState::MatchesCarrier(UObject* Candidate) const
	{
		if (!IsInGameThread() || Candidate == nullptr)
		{
			return false;
		}
		FScopeLock Lock(&Mutex);
		return !bInvalidated.load(std::memory_order_acquire) && Carrier.Get() == Candidate;
	}

	bool FCarrierPairState::MatchesWorld(UWorld* Candidate) const
	{
		if (!IsInGameThread() || Candidate == nullptr)
		{
			return false;
		}
		FScopeLock Lock(&Mutex);
		return !bInvalidated.load(std::memory_order_acquire) && World.Get() == Candidate;
	}

	UObject* FCarrierPairState::PeekCarrierForReinstance() const
	{
		if (!IsInGameThread())
		{
			return nullptr;
		}
		FScopeLock Lock(&Mutex);
		UObject* Object = CarrierKey.ResolveObjectPtrEvenIfUnreachable();
		return Object != nullptr ? Object : Carrier.Get();
	}

	UClass* FCarrierPairState::PeekCarrierClassForReinstance() const
	{
		FScopeLock Lock(&Mutex);
		UClass* Class = Cast<UClass>(CarrierClassKey.ResolveObjectPtrEvenIfUnreachable());
		return Class != nullptr ? Class : CarrierClass.Get();
	}

	FObjectKey FCarrierPairState::PeekCarrierKeyForReinstance() const
	{
		FScopeLock Lock(&Mutex);
		return CarrierKey;
	}

	FObjectKey FCarrierPairState::PeekCarrierClassKeyForReinstance() const
	{
		FScopeLock Lock(&Mutex);
		return CarrierClassKey;
	}

	void FCarrierPairState::DestroyOpaqueState()
	{
		if (bOpaqueDestroyed.exchange(true, std::memory_order_acq_rel))
		{
			return;
		}
		FCarrierPairDestroyCallback Callback = nullptr;
		void* CallbackState = nullptr;
		{
			FScopeLock Lock(&Mutex);
			Callback = DestroyOpaque;
			CallbackState = OpaqueState;
			OpaqueState = nullptr;
		}
		if (Callback != nullptr)
		{
			checkf(IsInGameThread(), TEXT("Carrier opaque state must be destroyed on the game thread"));
			Callback(CallbackState);
		}
	}

	void FCarrierPairDeleter::operator()(FCarrierPairState* State) const
	{
		if (State == nullptr)
		{
			return;
		}
		GetCarrierRuntime().EnqueueRelease(State);
	}

	FCarrierPairRuntime& GetCarrierRuntime()
	{
		return GCarrierRuntime;
	}

	void FCarrierPairRuntime::Initialize()
	{
		if (!IsInGameThread() || bInitialized)
		{
			return;
		}
		bSealed.store(false, std::memory_order_release);
		bReinstancing.store(false, std::memory_order_release);
		bCleanedWorldOverflow = false;
		WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddRaw(
			this, &FCarrierPairRuntime::HandleWorldCleanupDelegate);
#if WITH_EDITOR
		ObjectsReinstancedHandle = FCoreUObjectDelegates::OnObjectsReinstanced.AddRaw(
			this, &FCarrierPairRuntime::HandleObjectsReinstanced);
#endif
		ReleaseTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			TEXT("AngelscriptManualBindCoreFoundation.CarrierReleases"),
			0.0f,
			[this](float)
			{
				DrainReleases();
				return bInitialized;
			});
		bInitialized = true;
	}

	void FCarrierPairRuntime::HandleWorldCleanupDelegate(
		UWorld* World,
		bool bSessionEnded,
		bool bCleanupResources)
	{
		(void)bSessionEnded;
		(void)bCleanupResources;
		HandleWorldCleanup(World);
	}

	void FCarrierPairRuntime::Seal()
	{
		if (IsInGameThread())
		{
			bSealed.store(true, std::memory_order_release);
		}
	}

	bool FCarrierPairRuntime::Shutdown()
	{
		if (!IsInGameThread() || !bInitialized)
		{
			return false;
		}
		Seal();
		RemoveDelegates();
		InvalidateAll(false);
		DrainReleases();
		if (!CanShutdown())
		{
			return false;
		}
		if (ReleaseTickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(ReleaseTickerHandle);
			ReleaseTickerHandle.Reset();
		}
		{
			FScopeLock Lock(&RegistryMutex);
			Registry.Reset();
			CleanedWorlds.Reset();
		}
		bReinstancing.store(false, std::memory_order_release);
		bCleanedWorldOverflow = false;
		bInitialized = false;
		return true;
	}

	bool FCarrierPairRuntime::CanCreate() const
	{
		return IsInGameThread() && bInitialized
			&& !bSealed.load(std::memory_order_acquire)
			&& !bReinstancing.load(std::memory_order_acquire);
	}

	FCarrierPairHandle FCarrierPairRuntime::Create(
		const FCarrierPairRegistration& Registration,
		FString* OutReason)
	{
		if (OutReason != nullptr)
		{
			OutReason->Reset();
		}
		FCarrierPairHandle Result;
		if (!IsInGameThread())
		{
			SetCarrierReason(OutReason, TEXT("carrier-off-thread"));
			return Result;
		}
		if (!CanCreate())
		{
			SetCarrierReason(OutReason, TEXT("carrier-runtime-not-ready"));
			return Result;
		}
		const uint64 CurrentFoundationEpoch = GetRuntimeEpoch();
		if (Registration.FoundationEpoch != 0 && CurrentFoundationEpoch == 0)
		{
			SetCarrierReason(OutReason, TEXT("carrier-foundation-epoch-not-ready"));
			return Result;
		}
		if (Registration.FoundationEpoch != 0
			&& Registration.FoundationEpoch != CurrentFoundationEpoch)
		{
			SetCarrierReason(OutReason, TEXT("carrier-registration-stale-epoch"));
			return Result;
		}
		if (Registration.Family.IsNone() || Registration.Carrier == nullptr
			|| !::IsValid(Registration.Carrier) || HasRejectedObjectFlags(Registration.Carrier))
		{
			SetCarrierReason(OutReason, TEXT("carrier-registration-invalid-object"));
			return Result;
		}
		if (Registration.OpaqueState != nullptr && Registration.DestroyOpaqueState == nullptr)
		{
			SetCarrierReason(OutReason, TEXT("carrier-registration-missing-opaque-destroy"));
			return Result;
		}
		UClass* CarrierClass = Registration.CarrierClass != nullptr
			? Registration.CarrierClass
			: Registration.Carrier->GetClass();
		if (CarrierClass == nullptr || !Registration.Carrier->IsA(CarrierClass))
		{
			SetCarrierReason(OutReason, TEXT("carrier-registration-class-mismatch"));
			return Result;
		}
		UWorld* World = Registration.World != nullptr
			? Registration.World
			: Registration.Carrier->GetWorld();
		if (World != nullptr && (!IsUsableWorld(World) || IsWorldCleaned(World)))
		{
			SetCarrierReason(OutReason, TEXT("carrier-registration-invalid-world"));
			return Result;
		}
		FCarrierPairRegistration Normalized = Registration;
		Normalized.CarrierClass = CarrierClass;
		Normalized.World = World;
		Normalized.FoundationEpoch = CurrentFoundationEpoch;
		TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> NewState = MakeShareable(
			new FCarrierPairState(Normalized, NextIdentity++), FCarrierPairDeleter());
		if (!NewState.IsValid())
		{
			SetCarrierReason(OutReason, TEXT("carrier-registration-allocation-failed"));
			return Result;
		}
		MarkStateCreated(NewState);
		Result.State = StaticCastSharedPtr<void>(NewState);
		return Result;
	}

	int32 FCarrierPairRuntime::InvalidateCarrier(UObject* CarrierObject)
	{
		if (!IsInGameThread() || CarrierObject == nullptr)
		{
			return 0;
		}
		TArray<TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>> States;
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
			for (const TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>& WeakState : Registry)
			{
				if (TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> State = WeakState.Pin())
				{
					States.Add(MoveTemp(State));
				}
			}
		}
		int32 InvalidatedCount = 0;
		for (const TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>& State : States)
		{
			if (State->MatchesCarrier(CarrierObject) && State->Invalidate())
			{
				++InvalidatedCount;
			}
		}
		return InvalidatedCount;
	}

	void FCarrierPairRuntime::HandleWorldCleanup(UWorld* World)
	{
		if (!IsInGameThread() || World == nullptr)
		{
			return;
		}
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
			bool bAlreadyRecorded = false;
			for (const TWeakObjectPtr<UWorld>& CleanedWorld : CleanedWorlds)
			{
				if (CleanedWorld.GetEvenIfUnreachable() == World)
				{
					bAlreadyRecorded = true;
					break;
				}
			}
			if (!bAlreadyRecorded)
			{
				if (CleanedWorlds.Num() >= MaxCleanedWorlds)
				{
					// Keep every retained record and fail closed rather than evicting
					// an old world and accidentally permitting pair recreation.
					bCleanedWorldOverflow = true;
				}
				else
				{
					CleanedWorlds.Add(TWeakObjectPtr<UWorld>(World));
				}
			}
		}
		TArray<TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>> States;
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
			for (const TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>& WeakState : Registry)
			{
				if (TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> State = WeakState.Pin())
				{
					States.Add(MoveTemp(State));
				}
			}
		}
		for (const TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>& State : States)
		{
			if (State->MatchesWorld(World))
			{
				State->Invalidate(true);
			}
		}
	}

	#if WITH_EDITOR
	void FCarrierPairRuntime::HandleObjectsReinstanced(
		const FCoreUObjectDelegates::FReplacementObjectMap& Map)
	{
		if (!IsInGameThread())
		{
			return;
		}
		bReinstancing.store(true, std::memory_order_release);
		TArray<TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>> States;
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
			for (const TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>& WeakState : Registry)
			{
				if (TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> State = WeakState.Pin())
				{
					States.Add(MoveTemp(State));
				}
			}
		}
		for (const TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>& State : States)
		{
			const FObjectKey CarrierKey = State->PeekCarrierKeyForReinstance();
			const FObjectKey CarrierClassKey = State->PeekCarrierClassKeyForReinstance();
			UObject* OldCarrier = nullptr;
			UObject* NewCarrier = nullptr;
			UObject* OldClassObject = nullptr;
			UObject* NewClassObject = nullptr;
			const bool bObjectHit = FindReplacementByKey(
				Map, CarrierKey, OldCarrier, NewCarrier);
			const bool bClassHit = FindReplacementByKey(
				Map, CarrierClassKey, OldClassObject, NewClassObject);
			if (!bObjectHit && !bClassHit)
			{
				continue;
			}

			UClass* OldClass = bClassHit
				? Cast<UClass>(OldClassObject)
				: State->PeekCarrierClassForReinstance();
			UClass* ExpectedClass = OldClass;
			if (bClassHit)
			{
				ExpectedClass = Cast<UClass>(NewClassObject);
			}
			const bool bMappedClassCompatible = !bClassHit
				|| (OldClass != nullptr && ExpectedClass != nullptr
					&& ExpectedClass->IsChildOf(OldClass));
			const bool bClassMatches = NewCarrier != nullptr && ExpectedClass != nullptr
				&& ::IsValid(NewCarrier) && !HasRejectedObjectFlags(NewCarrier)
				&& NewCarrier->IsA(ExpectedClass)
				&& bMappedClassCompatible;
			if (bClassMatches && State->Rebind(NewCarrier, true, ExpectedClass))
			{
				continue;
			}
			State->Invalidate();
		}
		bReinstancing.store(false, std::memory_order_release);
	}
	#endif

	void FCarrierPairRuntime::EnqueueRelease(FCarrierPairState* State)
	{
		if (State == nullptr)
		{
			return;
		}
		if (IsInGameThread())
		{
			delete State;
			return;
		}
		ActiveReleaseProducers.fetch_add(1, std::memory_order_acq_rel);
		PendingReleases.fetch_add(1, std::memory_order_acq_rel);
		const bool bEnqueued = Pending.Enqueue(FCarrierReleaseItem(State));
		if (!bEnqueued)
		{
			QuarantineReleases.fetch_add(1, std::memory_order_acq_rel);
			if (!Quarantine.Enqueue(FCarrierReleaseItem(State)))
			{
				checkf(false, TEXT("Carrier release queues rejected the owning state"));
			}
		}
		ActiveReleaseProducers.fetch_sub(1, std::memory_order_acq_rel);
	}

	void FCarrierPairRuntime::DrainReleases()
	{
		if (!IsInGameThread())
		{
			return;
		}
		FCarrierReleaseItem Item;
		while (Pending.Dequeue(Item))
		{
			FCarrierPairState* State = Item.State;
			Item.State = nullptr;
			delete State;
			PendingReleases.fetch_sub(1, std::memory_order_acq_rel);
		}
		while (Quarantine.Dequeue(Item))
		{
			FCarrierPairState* State = Item.State;
			Item.State = nullptr;
			delete State;
			QuarantineReleases.fetch_sub(1, std::memory_order_acq_rel);
			PendingReleases.fetch_sub(1, std::memory_order_acq_rel);
		}
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
		}
	}

	void FCarrierPairRuntime::OnStateDestroyed()
	{
		LivePairs.fetch_sub(1, std::memory_order_acq_rel);
	}

	bool FCarrierPairRuntime::IsQuiescent() const
	{
		return LivePairs.load(std::memory_order_acquire) == 0
			&& ActiveReleaseProducers.load(std::memory_order_acquire) == 0
			&& PendingReleases.load(std::memory_order_acquire) == 0;
	}

	bool FCarrierPairRuntime::CanShutdown() const
	{
		if (!IsInGameThread() || !bInitialized || !IsSealed() || !IsQuiescent())
		{
			return false;
		}
		FScopeLock Lock(&RegistryMutex);
		PruneLifecycleRecordsLocked();
		for (const TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>& WeakState : Registry)
		{
			if (WeakState.IsValid())
			{
				return false;
			}
		}
		return QuarantineReleases.load(std::memory_order_acquire) == 0;
	}

	void FCarrierPairRuntime::RemoveDelegates()
	{
		if (WorldCleanupHandle.IsValid())
		{
			FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
			WorldCleanupHandle.Reset();
		}
#if WITH_EDITOR
		if (ObjectsReinstancedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnObjectsReinstanced.Remove(ObjectsReinstancedHandle);
			ObjectsReinstancedHandle.Reset();
		}
#endif
	}

	void FCarrierPairRuntime::InvalidateAll(bool bWorldCleanup)
	{
		TArray<TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>> States;
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
			for (const TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>& WeakState : Registry)
			{
				if (TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe> State = WeakState.Pin())
				{
					States.Add(MoveTemp(State));
				}
			}
		}
		for (const TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>& State : States)
		{
			State->Invalidate(bWorldCleanup);
		}
	}

	bool FCarrierPairRuntime::IsWorldCleaned(UWorld* World) const
	{
		if (World == nullptr)
		{
			return false;
		}
		FScopeLock Lock(&RegistryMutex);
		PruneLifecycleRecordsLocked();
		if (bCleanedWorldOverflow)
		{
			return true;
		}
		for (const TWeakObjectPtr<UWorld>& CleanedWorld : CleanedWorlds)
		{
			if (CleanedWorld.GetEvenIfUnreachable() == World)
			{
				return true;
			}
		}
		return false;
	}

	void FCarrierPairRuntime::MarkStateCreated(
		const TSharedPtr<FCarrierPairState, ESPMode::ThreadSafe>& State)
	{
		if (State.IsValid() && IsInGameThread() && bInitialized)
		{
			FScopeLock Lock(&RegistryMutex);
			PruneLifecycleRecordsLocked();
			Registry.Add(State);
			LivePairs.fetch_add(1, std::memory_order_acq_rel);
		}
	}

	void FCarrierPairRuntime::PruneLifecycleRecordsLocked() const
	{
		Registry.RemoveAll(
			[](const TWeakPtr<FCarrierPairState, ESPMode::ThreadSafe>& WeakState)
			{
				return !WeakState.IsValid();
			});
		CleanedWorlds.RemoveAll(
			[](const TWeakObjectPtr<UWorld>& CleanedWorld)
			{
				return CleanedWorld.GetEvenIfUnreachable() == nullptr;
			});
	}

	FCarrierPairHandle CreateCarrierPair(
		const FCarrierPairRegistration& Registration,
		FString* OutReason)
	{
		return GetCarrierRuntime().Create(Registration, OutReason);
	}

	int32 InvalidateCarrierPairs(UObject* Carrier)
	{
		return GetCarrierRuntime().InvalidateCarrier(Carrier);
	}

	void InitializeCarrierRuntime()
	{
		GetCarrierRuntime().Initialize();
	}

	void SealCarrierRuntime()
	{
		GetCarrierRuntime().Seal();
	}

	bool ShutdownCarrierRuntime()
	{
		return GetCarrierRuntime().Shutdown();
	}

	void DrainCarrierReleases()
	{
		GetCarrierRuntime().DrainReleases();
	}

	bool IsCarrierRuntimeQuiescent()
	{
		return GetCarrierRuntime().IsQuiescent();
	}

	bool CanShutdownCarrierRuntime()
	{
		return GetCarrierRuntime().CanShutdown();
	}

	bool IsCarrierRuntimeSealed()
	{
		return GetCarrierRuntime().IsSealed();
	}

	void HandleCarrierWorldCleanup(UWorld* World)
	{
		GetCarrierRuntime().HandleWorldCleanup(World);
	}

	#if WITH_EDITOR
	void HandleCarrierObjectsReinstanced(
		const TMap<UObject*, UObject*>& ReplacementMap)
	{
		GetCarrierRuntime().HandleObjectsReinstanced(ReplacementMap);
	}
	#endif

	int32 GetLiveCarrierPairCount()
	{
		return GetCarrierRuntime().GetLivePairCount();
	}

	int32 GetPendingCarrierReleases()
	{
		return GetCarrierRuntime().GetPendingReleases();
	}

	int32 GetActiveCarrierReleaseProducers()
	{
		return GetCarrierRuntime().GetActiveReleaseProducers();
	}

#if WITH_DEV_AUTOMATION_TESTS
	void SetCarrierRuntimeSealedForTest(bool bSealed)
	{
		GetCarrierRuntime().SetSealedForTest(bSealed);
	}

	void SetCarrierReinstancingForTest(bool bReinstancing)
	{
		GetCarrierRuntime().SetReinstancingForTest(bReinstancing);
	}

	bool IsCarrierRuntimeRegisteredForTest()
	{
		return GetCarrierRuntime().IsInitialized();
	}

	bool IsCarrierRuntimeStoppedForTest()
	{
		return GetCarrierRuntime().IsStoppedForTest();
	}
#endif
}

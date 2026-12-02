// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationOperations.h"

#include "AngelscriptManualBindCoreFoundationOperationsPrivate.h"

#include "AngelscriptInclude.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundationOperations, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		std::atomic<int32> GLiveOwnerCount{0};
		std::atomic<bool> GOperationsSealed{false};

		/**
		 * Engine-lifetime operation cache keyed by Runtime type id. Entries are
		 * never freed: erased owner deleters may release on any thread after the
		 * game thread has moved on, so the map storage must outlive every owner.
		 * When an epoch transition rebuilds an entry, the stale entry is leaked
		 * for the same reason. Writes happen on the game thread only; the
		 * critical section guards concurrent deleter reads.
		 */
		FCriticalSection GOpsCriticalSection;
		TMap<int32, FTypeOperationState*> GOpsByTypeId;

#if !UE_BUILD_SHIPPING
		// Development diagnostic: live operation owner counts by type id, dumped
		// at module shutdown when the live-owner gate trips.
		FCriticalSection GLeakDiagCriticalSection;
		TMap<int32, int32> GLiveOwnersByTypeId;

		void TrackOwnerAllocated(int32 TypeId)
		{
			FScopeLock Lock(&GLeakDiagCriticalSection);
			GLiveOwnersByTypeId.FindOrAdd(TypeId) += 1;
		}

		void TrackOwnerReleased(int32 TypeId)
		{
			FScopeLock Lock(&GLeakDiagCriticalSection);
			if (int32* Count = GLiveOwnersByTypeId.Find(TypeId))
			{
				*Count -= 1;
				if (*Count <= 0)
				{
					GLiveOwnersByTypeId.Remove(TypeId);
				}
			}
		}
#else
		void TrackOwnerAllocated(int32) {}
		void TrackOwnerReleased(int32) {}
#endif

		bool IsAligned(const void* Address, int32 Alignment)
		{
			return Address != nullptr && Alignment > 0
				&& (reinterpret_cast<UPTRINT>(Address) % static_cast<UPTRINT>(Alignment)) == 0;
		}

		bool IsActive(const FTypeOperationState* State)
		{
			return State != nullptr && State->IsLifecycleComplete()
				&& !GOperationsSealed.load(std::memory_order_acquire)
				&& IsInGameThread()
				&& State->Epoch == GetRuntimeEpochLow();
		}

		FTypeOperationState* FindTypeOperations(int32 TypeId)
		{
			FScopeLock Lock(&GOpsCriticalSection);
			FTypeOperationState* const* Entry = GOpsByTypeId.Find(TypeId);
			return Entry != nullptr ? *Entry : nullptr;
		}

		FTypeOperationState* BuildTypeOperationState(int32 TypeId, uint32 Epoch)
		{
			if (TypeId < 0 || TypeId == asTYPEID_VOID || Epoch == 0 || !IsInGameThread())
			{
				return nullptr;
			}
			FTypeSnapshot TypeSnapshot;
			if (!ResolveTypeById(TypeId, TypeSnapshot)
				|| TypeSnapshot.Status != EFoundationQueryStatus::Ready)
			{
				return nullptr;
			}
			FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
			if (!Usage.Type.IsValid())
			{
				return nullptr;
			}
			const int32 ValueSize = Usage.GetValueSize();
			const int32 ValueAlignment = Usage.GetValueAlignment();
			const bool bCanConstruct = Usage.CanConstruct();
			const bool bCanDestruct = Usage.CanDestruct();
			const bool bCanCopy = Usage.CanCopy();
			if (ValueSize <= 0 || ValueAlignment <= 0 || !bCanConstruct || !bCanDestruct)
			{
				return nullptr;
			}

			FTypeOperationState* State = new FTypeOperationState();
			State->Usage = MoveTemp(Usage);
			State->TypeId = TypeId;
			State->Epoch = Epoch;
			State->ValueSize = ValueSize;
			State->ValueAlignment = ValueAlignment;
			State->bCanConstruct = bCanConstruct;
			State->bNeedConstruct = State->Usage.NeedConstruct();
			State->bCanCopy = bCanCopy;
			State->bNeedCopy = State->Usage.NeedCopy();
			State->bCanDestruct = bCanDestruct;
			State->bNeedDestruct = State->Usage.NeedDestruct();
			if (!State->IsLifecycleComplete())
			{
				delete State;
				return nullptr;
			}
			return State;
		}

		void* AllocateRawValue(
			const FTypeOperationState* State,
			const void* Source)
		{
			if (!IsActive(State) || (Source != nullptr && !State->IsCopyComplete()))
			{
				return nullptr;
			}
			void* Address = FMemory::Malloc(State->ValueSize, State->ValueAlignment);
			if (Address == nullptr || !IsAligned(Address, State->ValueAlignment))
			{
				FMemory::Free(Address);
				return nullptr;
			}
			FMemory::Memzero(Address, State->ValueSize);
			State->ConstructValue(Address);
			if (Source != nullptr && !State->CopyValue(Source, Address))
			{
				State->DestructValue(Address);
				FMemory::Free(Address);
				return nullptr;
			}
			GLiveOwnerCount.fetch_add(1, std::memory_order_acq_rel);
			TrackOwnerAllocated(State->TypeId);
			return Address;
		}

		TSharedPtr<void, ESPMode::ThreadSafe> AllocateOwner(
			const FTypeOperationState* State,
			const void* Source)
		{
			void* Address = AllocateRawValue(State, Source);
			if (Address == nullptr)
			{
				return TSharedPtr<void, ESPMode::ThreadSafe>();
			}
			return MakeShareable(Address,
				[State](void* Value)
				{
					// The captured entry is engine-lifetime and never freed, so
					// this deleter stays valid on any thread and across epochs,
					// matching the semantics of the erased owner it replaces.
					if (Value != nullptr)
					{
						State->DestructValue(Value);
						FMemory::Free(Value);
						GLiveOwnerCount.fetch_sub(1, std::memory_order_acq_rel);
						TrackOwnerReleased(State->TypeId);
					}
				});
		}

		const FTypeOperationState* GetHandleState(const FTypeOperationHandle& Handle)
		{
			if (!Handle.IsValid())
			{
				return nullptr;
			}
			const FTypeOperationState* State = FindTypeOperations(Handle.GetTypeId());
			return State != nullptr && State->Epoch == Handle.GetEpoch() ? State : nullptr;
		}

	}

	void SetTypeOperationIdentity(FTypeOperationHandle& Handle, int32 InTypeId, uint32 InEpoch)
	{
		Handle.TypeId = InTypeId;
		Handle.Epoch = InEpoch;
	}

	const FTypeOperationState* GetTypeOperationState(const FTypeOperationHandle& Handle)
	{
		return GetHandleState(Handle);
	}

	const FTypeOperationState* ResolveTypeOperations(int32 TypeId, uint32 Epoch)
	{
		if (TypeId < 0 || Epoch == 0 || !IsInGameThread())
		{
			return nullptr;
		}
		{
			FScopeLock Lock(&GOpsCriticalSection);
			if (FTypeOperationState* const* Existing = GOpsByTypeId.Find(TypeId))
			{
				if ((*Existing)->Epoch == Epoch)
				{
					return *Existing;
				}
			}
		}
		FTypeOperationState* State = BuildTypeOperationState(TypeId, Epoch);
		if (State == nullptr)
		{
			return nullptr;
		}
		FScopeLock Lock(&GOpsCriticalSection);
		if (FTypeOperationState* const* Existing = GOpsByTypeId.Find(TypeId))
		{
			if ((*Existing)->Epoch == Epoch)
			{
				delete State;
				return *Existing;
			}
			// The replaced entry is deliberately leaked; see GOpsByTypeId.
		}
		GOpsByTypeId.Add(TypeId, State);
		return State;
	}

	void DestroyErasedValue(int32 TypeId, uint32 Epoch, void* Address)
	{
		if (Address == nullptr)
		{
			return;
		}
		const FTypeOperationState* State = FindTypeOperations(TypeId);
		if (State == nullptr || State->Epoch != Epoch)
		{
			// Fail-soft: the owning type died with its epoch; abandon the payload
			// destructor instead of running it against a rebuilt type layout, but
			// always release the shell allocation and the owner accounting.
			UE_LOG(LogAngelscriptAutoBindFoundationOperations, Verbose,
				TEXT("erased value abandoned for stale type id %d"), TypeId);
		}
		else
		{
			State->DestructValue(Address);
		}
		FMemory::Free(Address);
		GLiveOwnerCount.fetch_sub(1, std::memory_order_acq_rel);
		TrackOwnerReleased(TypeId);
	}

	bool AcquireTypeOperations(
		const FTypeToken& Token,
		FTypeOperationHandle& OutHandle,
		FTypeOperationsSnapshot& OutSnapshot)
	{
		OutHandle = FTypeOperationHandle();
		OutSnapshot = FTypeOperationsSnapshot();
		if (!IsInGameThread())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			return false;
		}
		if (!Token.IsValid())
		{
			OutSnapshot.Status = EFoundationQueryStatus::Invalid;
			return false;
		}
		const uint64 CurrentEpoch = GetRuntimeEpoch();
		if (CurrentEpoch == 0)
		{
			OutSnapshot.Status = EFoundationQueryStatus::RuntimeNotReady;
			return false;
		}
		if (Token.Epoch != GetRuntimeEpochLow())
		{
			OutSnapshot.Status = EFoundationQueryStatus::StaleEpoch;
			OutSnapshot.Token = Token;
			return false;
		}
		if (GOperationsSealed.load(std::memory_order_acquire))
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			return false;
		}
		if (Token.TypeId == asTYPEID_VOID)
		{
			OutSnapshot.Status = EFoundationQueryStatus::Unsupported;
			return false;
		}

		const FTypeOperationState* State = ResolveTypeOperations(Token.TypeId, Token.Epoch);
		if (State == nullptr)
		{
			FTypeSnapshot TypeSnapshot;
			ResolveTypeById(Token.TypeId, TypeSnapshot);
			OutSnapshot.Status = TypeSnapshot.Status == EFoundationQueryStatus::Ready
				? EFoundationQueryStatus::Unsupported
				: TypeSnapshot.Status;
			OutSnapshot.Token = TypeSnapshot.Token;
			return false;
		}

		OutSnapshot.Status = EFoundationQueryStatus::Ready;
		OutSnapshot.Token = Token;
		OutSnapshot.Epoch = State->Epoch;
		OutSnapshot.ValueSize = State->ValueSize;
		OutSnapshot.ValueAlignment = State->ValueAlignment;
		OutSnapshot.bCanConstruct = State->bCanConstruct;
		OutSnapshot.bNeedConstruct = State->bNeedConstruct;
		OutSnapshot.bCanCopy = State->bCanCopy;
		OutSnapshot.bNeedCopy = State->bNeedCopy;
		OutSnapshot.bCanDestruct = State->bCanDestruct;
		OutSnapshot.bNeedDestruct = State->bNeedDestruct;
		SetTypeOperationIdentity(OutHandle, Token.TypeId, Token.Epoch);
		return true;
	}

	bool IsTypeOperationCurrent(const FTypeOperationHandle& Handle)
	{
		return IsActive(GetHandleState(Handle));
	}

	bool IsTypeOperationForToken(
		const FTypeOperationHandle& Handle,
		const FTypeToken& Token)
	{
		const FTypeOperationState* State = GetHandleState(Handle);
		return IsActive(State) && Token.IsValid()
			&& Handle.GetTypeId() == Token.TypeId && Handle.GetEpoch() == Token.Epoch;
	}

	bool Construct(const FTypeOperationHandle& Handle, void* Destination)
	{
		const FTypeOperationState* State = GetHandleState(Handle);
		if (!IsActive(State) || !IsAligned(Destination, State->ValueAlignment))
		{
			return false;
		}
		State->ConstructValue(Destination);
		return true;
	}

	bool CopyConstruct(const FTypeOperationHandle& Handle, const void* Source, void* Destination)
	{
		const FTypeOperationState* State = GetHandleState(Handle);
		if (!IsActive(State) || !State->IsCopyComplete() || Source == Destination
			|| !IsAligned(Source, State->ValueAlignment)
			|| !IsAligned(Destination, State->ValueAlignment))
		{
			return false;
		}
		State->ConstructValue(Destination);
		if (!State->CopyValue(Source, Destination))
		{
			State->DestructValue(Destination);
			return false;
		}
		return true;
	}

	bool Destruct(const FTypeOperationHandle& Handle, void* Address)
	{
		const FTypeOperationState* State = GetHandleState(Handle);
		if (!IsActive(State) || !IsAligned(Address, State->ValueAlignment))
		{
			return false;
		}
		State->DestructValue(Address);
		return true;
	}

	TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedDefault(const FTypeOperationHandle& Handle)
	{
		return AllocateOwner(GetHandleState(Handle), nullptr);
	}

	TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedCopy(
		const FTypeOperationHandle& Handle,
		const void* Source)
	{
		const FTypeOperationState* State = GetHandleState(Handle);
		if (!IsActive(State) || !State->IsCopyComplete()
			|| !IsAligned(Source, State->ValueAlignment))
		{
			return TSharedPtr<void, ESPMode::ThreadSafe>();
		}
		return AllocateOwner(State, Source);
	}

	TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedValueDefault(int32 TypeId, uint32 Epoch)
	{
		const FTypeOperationState* State = FindTypeOperations(TypeId);
		if (State == nullptr || State->Epoch != Epoch)
		{
			return TSharedPtr<void, ESPMode::ThreadSafe>();
		}
		return AllocateOwner(State, nullptr);
	}

	TSharedPtr<void, ESPMode::ThreadSafe> MakeSharedValueCopy(
		int32 TypeId,
		uint32 Epoch,
		const void* Source)
	{
		const FTypeOperationState* State = FindTypeOperations(TypeId);
		if (State == nullptr || State->Epoch != Epoch || !IsActive(State)
			|| !State->IsCopyComplete() || !IsAligned(Source, State->ValueAlignment))
		{
			return TSharedPtr<void, ESPMode::ThreadSafe>();
		}
		return AllocateOwner(State, Source);
	}

	void* CreateUniqueValueDefault(int32 TypeId, uint32 Epoch)
	{
		const FTypeOperationState* State = FindTypeOperations(TypeId);
		if (State == nullptr || State->Epoch != Epoch)
		{
			return nullptr;
		}
		return AllocateRawValue(State, nullptr);
	}

	void* CreateUniqueValueCopy(int32 TypeId, uint32 Epoch, const void* Source)
	{
		const FTypeOperationState* State = FindTypeOperations(TypeId);
		if (State == nullptr || State->Epoch != Epoch || Source == nullptr
			|| !IsAligned(Source, State->ValueAlignment))
		{
			return nullptr;
		}
		return AllocateRawValue(State, Source);
	}

	int32 GetLiveOperationOwnerCount()
	{
		return GLiveOwnerCount.load(std::memory_order_acquire);
	}

	FString GetLiveOperationOwnerBreakdown()
	{
#if !UE_BUILD_SHIPPING
		FScopeLock Lock(&GLeakDiagCriticalSection);
		TArray<FString> Parts;
		for (const TPair<int32, int32>& Pair : GLiveOwnersByTypeId)
		{
			FString TypeName = FAngelscriptTypeUsage::FromTypeId(Pair.Key).GetFriendlyTypeName();
			if (TypeName.IsEmpty())
			{
				TypeName = TEXT("<unresolved>");
			}
			Parts.Add(FString::Printf(TEXT("%s(TypeId=%d)x%d"), *TypeName, Pair.Key, Pair.Value));
		}
		return FString::Join(Parts, TEXT(", "));
#else
		return FString();
#endif
	}

	void SealTypeOperations()
	{
		GOperationsSealed.store(true, std::memory_order_release);
	}

	void InitializeTypeOperations()
	{
		GOperationsSealed.store(false, std::memory_order_release);
	}
}

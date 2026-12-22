// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationPointers.h"
#include "AngelscriptManualBindCoreFoundationOperationsPrivate.h"
#include "AngelscriptManager.h"

#include "Misc/ScopeLock.h"
#include "UObject/Class.h"

namespace AngelscriptAutoBind::Foundation
{
	bool ValidatePointerTagWire(const FPointerTagWire& Wire)
	{
		return Wire.Session != 0 && Wire.Capability != 0 && Wire.Epoch != 0;
	}

	bool MakePointerTagAttachment(
		const FPointerTagWire& Wire,
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>& OutAttachment)
	{
		OutAttachment.Reset();
		if (!ValidatePointerTagWire(Wire))
		{
			return false;
		}
		TSharedPtr<FPointerTagAttachment, ESPMode::ThreadSafe> MutableAttachment =
			MakeShared<FPointerTagAttachment, ESPMode::ThreadSafe>();
		MutableAttachment->Session = Wire.Session;
		MutableAttachment->Capability = Wire.Capability;
		MutableAttachment->Epoch = Wire.Epoch;
		OutAttachment = MoveTemp(MutableAttachment);
		return OutAttachment.IsValid();
	}

	bool MakePointerTagSnapshot(
		const TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>& Attachment,
		FPointerTagSnapshot& OutSnapshot)
	{
		OutSnapshot = FPointerTagSnapshot();
		if (!Attachment.IsValid())
		{
			return false;
		}
		FPointerTagWire Wire;
		Wire.Session = Attachment->Session;
		Wire.Capability = Attachment->Capability;
		Wire.Epoch = Attachment->Epoch;
		if (!ValidatePointerTagWire(Wire))
		{
			return false;
		}
		OutSnapshot.Wire = MoveTemp(Wire);
		OutSnapshot.bWellFormed = true;
		return true;
	}

	bool FPointerLeaseState::IsCurrent() const
	{
		if (!IsInGameThread() || bInvalidated.load(std::memory_order_acquire))
		{
			return false;
		}
		const void* CurrentAddress = Address.load(std::memory_order_acquire);
		const uint32 CurrentEpoch = Epoch.load(std::memory_order_acquire);
		const uint32 CurrentGeneration = Generation.load(std::memory_order_acquire);
		// Recheck after loading the state so an invalidation racing this read
		// cannot be reported as current after the invalidation linearizes.
		return !bInvalidated.load(std::memory_order_acquire)
			&& CurrentAddress != nullptr && CurrentEpoch != 0 && TypeId >= 0
			&& CurrentGeneration != 0
			&& CurrentEpoch == GetRuntimeEpochLow();
	}

	void FPointerLeaseState::Invalidate()
	{
		bInvalidated.store(true, std::memory_order_release);
		Address.store(nullptr, std::memory_order_release);
		Generation.fetch_add(1, std::memory_order_acq_rel);
		FScopeLock Lock(&TagMutex);
		TagAttachment.Reset();
	}

	bool FPointerLeaseState::AttachValidatedPointerTag(const FPointerTagWire& Wire)
	{
		if (!IsInGameThread() || Wire.Epoch != GetRuntimeEpoch())
		{
			return false;
		}
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe> NewAttachment;
		if (!MakePointerTagAttachment(Wire, NewAttachment))
		{
			return false;
		}
		FScopeLock Lock(&TagMutex);
		if (!IsCurrent())
		{
			return false;
		}
		TagAttachment = MoveTemp(NewAttachment);
		if (!IsCurrent())
		{
			TagAttachment.Reset();
			return false;
		}
		return true;
	}

	bool FPointerLeaseState::GetPointerTag(FPointerTagSnapshot& OutSnapshot) const
	{
		OutSnapshot = FPointerTagSnapshot();
		if (!IsInGameThread())
		{
			return false;
		}
		FScopeLock Lock(&TagMutex);
		if (!IsCurrent())
		{
			return false;
		}
		const TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe> Attachment = TagAttachment;
		if (!MakePointerTagSnapshot(Attachment, OutSnapshot) || !IsCurrent())
		{
			OutSnapshot = FPointerTagSnapshot();
			return false;
		}
		return OutSnapshot.Wire.Epoch == GetRuntimeEpoch();
	}

	FPointerLeaseOwner::FPointerLeaseOwner(void* Address, const FTypeToken& InToken)
	{
		if (!IsInGameThread() || Address == nullptr || !InToken.IsValid())
		{
			return;
		}
		UClass* Class = nullptr;
		if (TryGetUClass(InToken, Class) && Class != nullptr)
		{
			return;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeByToken(InToken, Snapshot) || !Snapshot.Token.IsValid())
		{
			return;
		}
		State = MakeShared<FPointerLeaseState, ESPMode::ThreadSafe>();
		State->TypeId = Snapshot.Token.TypeId;
		State->Epoch.store(Snapshot.Token.Epoch, std::memory_order_release);
		State->Address.store(Address, std::memory_order_release);
	}

	FPointerLeaseOwner::~FPointerLeaseOwner()
	{
		Invalidate();
	}

	FPointerLeaseOwner::FPointerLeaseOwner(FPointerLeaseOwner&& Other) noexcept
		: State(MoveTemp(Other.State))
	{
	}

	FPointerLeaseOwner& FPointerLeaseOwner::operator=(FPointerLeaseOwner&& Other) noexcept
	{
		if (this != &Other)
		{
			Invalidate();
			State = MoveTemp(Other.State);
		}
		return *this;
	}

	FScriptBorrowedPointer FPointerLeaseOwner::Borrow() const
	{
		return State.IsValid() ? FScriptBorrowedPointer(State) : FScriptBorrowedPointer();
	}

	void FPointerLeaseOwner::Invalidate()
	{
		if (State.IsValid())
		{
			State->Invalidate();
		}
	}

	bool FPointerLeaseOwner::IsValid() const
	{
		return State.IsValid() && State->IsCurrent();
	}

	bool FPointerLeaseOwner::AttachValidatedPointerTag(const FPointerTagWire& Wire)
	{
		return State.IsValid() && State->AttachValidatedPointerTag(Wire);
	}

	bool FPointerLeaseOwner::GetPointerTag(FPointerTagSnapshot& OutSnapshot) const
	{
		OutSnapshot = FPointerTagSnapshot();
		return State.IsValid() && State->GetPointerTag(OutSnapshot);
	}

	FScriptBorrowedPointer::FScriptBorrowedPointer(
		const TSharedPtr<FPointerLeaseState, ESPMode::ThreadSafe>& InState)
		: Lease(InState)
	{
		if (Lease.IsValid())
		{
			TypeId = Lease->TypeId;
			Epoch = Lease->Epoch.load(std::memory_order_acquire);
			ObservedGeneration = Lease->GetGeneration();
		}
	}

	FScriptBorrowedPointer::FScriptBorrowedPointer(const FScriptBorrowedPointer& Other)
	{
		if (!IsInGameThread() || Other.TypeId < 0 || Other.Epoch == 0
			|| Other.Epoch != GetRuntimeEpochLow())
		{
			return;
		}
		if (Other.Lease.IsValid() && !Other.IsValid())
		{
			// A stale or invalidated lease is not a typed-null. Do not copy its
			// type identity or control block into the new wrapper.
			return;
		}
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
		if (Other.IsValid())
		{
			Lease = Other.Lease;
			ObservedGeneration = Other.ObservedGeneration;
		}
	}

	FScriptBorrowedPointer& FScriptBorrowedPointer::operator=(
		const FScriptBorrowedPointer& Other)
	{
		if (this == &Other)
		{
			return *this;
		}
		if (Other.Lease.IsValid() && !Other.IsValid())
		{
			// Preserve the destination on stale-source assignment.
			return *this;
		}
		if (Other.TypeId >= 0 && Other.Epoch != 0
			&& Other.Epoch == GetRuntimeEpochLow()
			&& (TypeId < 0 || Epoch == 0
				|| (TypeId == Other.TypeId && Epoch == Other.Epoch)))
		{
			TypeId = Other.TypeId;
			Epoch = Other.Epoch;
			if (Other.IsValid())
			{
				Lease = Other.Lease;
				ObservedGeneration = Other.ObservedGeneration;
			}
			else
			{
				Lease.Reset();
				ObservedGeneration = 0;
			}
		}
		return *this;
	}

	bool FScriptBorrowedPointer::IsValid() const
	{
		return Lease.IsValid() && TypeId >= 0 && Epoch != 0
			&& Lease->TypeId == TypeId
			&& Lease->Epoch.load(std::memory_order_acquire) == Epoch
			&& Lease->GetGeneration() == ObservedGeneration && Lease->IsCurrent();
	}

	void FScriptBorrowedPointer::Reset()
	{
		Lease.Reset();
		ObservedGeneration = 0;
	}

	bool FScriptBorrowedPointer::Equals(const FScriptBorrowedPointer& Other) const
	{
		if (!IsInGameThread() || TypeId < 0 || Epoch == 0
			|| Other.TypeId < 0 || Other.Epoch == 0
			|| TypeId != Other.TypeId || Epoch != Other.Epoch
			|| Epoch != GetRuntimeEpochLow())
		{
			return false;
		}
		const bool bThisValid = IsValid();
		const bool bOtherValid = Other.IsValid();
		if (!bThisValid || !bOtherValid)
		{
			// A typed-null has no lease. Invalidated or stale leases are unknown,
			// and therefore must not compare equal to anything.
			return !Lease.IsValid() && !Other.Lease.IsValid();
		}
		return GetAddress() == Other.GetAddress();
	}

	void* FScriptBorrowedPointer::GetAddress() const
	{
		return IsValid() ? Lease->GetAddress() : nullptr;
	}

	bool FScriptBorrowedPointer::TryGetNativeArgument(const FTypeToken& Token, bool bAllowNull, void*& OutAddress) const
	{
		OutAddress = nullptr;
		if (!IsInGameThread() || !Token.IsValid() || Token.Epoch != GetRuntimeEpochLow() || GetTypeToken() != Token)
		{
			return false;
		}
		if (!Lease.IsValid())
		{
			return bAllowNull && ObservedGeneration == 0;
		}
		OutAddress = GetAddress();
		return OutAddress != nullptr;
	}

	bool FScriptBorrowedPointer::AttachValidatedPointerTag(const FPointerTagWire& Wire)
	{
		if (!IsValid() || !Lease->AttachValidatedPointerTag(Wire))
		{
			return false;
		}
		return true;
	}

	bool FScriptBorrowedPointer::GetPointerTag(FPointerTagSnapshot& OutSnapshot) const
	{
		OutSnapshot = FPointerTagSnapshot();
		return IsValid() && Lease->GetPointerTag(OutSnapshot);
	}

	void FScriptBorrowedPointer::SetScriptType(const FTypeToken& InToken)
	{
		Lease.Reset();
		TypeId = InToken.TypeId;
		Epoch = InToken.Epoch;
		ObservedGeneration = 0;
	}

	namespace
	{
		/**
		 * Game-thread-only side table attaching opaque pointer tags to live owner
		 * addresses; it replaces the former per-wrapper 16-byte attachment slot.
		 * Entries are purged lazily when the runtime epoch advances. An address
		 * reused within one epoch can observe a stale tag; that is the documented
		 * trade-off of address-keyed storage and matches the epoch-scoped wire.
		 */
		uint64 GPointerTagTableEpoch = 0;
		TMap<void*, TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>>
			GPointerTagsByAddress;

		bool AttachPointerTagAtAddress(
			void* Address,
			TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>&& Attachment)
		{
			if (!IsInGameThread() || Address == nullptr)
			{
				return false;
			}
			const uint64 CurrentEpoch = GetRuntimeEpoch();
			if (GPointerTagTableEpoch != CurrentEpoch)
			{
				GPointerTagsByAddress.Empty();
				GPointerTagTableEpoch = CurrentEpoch;
			}
			GPointerTagsByAddress.Add(Address, MoveTemp(Attachment));
			return true;
		}

		bool ReadPointerTagAtAddress(void* Address, FPointerTagSnapshot& OutSnapshot)
		{
			OutSnapshot = FPointerTagSnapshot();
			if (!IsInGameThread() || Address == nullptr
				|| GPointerTagTableEpoch != GetRuntimeEpoch())
			{
				return false;
			}
			const TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe>* Entry =
				GPointerTagsByAddress.Find(Address);
			return Entry != nullptr && MakePointerTagSnapshot(*Entry, OutSnapshot)
				&& OutSnapshot.Wire.Epoch == GetRuntimeEpoch();
		}

		void ClearPointerTagAtAddress(void* Address)
		{
			if (IsInGameThread() && Address != nullptr)
			{
				GPointerTagsByAddress.Remove(Address);
			}
		}
	}

	FScriptSharedPointer::FScriptSharedPointer(const FScriptSharedPointer& Other)
	{
		if (!IsInGameThread() || !Other.IsIdentityCurrent())
		{
			return;
		}
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
		if (Other.Owner.IsValid() && Other.IsValid())
		{
			Owner = Other.Owner;
		}
	}

	FScriptSharedPointer& FScriptSharedPointer::operator=(const FScriptSharedPointer& Other)
	{
		Assign(Other);
		return *this;
	}

	FScriptSharedPointer::FScriptSharedPointer(FScriptSharedPointer&& Other) noexcept
	{
		if (!IsInGameThread() || !Other.IsIdentityCurrent())
		{
			return;
		}
		Owner = MoveTemp(Other.Owner);
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
	}

	FScriptSharedPointer& FScriptSharedPointer::operator=(FScriptSharedPointer&& Other) noexcept
	{
		if (this != &Other && IsInGameThread() && Other.IsIdentityCurrent()
			&& (TypeId < 0 || (TypeId == Other.TypeId && Epoch == Other.Epoch && IsIdentityCurrent())))
		{
			Owner = MoveTemp(Other.Owner);
			TypeId = Other.TypeId;
			Epoch = Other.Epoch;
		}
		return *this;
	}

	FScriptSharedPointer FScriptSharedPointer::MakeDefault(const FTypeToken& InToken)
	{
		FScriptSharedPointer Result;
		if (InitializeSharedPointer(Result, InToken))
		{
			Result.Emplace();
		}
		return Result;
	}

	FScriptSharedPointer FScriptSharedPointer::MakeCopy(
		const FTypeToken& InToken,
		const void* Source)
	{
		FScriptSharedPointer Result;
		if (InitializeSharedPointer(Result, InToken))
		{
			Result.EmplaceCopy(Source);
		}
		return Result;
	}

	bool ImportTrustedNativeSharedOwner(
		FScriptSharedPointer& Destination,
		const FTypeToken& InToken,
		TSharedPtr<void, ESPMode::ThreadSafe>&& IncomingOwner)
	{
		if (!IsInGameThread() || !InToken.IsValid() || !IncomingOwner.IsValid()
			|| IncomingOwner.Get() == nullptr
			|| (Destination.TypeId >= 0 && Destination.GetTypeToken() != InToken))
		{
			return false;
		}

		FTypeOperationHandle Operations;
		FTypeOperationsSnapshot OperationSnapshot;
		if (!AcquireTypeOperations(InToken, Operations, OperationSnapshot)
			|| !OperationSnapshot.Token.IsValid()
			|| OperationSnapshot.Token != InToken
			|| !IsTypeOperationForToken(Operations, OperationSnapshot.Token))
		{
			return false;
		}

		// Every rejection happens before this move. The incoming control block and
		// deleter are retained exactly as supplied by the trusted native caller.
		Destination.Owner = MoveTemp(IncomingOwner);
		Destination.TypeId = OperationSnapshot.Token.TypeId;
		Destination.Epoch = OperationSnapshot.Token.Epoch;
		// The tag table is address-keyed; erase any entry the new address may
		// have inherited so an import always starts from an untagged owner.
		ClearPointerTagAtAddress(Destination.Owner.Get());
		return true;
	}

	bool ResolveTrustedNativeSharedSubtype(const TCHAR* ScriptName, const UScriptStruct* Struct,
		SIZE_T Size, SIZE_T Alignment, FTypeToken& OutToken)
	{
		OutToken = {};
		FTypeSnapshot Type;
		UStruct* Native = nullptr;
		FTypeOperationHandle Handle;
		FTypeOperationsSnapshot Operations;
		if (!IsInGameThread() || !Struct || !ScriptName
			|| !ResolveTypeByDeclaration(ScriptName, Type)
			|| !TryGetUStruct(Type.Token, Native) || Native != Struct
			|| !AcquireTypeOperations(Type.Token, Handle, Operations)
			|| !Operations.IsLifecycleComplete() || Operations.Token != Type.Token
			|| SIZE_T(Operations.ValueSize) != Size || SIZE_T(Operations.ValueAlignment) != Alignment)
		{
			return false;
		}
		OutToken = Type.Token;
		return true;
	}

	void ThrowNativeSharedReturnError()
	{
		FAngelscriptManager::Throw("Native shared return could not import its current Foundation subtype or control block.");
	}

	bool FScriptSharedPointer::IsValid() const
	{
		return IsInGameThread() && Owner.IsValid() && IsIdentityCurrent()
			&& Owner.Get() != nullptr;
	}

	bool FScriptSharedPointer::Assign(const FScriptSharedPointer& Other)
	{
		if (this == &Other)
		{
			return IsValid();
		}
		if (!IsInGameThread() || !Other.IsIdentityCurrent()
			|| (TypeId >= 0 && (!IsIdentityCurrent()
				|| TypeId != Other.TypeId || Epoch != Other.Epoch)))
		{
			return false;
		}
		TSharedPtr<void, ESPMode::ThreadSafe> NewOwner;
		if (Other.Owner.IsValid())
		{
			if (!Other.IsValid())
			{
				return false;
			}
			NewOwner = Other.Owner;
		}
		Owner = MoveTemp(NewOwner);
		TypeId = Other.TypeId;
		Epoch = Other.Epoch;
		return true;
	}

	bool FScriptSharedPointer::Emplace()
	{
		if (!IsInGameThread() || !IsIdentityCurrent())
		{
			return false;
		}
		TSharedPtr<void, ESPMode::ThreadSafe> NewOwner = MakeSharedValueDefault(TypeId, Epoch);
		if (!NewOwner.IsValid())
		{
			return false;
		}
		Owner = MoveTemp(NewOwner);
		return true;
	}

	bool FScriptSharedPointer::EmplaceCopy(const void* Source)
	{
		if (!IsInGameThread() || Source == nullptr || !IsIdentityCurrent())
		{
			return false;
		}
		TSharedPtr<void, ESPMode::ThreadSafe> NewOwner = MakeSharedValueCopy(TypeId, Epoch, Source);
		if (!NewOwner.IsValid())
		{
			return false;
		}
		Owner = MoveTemp(NewOwner);
		return true;
	}

	void FScriptSharedPointer::Reset()
	{
		Owner.Reset();
	}

	bool FScriptSharedPointer::Equals(const FScriptSharedPointer& Other) const
	{
		if (!IsInGameThread() || !IsIdentityCurrent() || !Other.IsIdentityCurrent()
			|| TypeId != Other.TypeId || Epoch != Other.Epoch)
		{
			return false;
		}
		if (!Owner.IsValid() || !Other.Owner.IsValid())
		{
			return !Owner.IsValid() && !Other.Owner.IsValid();
		}
		return Owner == Other.Owner;
	}

	void* FScriptSharedPointer::GetAddress() const
	{
		return IsValid() ? Owner.Get() : nullptr;
	}

	int32 FScriptSharedPointer::GetRefCount() const
	{
		return IsValid() ? Owner.GetSharedReferenceCount() : 0;
	}

	bool FScriptSharedPointer::AttachValidatedPointerTag(const FPointerTagWire& Wire)
	{
		if (!IsValid() || Wire.Epoch != GetRuntimeEpoch())
		{
			return false;
		}
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe> NewAttachment;
		if (!MakePointerTagAttachment(Wire, NewAttachment))
		{
			return false;
		}
		return AttachPointerTagAtAddress(Owner.Get(), MoveTemp(NewAttachment));
	}

	bool FScriptSharedPointer::GetPointerTag(FPointerTagSnapshot& OutSnapshot) const
	{
		OutSnapshot = FPointerTagSnapshot();
		return IsValid() && ReadPointerTagAtAddress(Owner.Get(), OutSnapshot);
	}

	FScriptWeakPointer FScriptWeakPointer::FromShared(const FScriptSharedPointer& Shared)
	{
		FScriptWeakPointer Result;
		if (!IsInGameThread() || !Shared.IsIdentityCurrent())
		{
			return Result;
		}
		Result.TypeId = Shared.TypeId;
		Result.EpochAndFlags = Shared.Epoch & EpochMask;
		if (Shared.Owner.IsValid())
		{
			if (!Shared.IsValid())
			{
				return FScriptWeakPointer();
			}
			Result.Weak = Shared.Owner;
			Result.EpochAndFlags |= HadOwnerFlag;
		}
		return Result;
	}

	FScriptWeakPointer::FScriptWeakPointer(const FScriptWeakPointer& Other)
	{
		const EScriptPointerState OtherState = Other.GetState();
		if (OtherState == EScriptPointerState::Empty
			|| OtherState == EScriptPointerState::Stale
			|| OtherState == EScriptPointerState::OffThread)
		{
			return;
		}
		Weak = Other.Weak;
		TypeId = Other.TypeId;
		EpochAndFlags = Other.EpochAndFlags;
	}

	FScriptWeakPointer& FScriptWeakPointer::operator=(const FScriptWeakPointer& Other)
	{
		if (this == &Other)
		{
			return *this;
		}
		const EScriptPointerState OtherState = Other.GetState();
		if (OtherState == EScriptPointerState::Empty
			|| OtherState == EScriptPointerState::Stale
			|| OtherState == EScriptPointerState::OffThread)
		{
			return *this;
		}
		if (TypeId >= 0 && (TypeId != Other.TypeId
			|| GetCapturedEpoch() != Other.GetCapturedEpoch() || !IsIdentityCurrent()))
		{
			return *this;
		}
		Weak = Other.Weak;
		TypeId = Other.TypeId;
		EpochAndFlags = Other.EpochAndFlags;
		return *this;
	}

	EScriptPointerState FScriptWeakPointer::GetState() const
	{
		if (TypeId < 0 || GetCapturedEpoch() == 0)
		{
			return EScriptPointerState::Empty;
		}
		if (!IsInGameThread())
		{
			return EScriptPointerState::OffThread;
		}
		if (!IsIdentityCurrent())
		{
			return EScriptPointerState::Stale;
		}
		if (!HadOwner())
		{
			return EScriptPointerState::TypedNull;
		}
		return Weak.Pin().IsValid() ? EScriptPointerState::Live : EScriptPointerState::Expired;
	}

	FScriptSharedPointer FScriptWeakPointer::Pin() const
	{
		FScriptSharedPointer Result;
		const EScriptPointerState State = GetState();
		if (State == EScriptPointerState::Empty || State == EScriptPointerState::Stale
			|| State == EScriptPointerState::OffThread)
		{
			return Result;
		}
		Result.TypeId = TypeId;
		Result.Epoch = GetCapturedEpoch();
		if (State == EScriptPointerState::Live)
		{
			Result.Owner = Weak.Pin();
		}
		return Result;
	}

	void FScriptWeakPointer::Reset()
	{
		Weak.Reset();
		EpochAndFlags &= EpochMask;
	}

	bool FScriptWeakPointer::AttachValidatedPointerTag(const FPointerTagWire& Wire)
	{
		if (GetState() != EScriptPointerState::Live || Wire.Epoch != GetRuntimeEpoch())
		{
			return false;
		}
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe> NewAttachment;
		if (!MakePointerTagAttachment(Wire, NewAttachment))
		{
			return false;
		}
		TSharedPtr<void, ESPMode::ThreadSafe> Pinned = Weak.Pin();
		return AttachPointerTagAtAddress(Pinned.Get(), MoveTemp(NewAttachment));
	}

	bool FScriptWeakPointer::GetPointerTag(FPointerTagSnapshot& OutSnapshot) const
	{
		OutSnapshot = FPointerTagSnapshot();
		if (GetState() != EScriptPointerState::Live)
		{
			return false;
		}
		return ReadPointerTagAtAddress(Weak.Pin().Get(), OutSnapshot);
	}

	void FErasedValueDeleter::operator()(void* Address) const
	{
		if (Address == nullptr)
		{
			return;
		}
		if (TypeId >= 0 && Epoch != 0)
		{
			DestroyErasedValue(TypeId, Epoch, Address);
		}
		else
		{
			// Defensive: an owner without identity was never accounted; free only.
			FMemory::Free(Address);
		}
	}

	bool FScriptUniquePointer::MoveAssignFrom(FScriptUniquePointer& Other)
	{
		if (this == &Other || !IsInGameThread() || !Other.IsIdentityCurrent())
		{
			return false;
		}
		const FErasedValueDeleter& Deleter = Owner.GetDeleter();
		if (Deleter.TypeId >= 0 && (Deleter.TypeId != Other.Owner.GetDeleter().TypeId
			|| Deleter.Epoch != Other.Owner.GetDeleter().Epoch || !IsIdentityCurrent()))
		{
			return false;
		}
		Owner = MoveTemp(Other.Owner);
		return true;
	}

	FScriptUniquePointer::FScriptUniquePointer(FScriptUniquePointer&& Other) noexcept
	{
		if (!IsInGameThread() || !Other.IsIdentityCurrent())
		{
			return;
		}
		Owner = MoveTemp(Other.Owner);
	}

	FScriptUniquePointer& FScriptUniquePointer::operator=(FScriptUniquePointer&& Other) noexcept
	{
		MoveAssignFrom(Other);
		return *this;
	}

	FScriptUniquePointer FScriptUniquePointer::MakeDefault(const FTypeToken& InToken)
	{
		FScriptUniquePointer Result;
		if (InitializeUniquePointer(Result, InToken))
		{
			Result.Emplace();
		}
		return Result;
	}

	FScriptUniquePointer FScriptUniquePointer::MakeCopy(
		const FTypeToken& InToken,
		const void* Source)
	{
		FScriptUniquePointer Result;
		if (InitializeUniquePointer(Result, InToken))
		{
			Result.EmplaceCopy(Source);
		}
		return Result;
	}

	EScriptPointerState FScriptUniquePointer::GetState() const
	{
		const FErasedValueDeleter& Deleter = Owner.GetDeleter();
		if (Deleter.TypeId < 0 || Deleter.Epoch == 0)
		{
			return EScriptPointerState::Empty;
		}
		if (!IsInGameThread())
		{
			return EScriptPointerState::OffThread;
		}
		if (!IsIdentityCurrent())
		{
			return EScriptPointerState::Stale;
		}
		return Owner.IsValid() ? EScriptPointerState::Live : EScriptPointerState::TypedNull;
	}

	bool FScriptUniquePointer::Emplace()
	{
		if (!IsInGameThread() || !IsIdentityCurrent())
		{
			return false;
		}
		const FErasedValueDeleter& Deleter = Owner.GetDeleter();
		void* Address = CreateUniqueValueDefault(Deleter.TypeId, Deleter.Epoch);
		if (Address == nullptr)
		{
			return false;
		}
		Owner.Reset(static_cast<uint8*>(Address));
		return true;
	}

	bool FScriptUniquePointer::EmplaceCopy(const void* Source)
	{
		if (!IsInGameThread() || Source == nullptr || !IsIdentityCurrent())
		{
			return false;
		}
		const FErasedValueDeleter& Deleter = Owner.GetDeleter();
		void* Address = CreateUniqueValueCopy(Deleter.TypeId, Deleter.Epoch, Source);
		if (Address == nullptr)
		{
			return false;
		}
		Owner.Reset(static_cast<uint8*>(Address));
		return true;
	}

	void FScriptUniquePointer::Reset()
	{
		// TUniquePtr::Reset keeps the inline deleter, preserving typed-null state.
		Owner.Reset();
	}

	void* FScriptUniquePointer::GetAddress() const
	{
		return GetState() == EScriptPointerState::Live ? Owner.Get() : nullptr;
	}

	bool FScriptUniquePointer::AttachValidatedPointerTag(const FPointerTagWire& Wire)
	{
		if (GetState() != EScriptPointerState::Live || Wire.Epoch != GetRuntimeEpoch())
		{
			return false;
		}
		TSharedPtr<const FPointerTagAttachment, ESPMode::ThreadSafe> NewAttachment;
		if (!MakePointerTagAttachment(Wire, NewAttachment))
		{
			return false;
		}
		return AttachPointerTagAtAddress(Owner.Get(), MoveTemp(NewAttachment));
	}

	bool FScriptUniquePointer::GetPointerTag(FPointerTagSnapshot& OutSnapshot) const
	{
		OutSnapshot = FPointerTagSnapshot();
		return GetState() == EScriptPointerState::Live
			&& ReadPointerTagAtAddress(Owner.Get(), OutSnapshot);
	}

	bool HasCurrentPointerSubtypeOperations(const FTypeToken& Token)
	{
		FTypeOperationHandle Operations;
		FTypeOperationsSnapshot OperationSnapshot;
		return AcquireTypeOperations(Token, Operations, OperationSnapshot)
			&& IsTypeOperationForToken(Operations, Token);
	}

	bool InitializeBorrowedPointer(FScriptBorrowedPointer& Pointer, const FTypeToken& InToken)
	{
		if (!IsInGameThread() || !InToken.IsValid())
		{
			return false;
		}
		UClass* Class = nullptr;
		if (TryGetUClass(InToken, Class) && Class != nullptr)
		{
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeByToken(InToken, Snapshot) || !Snapshot.Token.IsValid())
		{
			return false;
		}
		Pointer.SetScriptType(Snapshot.Token);
		return true;
	}

	void ThrowNativeBorrowError()
	{
		FAngelscriptManager::Throw("Native borrowed pointer call requires a current, correctly typed lease or an explicitly permitted null.");
	}

	FScriptBorrowedPointer WrapTrustedNativeBorrowedReturn(
		void* NativeAddress, const FTypeToken& Token, const FPointerLeaseOwner* Owner)
	{
		if (!NativeAddress && !Owner)
		{
			FScriptBorrowedPointer Result;
			if (InitializeBorrowedPointer(Result, Token))
			{
				return Result;
			}
		}
		else if (NativeAddress && Owner && IsInGameThread())
		{
			FScriptBorrowedPointer Result = Owner->Borrow();
			void* LeasedAddress = nullptr;
			if (Result.TryGetNativeArgument(Token, false, LeasedAddress) && LeasedAddress == NativeAddress)
			{
				return Result;
			}
		}
		ThrowNativeBorrowError();
		return {};
	}

	bool InitializeSharedPointer(FScriptSharedPointer& Pointer, const FTypeToken& InToken)
	{
		if (!IsInGameThread() || !InToken.IsValid())
		{
			return false;
		}
		UClass* Class = nullptr;
		if (TryGetUClass(InToken, Class) && Class != nullptr)
		{
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeByToken(InToken, Snapshot) || !Snapshot.Token.IsValid())
		{
			return false;
		}
		FTypeOperationHandle Operations;
		FTypeOperationsSnapshot OperationSnapshot;
		if (!AcquireTypeOperations(Snapshot.Token, Operations, OperationSnapshot))
		{
			return false;
		}
		Pointer.Owner.Reset();
		Pointer.TypeId = Snapshot.Token.TypeId;
		Pointer.Epoch = Snapshot.Token.Epoch;
		return true;
	}

	bool InitializeWeakPointer(FScriptWeakPointer& Pointer, const FTypeToken& InToken)
	{
		if (!IsInGameThread() || !InToken.IsValid())
		{
			return false;
		}
		UClass* Class = nullptr;
		if (TryGetUClass(InToken, Class) && Class != nullptr)
		{
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeByToken(InToken, Snapshot) || !Snapshot.Token.IsValid())
		{
			return false;
		}
		FTypeOperationHandle Operations;
		FTypeOperationsSnapshot OperationSnapshot;
		if (!AcquireTypeOperations(Snapshot.Token, Operations, OperationSnapshot))
		{
			return false;
		}
		Pointer.Weak.Reset();
		Pointer.TypeId = Snapshot.Token.TypeId;
		Pointer.EpochAndFlags = Snapshot.Token.Epoch & FScriptWeakPointer::EpochMask;
		return true;
	}

	bool InitializeUniquePointer(FScriptUniquePointer& Pointer, const FTypeToken& InToken)
	{
		if (!IsInGameThread() || !InToken.IsValid())
		{
			return false;
		}
		UClass* Class = nullptr;
		if (TryGetUClass(InToken, Class) && Class != nullptr)
		{
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeByToken(InToken, Snapshot) || !Snapshot.Token.IsValid())
		{
			return false;
		}
		FTypeOperationHandle Operations;
		FTypeOperationsSnapshot OperationSnapshot;
		if (!AcquireTypeOperations(Snapshot.Token, Operations, OperationSnapshot))
		{
			return false;
		}
		Pointer.Owner.Reset();
		FErasedValueDeleter& Deleter = Pointer.Owner.GetDeleter();
		Deleter.TypeId = Snapshot.Token.TypeId;
		Deleter.Epoch = Snapshot.Token.Epoch;
		return true;
	}
}

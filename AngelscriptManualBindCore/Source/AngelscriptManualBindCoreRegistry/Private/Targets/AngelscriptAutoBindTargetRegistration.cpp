// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptAutoBindTargetRegistration.h"
#include "UObject/Object.h"
#include "UObject/ObjectKey.h"

namespace AngelscriptAutoBind
{
	struct FAutoBindTargetRegistryState
	{
		TMap<FObjectKey, TSharedPtr<FAutoBindTargetEntry>> Entries;
	};

	struct FAutoBindTargetEntry
	{
		TWeakObjectPtr<UObject> Object;
		TWeakPtr<FAutoBindTargetRegistryState> Registry;
		uint64 Epoch = 0;
		int32 Depth = 0;
		bool bAccepting = true;
		bool bRegistered = true;
	};

	namespace
	{
		TArray<TWeakPtr<FAutoBindTargetRegistryState>>& Tables()
		{
			static TArray<TWeakPtr<FAutoBindTargetRegistryState>> Value;
			return Value;
		}

		void DetachDrained(const TSharedPtr<FAutoBindTargetEntry>& Entry)
		{
			if (Entry->bAccepting || Entry->Depth != 0) return;
			Entry->bRegistered = false;
			if (TSharedPtr<FAutoBindTargetRegistryState> Registry = Entry->Registry.Pin())
			{
				// Compare ownership, so an old lease cannot remove a replacement.
				for (auto It = Registry->Entries.CreateIterator(); It; ++It)
				{
					if (It.Value() == Entry) { It.RemoveCurrent(); break; }
				}
			}
		}

		bool StopTable(const TSharedPtr<FAutoBindTargetRegistryState>& State)
		{
			if (!IsInGameThread()) return false;
			TArray<TSharedPtr<FAutoBindTargetEntry>> Snapshot;
			State->Entries.GenerateValueArray(Snapshot);
			bool bDrained = true;
			for (const auto& Entry : Snapshot)
			{
				Entry->bAccepting = false;
				bDrained &= Entry->Depth == 0;
				DetachDrained(Entry);
			}
			return bDrained;
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	TFunction<void()> PreserveGeneratedTargetRegistrationsForTesting()
	{
		auto Saved = MoveTemp(Tables());
		Tables().Reset();
		return [Saved = MoveTemp(Saved)]() mutable
		{
			StopGeneratedTargetRegistrations();
			Tables() = MoveTemp(Saved);
		};
	}
#endif

	FAutoBindTargetRegistration::~FAutoBindTargetRegistration() { Stop(); }
	FAutoBindTargetRegistration::FAutoBindTargetRegistration(FAutoBindTargetRegistration&& Other)
		: Entry(MoveTemp(Other.Entry)) {}
	FAutoBindTargetRegistration& FAutoBindTargetRegistration::operator=(FAutoBindTargetRegistration&& Other)
	{
		if (this != &Other) { Stop(); Entry = MoveTemp(Other.Entry); }
		return *this;
	}
	bool FAutoBindTargetRegistration::Stop()
	{
		if (!IsInGameThread()) return false;
		if (!Entry.IsValid()) return true;
		Entry->bAccepting = false;
		DetachDrained(Entry);
		return IsDrained();
	}
	bool FAutoBindTargetRegistration::IsDrained() const
	{
		return IsInGameThread() && (!Entry.IsValid() || (!Entry->bRegistered && Entry->Depth == 0));
	}
	bool FAutoBindTargetRegistration::IsAccepting(uint64 Epoch) const
	{
		return IsInGameThread() && Entry.IsValid() && Entry->bRegistered && Entry->bAccepting
			&& Entry->Epoch == Epoch && Epoch != 0 && Entry->Object.IsValid();
	}

	FAutoBindTargetRegistry::FAutoBindTargetRegistry()
		: State(MakeShared<FAutoBindTargetRegistryState>())
	{
		check(IsInGameThread());
		Tables().RemoveAll([](const auto& Table) { return !Table.IsValid(); });
		Tables().Add(State);
	}
	FAutoBindTargetRegistry::~FAutoBindTargetRegistry() { StopAll(); }
	FAutoBindTargetRegistration FAutoBindTargetRegistry::Register(UObject* Object, uint64 Epoch)
	{
		FAutoBindTargetRegistration Result;
		if (!IsInGameThread() || Epoch == 0 || !IsValid(Object)
			|| Object->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject | RF_BeginDestroyed | RF_FinishDestroyed)) return Result;
		if (State->Entries.Contains(FObjectKey(Object))) return Result;
		auto Entry = MakeShared<FAutoBindTargetEntry>();
		Entry->Object = Object;
		Entry->Registry = State;
		Entry->Epoch = Epoch;
		State->Entries.Add(FObjectKey(Object), Entry);
		Result.Entry = Entry;
		return Result;
	}
	bool FAutoBindTargetRegistry::StopAll() { return StopTable(State); }

	FAutoBindTargetCall::FAutoBindTargetCall(const FAutoBindTargetRegistration& Registration, uint64 Epoch)
	{
		if (!Registration.IsAccepting(Epoch) || Registration.Entry->Depth != 0) return;
		RegistryPin = Registration.Entry->Registry.Pin();
		if (!RegistryPin.IsValid()) return;
		Entry = Registration.Entry;
		ObjectPin.Reset(Entry->Object.Get());
		++Entry->Depth;
	}
	FAutoBindTargetCall::~FAutoBindTargetCall()
	{
		if (Entry.IsValid()) { --Entry->Depth; DetachDrained(Entry); }
	}

	bool StopGeneratedTargetRegistrations()
	{
		if (!IsInGameThread()) return false;
		bool bDrained = true;
		for (const auto& Table : Tables())
		{
			if (auto State = Table.Pin()) bDrained &= StopTable(State);
		}
		return bDrained;
	}
}

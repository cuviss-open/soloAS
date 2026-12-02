// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationAny.h"
#include "AngelscriptManualBindCoreFoundationAnyObjectPrivate.h"

#include "AngelscriptInclude.h"
#include "AngelscriptCodeModule.h"
#include "AngelscriptManager.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		FAnyObjectRuntime GAnyObjectRuntime;

		struct FAnyReleaseProducerGuard
		{
			explicit FAnyReleaseProducerGuard(FAnyObjectRuntime& InRuntime)
				: Runtime(InRuntime)
			{
				Runtime.BeginReleaseProducer();
			}
			~FAnyReleaseProducerGuard()
			{
				Runtime.EndReleaseProducer();
			}
			FAnyObjectRuntime& Runtime;
		};

		bool IsObjectClassForToken(const FTypeToken& Token, UClass* DeclaredClass)
		{
			if (DeclaredClass == nullptr || !Token.IsValid())
			{
				return false;
			}
			UClass* TokenClass = nullptr;
			return TryGetUClass(Token, TokenClass) && TokenClass == DeclaredClass;
		}
	}

	FAnyObjectRuntime& GetAnyObjectRuntime()
	{
		return GAnyObjectRuntime;
	}

	TSharedPtr<FAnyBoxedScriptStructReference::FEntry, ESPMode::ThreadSafe>
	FAnyBoxedScriptStructReference::AddOwner(const void* Address, UScriptStruct* Struct)
	{
		FScopeLock Lock(&Mutex);
		TSharedPtr<FEntry, ESPMode::ThreadSafe> Entry = MakeShared<FEntry, ESPMode::ThreadSafe>();
		Entry->Struct = Struct;
		Entry->Address = Address;
		Entries.Add(Address, Entry);
		return Entry;
	}

	void FAnyBoxedScriptStructReference::ResetForReload()
	{
		TArray<TSharedPtr<FEntry, ESPMode::ThreadSafe>> Snapshot;
		{
			FScopeLock Lock(&Mutex);
			Entries.GenerateValueArray(Snapshot);
		}
		for (const auto& Entry : Snapshot)
		{
			FScopeLock ValueLock(&Entry->ValueMutex);
			if (Entry->Address != nullptr)
			{
				Entry->Struct->DestroyStruct(const_cast<void*>(Entry->Address));
				// Keep the allocation until the last shared owner releases its shell.
				Entry->Address = nullptr;
			}
		}
	}

	void FAnyBoxedScriptStructReference::ReleaseOwner(
		const void* Address,
		TSharedPtr<void, ESPMode::ThreadSafe>& Owner)
	{
		TSharedPtr<FEntry, ESPMode::ThreadSafe> Entry;
		{
			FScopeLock Lock(&Mutex);
			if (TSharedPtr<FEntry, ESPMode::ThreadSafe>* Existing = Entries.Find(Address))
			{
				Entry = *Existing;
				if (Owner.GetSharedReferenceCount() > 1)
				{
					Owner.Reset();
					return;
				}
			}
		}
		if (!Entry.IsValid())
		{
			Owner.Reset();
			return;
		}

		// Hold the value out of the GC scan while its script destructor runs.
		{
			FScopeLock ValueLock(&Entry->ValueMutex);
			Owner.Reset();
			Entry->Address = nullptr;
		}
		FScopeLock Lock(&Mutex);
		if (const TSharedPtr<FEntry, ESPMode::ThreadSafe>* Existing = Entries.Find(Address))
		{
			if (*Existing == Entry)
			{
				Entries.Remove(Address);
			}
		}
	}

	bool FAnyBoxedScriptStructReference::IsEmpty() const
	{
		FScopeLock Lock(&Mutex);
		return Entries.IsEmpty();
	}

	void FAnyBoxedScriptStructReference::AddReferencedObjects(FReferenceCollector& Collector)
	{
		TArray<TSharedPtr<FEntry, ESPMode::ThreadSafe>> Snapshot;
		{
			FScopeLock Lock(&Mutex);
			Entries.GenerateValueArray(Snapshot);
		}
		for (const TSharedPtr<FEntry, ESPMode::ThreadSafe>& Entry : Snapshot)
		{
			FScopeLock ValueLock(&Entry->ValueMutex);
			if (Entry->Address != nullptr && Entry->Struct.Get() != nullptr)
			{
				Collector.AddReferencedObject(Entry->Struct);
				Collector.AddPropertyReferencesWithStructARO(Entry->Struct.Get(), const_cast<void*>(Entry->Address));
			}
		}
	}

	FString FAnyBoxedScriptStructReference::GetReferencerName() const
	{
		return TEXT("AngelscriptManualBindCoreFoundation.AnyBoxedScriptStructs");
	}

	void InitializeAnyObjectRuntime()
	{
		if (IsInGameThread())
		{
			GAnyObjectRuntime.Initialize();
		}
	}

	bool ShutdownAnyObjectRuntime()
	{
		return IsInGameThread() && GAnyObjectRuntime.Shutdown();
	}

	void DrainAnyObjectReleases()
	{
		if (IsInGameThread())
		{
			GAnyObjectRuntime.DrainReleases();
		}
	}

	bool IsAnyObjectRuntimeQuiescent()
	{
		return IsInGameThread() && GAnyObjectRuntime.IsQuiescent();
	}

	bool CanShutdownAnyObjectRuntime()
	{
		return IsInGameThread() && GAnyObjectRuntime.CanShutdown();
	}

	void FAnyObjectRuntime::Initialize()
	{
		if (!IsInGameThread() || bInitialized)
		{
			return;
		}
		BoxedScriptStructReferences = MakeUnique<FAnyBoxedScriptStructReference>();
		BoxedPreCompileHandle = FAngelscriptCodeModule::GetPreCompile().AddLambda([this]
		{
			BoxedScriptStructReferences->ResetForReload();
		});
		bSealed.store(false, std::memory_order_release);
		bReinstancing.store(false, std::memory_order_release);
		bReleaseFailure.store(false, std::memory_order_release);
		ReleaseTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			TEXT("AngelscriptManualBindCoreFoundation.AnyObjectReleases"), 0.0f,
			[this](float)
			{
				DrainReleases();
				return bInitialized;
			});
		bInitialized = true;
	}

	bool FAnyObjectRuntime::Shutdown()
	{
		if (!IsInGameThread())
		{
			return false;
		}
		bSealed.store(true, std::memory_order_release);
		// A failed shutdown remains sealed but leaves the ticker and queues
		// alive so that workers can finish and the game thread can drain.
		if (!IsQuiescent())
		{
			return false;
		}
		DrainReleases();
		if (!IsQuiescent() || !CanShutdown())
		{
			return false;
		}
		if (ReleaseTickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(ReleaseTickerHandle);
			ReleaseTickerHandle.Reset();
		}
		FAngelscriptCodeModule::GetPreCompile().Remove(BoxedPreCompileHandle);
		BoxedPreCompileHandle.Reset();
		BoxedScriptStructReferences.Reset();
		bReinstancing.store(false, std::memory_order_release);
		bInitialized = false;
		return true;
	}

	bool FAnyObjectRuntime::IsWeakLifecycleReady() const
	{
		return bInitialized
			&& !bSealed.load(std::memory_order_acquire)
			&& !bReinstancing.load(std::memory_order_acquire);
	}

	bool FAnyObjectRuntime::IsStrongLifecycleReady() const
	{
		return IsWeakLifecycleReady() && ReleaseTickerHandle.IsValid()
			&& !bReleaseFailure.load(std::memory_order_acquire)
			&& PendingStrongReleases.load(std::memory_order_acquire) >= 0
			&& LiveStrongRefs.load(std::memory_order_acquire) >= 0;
	}

	void FAnyObjectRuntime::BeginReleaseProducer()
	{
		ActiveReleaseProducers.fetch_add(1, std::memory_order_acq_rel);
	}

	void FAnyObjectRuntime::EndReleaseProducer()
	{
		ActiveReleaseProducers.fetch_sub(1, std::memory_order_acq_rel);
	}

	void FAnyObjectRuntime::OnStateCreated()
	{
		LiveObjectStates.fetch_add(1, std::memory_order_acq_rel);
	}

	void FAnyObjectRuntime::OnStateDestroyed()
	{
		LiveObjectStates.fetch_sub(1, std::memory_order_acq_rel);
	}

	bool FAnyObjectRuntime::IsQuiescent() const
	{
		return LiveObjectStates.load(std::memory_order_acquire) == 0
			&& ActiveReleaseProducers.load(std::memory_order_acquire) == 0
			&& (BoxedScriptStructReferences == nullptr || BoxedScriptStructReferences->IsEmpty());
	}

	bool FAnyObjectRuntime::CanShutdown() const
	{
		if (!IsInGameThread() || !bInitialized || !IsQuiescent())
		{
			return false;
		}
		return PendingStrongReleases.load(std::memory_order_acquire) == 0
			&& LiveStrongRefs.load(std::memory_order_acquire) == 0
			&& QuarantineStrongReleases.load(std::memory_order_acquire) == 0
			&& !bReleaseFailure.load(std::memory_order_acquire);
	}

	bool FAnyObjectRuntime::CanCreate() const
	{
		return IsInGameThread() && bInitialized
			&& !bSealed.load(std::memory_order_acquire)
			&& !bReinstancing.load(std::memory_order_acquire)
			&& GetRuntimeEpoch() != 0;
	}

	bool FAnyObjectRuntime::IsReinstancing() const
	{
		return bReinstancing.load(std::memory_order_acquire);
	}

	void FAnyObjectRuntime::AddStrongReference()
	{
		LiveStrongRefs.fetch_add(1, std::memory_order_acq_rel);
	}

	void FAnyObjectRuntime::EnqueueStrongRelease(TStrongObjectPtr<UObject>&& Object)
	{
		if (!Object.IsValid())
		{
			return;
		}
		FAnyReleaseProducerGuard ProducerGuard(*this);
		PendingStrongReleases.fetch_add(1, std::memory_order_acq_rel);
		FAnyStrongReleaseItem Item(MoveTemp(Object));
		const bool bForceFailure = bForcePrimaryEnqueueFailure.exchange(
			false, std::memory_order_acq_rel);
		if (!bForceFailure && Pending.Enqueue(MoveTemp(Item)))
		{
			return;
		}
		bReleaseFailure.store(true, std::memory_order_release);
		QuarantineStrongReleases.fetch_add(1, std::memory_order_acq_rel);
		if (Quarantine.Enqueue(MoveTemp(Item)))
		{
			return;
		}
		QuarantineStrongReleases.fetch_sub(1, std::memory_order_acq_rel);
		// Quarantine is the final owning route.  Losing its allocation would
		// leak a strong reference, so stop immediately rather than continue with
		// an invalid runtime.
		checkf(false, TEXT("FAny object release queues rejected the owning item"));
	}

	void FAnyObjectRuntime::ReleaseStrongOnGameThread(TStrongObjectPtr<UObject>&& Object)
	{
		if (IsInGameThread())
		{
			Object.Reset();
			LiveStrongRefs.fetch_sub(1, std::memory_order_acq_rel);
		}
	}

	void FAnyObjectRuntime::DrainReleases()
	{
		if (!IsInGameThread())
		{
			return;
		}
		FAnyStrongReleaseItem Item;
		while (Pending.Dequeue(Item))
		{
			Item.ReleaseOnGameThread();
			PendingStrongReleases.fetch_sub(1, std::memory_order_acq_rel);
			LiveStrongRefs.fetch_sub(1, std::memory_order_acq_rel);
		}
		while (Quarantine.Dequeue(Item))
		{
			Item.ReleaseOnGameThread();
			QuarantineStrongReleases.fetch_sub(1, std::memory_order_acq_rel);
			PendingStrongReleases.fetch_sub(1, std::memory_order_acq_rel);
			LiveStrongRefs.fetch_sub(1, std::memory_order_acq_rel);
		}
	}

	TSharedPtr<FAnyBoxedScriptStructReference::FEntry, ESPMode::ThreadSafe>
	FAnyObjectRuntime::AddBoxedScriptStructOwner(const void* Address, UScriptStruct* Struct)
	{
		Initialize();
		return BoxedScriptStructReferences->AddOwner(Address, Struct);
	}

	void FAnyObjectRuntime::ReleaseBoxedScriptStructOwner(
		const void* Address,
		TSharedPtr<void, ESPMode::ThreadSafe>& Owner)
	{
		FAnyReleaseProducerGuard ProducerGuard(*this);
		if (BoxedScriptStructReferences.IsValid())
		{
			BoxedScriptStructReferences->ReleaseOwner(Address, Owner);
		}
		else
		{
			Owner.Reset();
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FAnyObjectRuntime::SetSealedForTest(bool bInSealed)
	{
		bSealed.store(bInSealed, std::memory_order_release);
	}

	void FAnyObjectRuntime::SetReinstancingForTest(bool bInReinstancing)
	{
		bReinstancing.store(bInReinstancing, std::memory_order_release);
	}

	void FAnyObjectRuntime::SetForcePrimaryEnqueueFailureForTest(bool bForceFailure)
	{
		bForcePrimaryEnqueueFailure.store(bForceFailure, std::memory_order_release);
	}

	void FAnyObjectRuntime::ClearReleaseFailureForTest()
	{
		bReleaseFailure.store(false, std::memory_order_release);
	}
#endif


	bool ValidateAnyObjectAdmission(
		const FTypeToken& Token,
		UClass* DeclaredClass,
		UObject* Object)
	{
		InitializeAnyObjectRuntime();
		return GetAnyObjectRuntime().CanCreate()
			&& IsObjectClassForToken(Token, DeclaredClass)
			&& (Object == nullptr || Object->IsA(DeclaredClass));
	}

	void SetAnyObjectFailureReason(FString* OutReason, const TCHAR* Reason)
	{
		if (OutReason != nullptr)
		{
			*OutReason = Reason != nullptr ? Reason : TEXT("fany-uobject-invalid");
		}
	}

	bool ResolveAnyUObjectArgument(
		void* Input,
		int32 TypeId,
		FTypeToken& OutToken,
		UClass*& OutClass,
		UObject*& OutObject,
		FString& OutReason)
	{
		OutToken = FTypeToken();
		OutClass = nullptr;
		OutObject = nullptr;
		OutReason.Reset();
		if (!IsInGameThread() || Input == nullptr)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-off-thread-or-null-input"));
			return false;
		}
		if ((TypeId & asTYPEID_OBJHANDLE) == 0)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-handle-flag-missing"));
			return false;
		}
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		asITypeInfo* TypeInfo = Engine != nullptr ? Engine->GetTypeInfoById(TypeId) : nullptr;
		if (TypeInfo == nullptr || (TypeInfo->GetFlags() & asOBJ_VALUE) != 0)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-type-info-invalid"));
			return false;
		}
		OutClass = static_cast<UClass*>(TypeInfo->GetUserData());
		if (OutClass == nullptr)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-class-userdata-missing"));
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeById(TypeId, Snapshot) || !Snapshot.Token.IsValid())
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-type-token-invalid"));
			return false;
		}
		OutToken = Snapshot.Token;
		UClass* ResolvedClass = nullptr;
		if (!TryGetUClass(OutToken, ResolvedClass) || ResolvedClass != OutClass)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-class-token-mismatch"));
			return false;
		}
		OutObject = *static_cast<UObject**>(Input);
		if (OutObject != nullptr && !OutObject->IsA(OutClass))
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-safe-upcast-rejected"));
			OutObject = nullptr;
			return false;
		}
		return true;
	}

	bool ResolveAnyUObjectOutput(
		void* Output,
		int32 TypeId,
		FTypeToken& OutToken,
		UClass*& OutClass,
		UObject**& OutAddress,
		FString& OutReason)
	{
		OutAddress = nullptr;
		OutToken = FTypeToken();
		OutClass = nullptr;
		OutReason.Reset();
		if (!IsInGameThread() || Output == nullptr)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-off-thread-or-null-output"));
			return false;
		}
		if ((TypeId & asTYPEID_OBJHANDLE) == 0)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-handle-flag-missing"));
			return false;
		}
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		asITypeInfo* TypeInfo = Engine != nullptr ? Engine->GetTypeInfoById(TypeId) : nullptr;
		if (TypeInfo == nullptr || (TypeInfo->GetFlags() & asOBJ_VALUE) != 0)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-type-info-invalid"));
			return false;
		}
		OutClass = static_cast<UClass*>(TypeInfo->GetUserData());
		if (OutClass == nullptr)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-class-userdata-missing"));
			return false;
		}
		FTypeSnapshot Snapshot;
		if (!ResolveTypeById(TypeId, Snapshot) || !Snapshot.Token.IsValid())
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-type-token-invalid"));
			return false;
		}
		OutToken = Snapshot.Token;
		UClass* ResolvedClass = nullptr;
		if (!TryGetUClass(OutToken, ResolvedClass) || ResolvedClass != OutClass)
		{
			SetAnyObjectFailureReason(&OutReason, TEXT("fany-uobject-class-token-mismatch"));
			return false;
		}
		OutAddress = static_cast<UObject**>(Output);
		return true;
	}
}

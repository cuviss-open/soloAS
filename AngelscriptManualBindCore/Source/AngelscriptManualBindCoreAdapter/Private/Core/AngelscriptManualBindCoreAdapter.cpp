// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreAdapterTestSeams.h"
#include "AngelscriptAutoBindDynamicTagPolicy.h"

#include "AngelscriptManualBindCoreFoundationBindings.h"
#include "AngelscriptManualBindCoreFoundationHealth.h"
#include "AngelscriptManualBindCoreFoundationInvocation.h"
#include "AngelscriptManualBindCoreFoundationOperations.h"
#include "AngelscriptManualBindCoreFoundationPointers.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "AngelscriptBinds.h"
#include "AngelscriptCodeModule.h"
#include "AngelscriptManager.h"
#include "ClassGenerator/ASClass.h"
#include "ClassGenerator/AngelscriptClassState.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"
#include <atomic>
#include "UObject/ObjectKey.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeRWLock.h"

namespace
{
	asITypeInfo* DirectScriptType(const UClass* Class)
	{
		return GetDirectAngelscriptClassScriptType(Class);
	}

	AngelscriptAutoBind::EAdapterCallbackState CallbackState = AngelscriptAutoBind::EAdapterCallbackState::Uninstalled;
	AngelscriptAutoBind::FAutoBindExecutionCallback ExecutionCallback;
	int32 CallbackExecutionCount = 0;
	TArray<FString> CallbackDiagnostics;
	const TArray<FString> EmptyCallbackDiagnostics;
	FDelegateHandle AutoBindPreCompileHandle;
	TArray<AngelscriptAutoBind::FPostFoundationPassCallback> PostFoundationPassCallbacks;
	FRWLock ProjectAdapterProviderLock;
	TMap<FName, AngelscriptAutoBind::FProjectAdapterProvider> ProjectAdapterProviders;
	TMap<FString, FString> AutoBindProvenanceLedger;
	TMap<FString, FString> GeneratedBindingSkips;
	AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AutoBindResetConditionalSkips(
		(int32)FAngelscriptBinds::EOrder::Early - 1, [] { GeneratedBindingSkips.Reset(); });
	const TMap<FString, FString> EmptyProvenanceLedger;
	TArray<AngelscriptAutoBind::FGeneratedValueTypeDescriptor> GeneratedValueTypeDescriptors;
	TArray<AngelscriptAutoBind::FGeneratedMethodDescriptor> GeneratedMethodDescriptors;
	TArray<AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor> GeneratedVirtualOverrideDescriptors;
	bool bGeneratedMethodSubmissionClosed = false;
	bool bGeneratedVirtualOverrideSubmissionClosed = false;
	bool bGeneratedMethodUninstallLatch = false;
	TMap<FObjectKey, TSet<FString>> ActiveVoidTargets;
	bool bInputTriggerEventsInvocationActive = false;
	AngelscriptAutoBind::FDynamicTagPolicyCallback DynamicTagPolicy;
	AngelscriptAutoBind::FDynamicTagPolicyOwnerHandle DynamicTagPolicyOwner;
	std::atomic<uint64> NextDynamicTagPolicyOwner{0};
	bool bDynamicTagPolicyInstalled = false;

	const TCHAR* GetAdapterCallbackStateName(AngelscriptAutoBind::EAdapterCallbackState State)
	{
		switch (State)
		{
		case AngelscriptAutoBind::EAdapterCallbackState::Uninstalled:
			return TEXT("Uninstalled");
		case AngelscriptAutoBind::EAdapterCallbackState::Installed:
			return TEXT("Installed");
		case AngelscriptAutoBind::EAdapterCallbackState::Running:
			return TEXT("Running");
		case AngelscriptAutoBind::EAdapterCallbackState::Succeeded:
			return TEXT("Succeeded");
		case AngelscriptAutoBind::EAdapterCallbackState::Failed:
			return TEXT("Failed");
		default:
			return TEXT("Unknown");
		}
	}

	void MergeProvenance(const TMap<FString, FString>& Source)
	{
		for (const TPair<FString, FString>& Item : Source)
		{
			AutoBindProvenanceLedger.Add(Item.Key, Item.Value);
		}
	}

	bool AllocateDynamicTagPolicyOwner(uint64& OutOwner)
	{
		uint64 Current = NextDynamicTagPolicyOwner.load(std::memory_order_relaxed);
		for (;;)
		{
			if (Current == MAX_uint64)
			{
				return false;
			}
			const uint64 Next = Current + 1;
			if (NextDynamicTagPolicyOwner.compare_exchange_weak(
				Current, Next, std::memory_order_relaxed, std::memory_order_relaxed))
			{
				OutOwner = Next;
				return true;
			}
		}
	}

	bool RunInputTriggerSupportedEventsAdapterRecursionGuard(
		TFunctionRef<bool(uint8&, FString&)> Callback,
		uint8& OutValue,
		FString& OutDiagnostic)
	{
		OutValue = 1;
		OutDiagnostic.Reset();
		if (bInputTriggerEventsInvocationActive)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: recursive-override");
			return false;
		}

		TGuardValue<bool> RecursionGuard(bInputTriggerEventsInvocationActive, true);
		if (!Callback(OutValue, OutDiagnostic) || OutValue > 7)
		{
			OutValue = 1;
			if (OutDiagnostic.IsEmpty())
			{
				OutDiagnostic = TEXT("input-trigger-events rejected: dword-return-invalid");
			}
			return false;
		}
		return true;
	}

	bool ValidateGeneratedMethodDescriptorShape(
		const AngelscriptAutoBind::FGeneratedMethodDescriptor& Descriptor,
		uint64 ExpectedEpoch,
		FString& OutReason)
	{
		OutReason.Reset();
		if (Descriptor.StableId.IsEmpty())
		{
			OutReason = TEXT("generated method descriptor requires a stable id");
			return false;
		}
		if (Descriptor.ScriptClass.IsEmpty())
		{
			OutReason = TEXT("generated method descriptor requires an exact script class");
			return false;
		}
		if (Descriptor.ScriptDeclaration.IsEmpty())
		{
			OutReason = TEXT("generated method descriptor requires an exact script declaration");
			return false;
		}
		if (Descriptor.Epoch == 0)
		{
			OutReason = TEXT("generated method descriptor requires a non-zero registration epoch");
			return false;
		}
		if (Descriptor.Epoch != ExpectedEpoch)
		{
			OutReason = TEXT("generated method descriptor registration epoch is stale or mismatched");
			return false;
		}
		if (Descriptor.CallbackKind != AngelscriptAutoBind::EGeneratedMethodCallbackKind::SharedPointer
			&& Descriptor.CallbackKind != AngelscriptAutoBind::EGeneratedMethodCallbackKind::BorrowedObject)
		{
			OutReason = TEXT("generated method descriptor has an unknown callback kind");
			return false;
		}
		if (Descriptor.Callback == nullptr
			&& Descriptor.CallbackKind == AngelscriptAutoBind::EGeneratedMethodCallbackKind::SharedPointer)
		{
			OutReason = TEXT("generated method descriptor requires a shared-pointer callback");
		}
		if (Descriptor.BorrowedObjectCallback == nullptr
			&& Descriptor.CallbackKind == AngelscriptAutoBind::EGeneratedMethodCallbackKind::BorrowedObject)
		{
			OutReason = TEXT("generated method descriptor requires a borrowed-object callback");
		}
		if (Descriptor.CallbackKind == AngelscriptAutoBind::EGeneratedMethodCallbackKind::SharedPointer
			&& Descriptor.BorrowedObjectCallback != nullptr)
		{
			OutReason = TEXT("generated method descriptor has a mismatched borrowed-object callback slot");
		}
		if (Descriptor.CallbackKind == AngelscriptAutoBind::EGeneratedMethodCallbackKind::BorrowedObject
			&& Descriptor.Callback != nullptr)
		{
			OutReason = TEXT("generated method descriptor has a mismatched shared-pointer callback slot");
		}
		return OutReason.IsEmpty();
	}

	bool ValidateGeneratedValueTypeDescriptorShape(
		const AngelscriptAutoBind::FGeneratedValueTypeDescriptor& Descriptor,
		FString& OutReason)
	{
		OutReason.Reset();
		if (Descriptor.StableId.IsEmpty())
		{
			OutReason = TEXT("generated value type descriptor requires a stable id");
			return false;
		}
		if (Descriptor.ScriptName.IsEmpty())
		{
			OutReason = TEXT("generated value type descriptor requires an exact script name");
			return false;
		}
		if (!Descriptor.ScriptStruct.IsValid())
		{
			OutReason = TEXT("generated value type descriptor requires a reflected UScriptStruct");
			return false;
		}
		return true;
	}

	bool ValidateGeneratedVirtualOverrideDescriptorShape(
		const AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor& Descriptor,
		FString& OutReason)
	{
		OutReason.Reset();
		if (Descriptor.StableId.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires a stable id");
			return false;
		}
		if (Descriptor.NativeClassPath.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires a native class path");
			return false;
		}
		if (Descriptor.BridgeClassPath.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires a bridge class path");
			return false;
		}
		if (Descriptor.ScriptModule.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires a script module");
			return false;
		}
		if (Descriptor.ScriptMethodName.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires a script method name");
			return false;
		}
		if (Descriptor.CanonicalSignature != AngelscriptAutoBind::Foundation::MakeSignature(Descriptor.ReturnDeclaration, Descriptor.ParameterDeclarations)
			|| Descriptor.ParameterDeclarations.ContainsByPredicate([](const FString& P)
			{
				return !AngelscriptAutoBind::Foundation::IsReferenceDeclaration(P)
					&& P != TEXT("float") && P != TEXT("bool");
			}))
		{
			OutReason = TEXT("generated virtual override descriptor requires an exact return and parameter signature");
			return false;
		}
		if (Descriptor.Provenance.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires provenance");
			return false;
		}
		if (Descriptor.Fingerprint.IsEmpty())
		{
			OutReason = TEXT("generated virtual override descriptor requires a fingerprint");
			return false;
		}
		return true;
	}

	bool RegisterGeneratedMethodDescriptors(uint64 Epoch, FString& OutReason)
	{
		if (!IsInGameThread())
		{
			OutReason = TEXT("generated method registration requires the game thread");
			return false;
		}
		if (!AngelscriptAutoBind::Foundation::IsCurrentRuntimeEpoch(
			AngelscriptAutoBind::Foundation::FRuntimeEpochToken{Epoch}))
		{
			OutReason = TEXT("generated method registration received a stale Runtime epoch");
			return false;
		}
		if (!AngelscriptAutoBind::Foundation::IsBindingEnabled())
		{
			// Generated direct shards are compiled out in disabled mode.  Keep this
			// guard fail-closed if a caller violates that compile-time contract.
			if (GeneratedMethodDescriptors.Num() != 0)
			{
				OutReason = TEXT("generated method descriptors were submitted while direct binding is disabled");
				return false;
			}
			return true;
		}
		if (!FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData())
		{
			OutReason = TEXT("generated method registration requires an initialized Runtime manager");
			return false;
		}

		FAngelscriptManager& Manager = FAngelscriptManager::Get();
		asIScriptEngine* Engine = Manager.GetScriptEngine();
		for (const AngelscriptAutoBind::FGeneratedMethodDescriptor& Descriptor : GeneratedMethodDescriptors)
		{
			if (Descriptor.Epoch == 0 || Descriptor.Epoch != Epoch)
			{
				OutReason = FString::Printf(
					TEXT("generated method %s rejected: registration epoch is stale or mismatched"),
					*Descriptor.StableId);
				return false;
			}
			FTCHARToUTF8 ScriptClassUtf8(*Descriptor.ScriptClass);
			if (Engine == nullptr || Engine->GetTypeInfoByName(ScriptClassUtf8.Get()) == nullptr)
			{
				OutReason = FString::Printf(
					TEXT("generated method %s rejected: script class '%s' is missing"),
					*Descriptor.StableId, *Descriptor.ScriptClass);
				return false;
			}

			FAngelscriptBinds Binds = FAngelscriptBinds::ExistingClass(Descriptor.ScriptClass);
			int FunctionId = -1;
			if (Descriptor.CallbackKind == AngelscriptAutoBind::EGeneratedMethodCallbackKind::SharedPointer)
				FunctionId = Binds.Method(Descriptor.ScriptDeclaration, Descriptor.Callback);
			else
				FunctionId = Binds.Method(Descriptor.ScriptDeclaration, Descriptor.BorrowedObjectCallback);
			// A free callback receives the script object as its first native
			// argument.  Mark the just-attempted bind exactly as the Runtime's
			// FUNC_NOJIT bindings do, including when the bind returns an error.
			FAngelscriptBinds::PreviousBindPassScriptObjectTypeAsFirstParam();
			if (FunctionId < 0)
			{
				OutReason = FString::Printf(
					TEXT("generated method %s rejected: registration failed for '%s::%s' (result %d)"),
					*Descriptor.StableId, *Descriptor.ScriptClass, *Descriptor.ScriptDeclaration, FunctionId);
				return false;
			}
		}
		return true;
	}

	bool RegisterGeneratedValueTypeDescriptors(uint64 Epoch, FString& OutReason)
	{
		if (!IsInGameThread())
		{
			OutReason = TEXT("generated value type registration requires the game thread");
			return false;
		}
		if (!AngelscriptAutoBind::Foundation::IsCurrentRuntimeEpoch(
			AngelscriptAutoBind::Foundation::FRuntimeEpochToken{Epoch}))
		{
			OutReason = TEXT("generated value type registration received a stale Runtime epoch");
			return false;
		}
		if (!AngelscriptAutoBind::Foundation::IsBindingEnabled())
		{
			if (GeneratedValueTypeDescriptors.Num() != 0)
			{
				OutReason = TEXT("generated value type descriptors were submitted while direct binding is disabled");
				return false;
			}
			return true;
		}
		// Foundation owns all Runtime bind/type contacts. Adapter only forwards
		// SDK-free descriptors and validates the value-only result through the
		// Foundation public surface.
		for (const AngelscriptAutoBind::FGeneratedValueTypeDescriptor& Descriptor : GeneratedValueTypeDescriptors)
		{
			UScriptStruct* ScriptStruct = Descriptor.ScriptStruct.Get();
			if (ScriptStruct == nullptr)
			{
				OutReason = FString::Printf(
					TEXT("generated value type %s rejected: reflected UScriptStruct expired before registration"),
					*Descriptor.StableId);
				return false;
			}
			AngelscriptAutoBind::Foundation::FReflectedStructTypeRegistrationRequest Request;
			Request.ScriptName = Descriptor.ScriptName;
			Request.ScriptStruct = ScriptStruct;
			Request.bReflectionIsPOD = Descriptor.bReflectionIsPOD;
			AngelscriptAutoBind::Foundation::FReflectedStructTypeRegistrationResult Result;
			if (!AngelscriptAutoBind::Foundation::RegisterReflectedStructType(Request, Epoch, Result)
				|| !Result.bRegistered)
			{
				OutReason = FString::Printf(
					TEXT("generated value type %s rejected by Foundation: %s"),
					*Descriptor.StableId, *Result.Reason);
				return false;
			}
			if (!Result.Type.Token.IsValid())
			{
				OutReason = FString::Printf(
					TEXT("generated value type %s returned an invalid Foundation type token"),
					*Descriptor.StableId);
				return false;
			}

			AngelscriptAutoBind::Foundation::FTypeSnapshot ByDeclaration;
			if (!AngelscriptAutoBind::Foundation::ResolveTypeByDeclaration(
				Result.Type.CanonicalDeclaration, ByDeclaration)
				|| ByDeclaration.Token != Result.Type.Token)
			{
				OutReason = FString::Printf(
					TEXT("generated value type %s failed Foundation declaration round-trip"),
					*Descriptor.StableId);
				return false;
			}
			AngelscriptAutoBind::Foundation::FTypeSnapshot ByToken;
			if (!AngelscriptAutoBind::Foundation::ResolveTypeByToken(Result.Type.Token, ByToken)
				|| ByToken.CanonicalDeclaration != Result.Type.CanonicalDeclaration)
			{
				OutReason = FString::Printf(
					TEXT("generated value type %s failed Foundation token round-trip"),
					*Descriptor.StableId);
				return false;
			}

			AngelscriptAutoBind::Foundation::FTypeOperationHandle Operations;
			AngelscriptAutoBind::Foundation::FTypeOperationsSnapshot OperationSnapshot;
			if (!AngelscriptAutoBind::Foundation::AcquireTypeOperations(
				Result.Type.Token, Operations, OperationSnapshot)
				|| !OperationSnapshot.IsLifecycleComplete()
				|| !AngelscriptAutoBind::Foundation::IsTypeOperationForToken(Operations, Result.Type.Token))
			{
				OutReason = FString::Printf(
					TEXT("generated value type %s failed Foundation operation acquisition"),
					*Descriptor.StableId);
				return false;
			}
		}
		return true;
	}
}

namespace AngelscriptAutoBind
{
	void RecordGeneratedBindingSkip(const TCHAR* Id, const TCHAR* Reason)
	{
		check(IsInGameThread());
		GeneratedBindingSkips.Add(Id, Reason);
	}

	const TMap<FString, FString>& GetGeneratedBindingSkips()
	{
		check(IsInGameThread());
		return GeneratedBindingSkips;
	}

	bool InstallDynamicTagPolicy(
		FDynamicTagPolicyCallback Callback,
		FDynamicTagPolicyOwnerHandle& OutOwner)
	{
		if (!IsInGameThread() || !Callback || bDynamicTagPolicyInstalled)
		{
			return false;
		}
		uint64 OwnerValue = 0;
		if (!AllocateDynamicTagPolicyOwner(OwnerValue))
		{
			return false;
		}
		DynamicTagPolicy = MoveTemp(Callback);
		OutOwner = FDynamicTagPolicyOwnerHandle{};
		OutOwner.Value = OwnerValue;
		DynamicTagPolicyOwner.Value = OwnerValue;
		bDynamicTagPolicyInstalled = true;
		return true;
	}

	#if WITH_DEV_AUTOMATION_TESTS
	uint64 GetDynamicTagPolicyOwnerCounterForTesting()
	{
		return IsInGameThread() ? NextDynamicTagPolicyOwner.load(std::memory_order_relaxed) : 0;
	}

	void SetDynamicTagPolicyOwnerCounterForTesting(uint64 Value)
	{
		if (!IsInGameThread())
		{
			return;
		}
		NextDynamicTagPolicyOwner.store(Value, std::memory_order_relaxed);
	}

	bool AllocateDynamicTagPolicyOwnerForTesting(uint64& OutOwner)
	{
		OutOwner = 0;
		if (!IsInGameThread())
		{
			return false;
		}
		return AllocateDynamicTagPolicyOwner(OutOwner);
	}
#endif

	bool ClearDynamicTagPolicy(const FDynamicTagPolicyOwnerHandle& Owner)
	{
		if (!IsInGameThread() || !bDynamicTagPolicyInstalled || !Owner.IsValid()
			|| DynamicTagPolicyOwner.Value != Owner.Value)
		{
			return false;
		}
		DynamicTagPolicy = nullptr;
		DynamicTagPolicyOwner = FDynamicTagPolicyOwnerHandle{};
		bDynamicTagPolicyInstalled = false;
		return true;
	}

	bool IsDynamicTagPolicyInstalled()
	{
		return IsInGameThread() && bDynamicTagPolicyInstalled && static_cast<bool>(DynamicTagPolicy);
	}

	bool RequestDynamicTagPolicy(
		const FDynamicTagPolicyRequest& Request,
		FDynamicTagPolicyResult& OutResult)
	{
		OutResult = FDynamicTagPolicyResult{};
		if (!IsInGameThread())
		{
			OutResult.Reason = TEXT("dynamic-tag-policy-off-thread");
			return false;
		}
		if (!bDynamicTagPolicyInstalled || !DynamicTagPolicy)
		{
			OutResult.Reason = TEXT("dynamic-tag-policy-missing");
			return false;
		}
		const bool bWireValidation = Request.Operation == EDynamicTagPolicyOperation::ValidateWire;
		if (Request.Epoch == 0 || (!bWireValidation
			&& (Request.FamilyKey.IsEmpty() || Request.StaticTypeKey.IsEmpty())))
		{
			OutResult.Reason = TEXT("dynamic-tag-policy-invalid-request");
			return false;
		}
		if (!DynamicTagPolicy(Request, OutResult))
		{
			if (OutResult.Reason.IsEmpty())
			{
				OutResult.Reason = TEXT("dynamic-tag-policy-rejected");
			}
			return false;
		}
		if (Request.Operation != EDynamicTagPolicyOperation::RecordLogicalDelivery
			&& !OutResult.Wire.IsWellFormed())
		{
			OutResult = FDynamicTagPolicyResult{};
			OutResult.Reason = TEXT("dynamic-tag-policy-invalid-wire");
			return false;
		}
		OutResult.bSuccess = true;
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool RunDynamicTagPolicyOverrideForTesting(
		FDynamicTagPolicyCallback Override,
		FDynamicTagPolicyTestBody Body)
	{
		if (!IsInGameThread() || !Override || !Body)
		{
			return false;
		}
		FDynamicTagPolicyCallback SavedPolicy = MoveTemp(DynamicTagPolicy);
		FDynamicTagPolicyOwnerHandle SavedOwner = DynamicTagPolicyOwner;
		const bool bSavedInstalled = bDynamicTagPolicyInstalled;
		DynamicTagPolicy = MoveTemp(Override);
		DynamicTagPolicyOwner = FDynamicTagPolicyOwnerHandle{};
		bDynamicTagPolicyInstalled = true;
		Body();
		DynamicTagPolicy = MoveTemp(SavedPolicy);
		DynamicTagPolicyOwner = SavedOwner;
		bDynamicTagPolicyInstalled = bSavedInstalled;
		return true;
	}
#endif

	namespace
	{
		bool ValidatePointerTagForAttachment(const Foundation::FPointerTagWire& Wire)
		{
			if (!IsInGameThread() || !Wire.IsWellFormed())
			{
				return false;
			}
			FDynamicTagPolicyRequest Request;
			Request.Operation = EDynamicTagPolicyOperation::ValidateWire;
			Request.Epoch = Wire.Epoch;
			Request.Input = Wire;
			FDynamicTagPolicyResult Result;
			return RequestDynamicTagPolicy(Request, Result)
				&& Result.bSuccess
				&& Result.Wire.Session == Wire.Session
				&& Result.Wire.Capability == Wire.Capability
				&& Result.Wire.Epoch == Wire.Epoch;
		}
	}

	bool AttachPointerTag(
		Foundation::FScriptBorrowedPointer& Pointer,
		const Foundation::FPointerTagWire& Wire)
	{
		return ValidatePointerTagForAttachment(Wire) && Pointer.AttachValidatedPointerTag(Wire);
	}

	bool AttachPointerTag(
		Foundation::FScriptSharedPointer& Pointer,
		const Foundation::FPointerTagWire& Wire)
	{
		return ValidatePointerTagForAttachment(Wire) && Pointer.AttachValidatedPointerTag(Wire);
	}

	bool AttachPointerTag(
		Foundation::FScriptWeakPointer& Pointer,
		const Foundation::FPointerTagWire& Wire)
	{
		return ValidatePointerTagForAttachment(Wire) && Pointer.AttachValidatedPointerTag(Wire);
	}

	bool AttachPointerTag(
		Foundation::FScriptUniquePointer& Pointer,
		const Foundation::FPointerTagWire& Wire)
	{
		return ValidatePointerTagForAttachment(Wire) && Pointer.AttachValidatedPointerTag(Wire);
	}

	namespace
	{
		template <typename TPointer>
		bool ReadPointerTagValue(const TPointer& Pointer, Foundation::FPointerTagWire& OutWire)
		{
			OutWire = Foundation::FPointerTagWire{};
			if (!IsInGameThread())
			{
				return false;
			}
			Foundation::FPointerTagSnapshot Snapshot;
			if (!Pointer.GetPointerTag(Snapshot))
			{
				return false;
			}
			OutWire = Snapshot.Wire;
			return OutWire.IsWellFormed() && ValidatePointerTagForAttachment(OutWire);
		}
	}

	bool ReadPointerTag(
		const Foundation::FScriptBorrowedPointer& Pointer,
		Foundation::FPointerTagWire& OutWire)
	{
		return ReadPointerTagValue(Pointer, OutWire);
	}

	bool ReadPointerTag(
		const Foundation::FScriptSharedPointer& Pointer,
		Foundation::FPointerTagWire& OutWire)
	{
		return ReadPointerTagValue(Pointer, OutWire);
	}

	bool ReadPointerTag(
		const Foundation::FScriptWeakPointer& Pointer,
		Foundation::FPointerTagWire& OutWire)
	{
		return ReadPointerTagValue(Pointer, OutWire);
	}

	bool ReadPointerTag(
		const Foundation::FScriptUniquePointer& Pointer,
		Foundation::FPointerTagWire& OutWire)
	{
		return ReadPointerTagValue(Pointer, OutWire);
	}

	void ConfigureFoundationBindingEnabled(bool bEnabled)
	{
		Foundation::ConfigureBindingEnabled(bEnabled);
	}

	bool IsFoundationBindingEnabled()
	{
		return Foundation::IsBindingEnabled();
	}

	FAdapterCapabilities GetAdapterCapabilities()
	{
		return FAdapterCapabilities{false, true};
	}

	FReflectedFunctionProbe ProbeReflectedFunction(const void* NativeFunction)
	{
		return NativeFunction != nullptr ? FReflectedFunctionProbe{} : FReflectedFunctionProbe{};
	}

	EAdapterOverrideInvocationResult InvokeOverride(const FAdapterOverrideInvocationRequest& Request)
	{
		if (!IsInGameThread())
		{
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}
		if (Request.Object == nullptr || !IsValid(Request.Object)
			|| Request.Object->IsUnreachable()
			|| Request.Object->HasAnyFlags(
				RF_ClassDefaultObject | RF_ArchetypeObject | RF_BeginDestroyed | RF_FinishDestroyed))
		{
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}
		UWorld* World = Request.Object->GetWorld();
		if (!IsValid(World) || World->IsUnreachable()
			|| World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
		{
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}
		if (Request.StableId.IsEmpty()
			|| Request.NativeClassPath.IsEmpty() || Request.BridgeClassPath.IsEmpty()
			|| Request.ScriptModule.IsEmpty() || Request.ScriptMethodName.IsEmpty()
			|| Request.CanonicalSignature != Foundation::MakeSignature(Request.ReturnDeclaration, Request.ParameterDeclarations)
			|| Request.Provenance.IsEmpty() || Request.Fingerprint.IsEmpty()
			|| Request.Epoch == 0
			|| Foundation::GetRuntimeEpoch() != Request.Epoch
			|| !Foundation::IsCurrentRuntimeEpoch(Foundation::FRuntimeEpochToken{Request.Epoch}))
		{
			return Request.Epoch == 0
				|| Foundation::GetRuntimeEpoch() != Request.Epoch
				|| !Foundation::IsCurrentRuntimeEpoch(Foundation::FRuntimeEpochToken{Request.Epoch})
				? EAdapterOverrideInvocationResult::LifecycleRejected
				: EAdapterOverrideInvocationResult::NotExecuted;
		}

		UClass* NativeClass = FindObject<UClass>(nullptr, *Request.NativeClassPath);
		UClass* BridgeClass = FindObject<UClass>(nullptr, *Request.BridgeClassPath);
		if (NativeClass == nullptr || BridgeClass == nullptr
			|| !Request.Object->IsA(NativeClass) || !Request.Object->IsA(BridgeClass))
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}

		if (!FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData()
			|| !FAngelscriptManager::bIsInitialCompileFinished
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (FAngelscriptManager::bIsHotReloading)
		{
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}

		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		if (Engine == nullptr)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		UClass* ScriptClass = Request.Object->GetClass();
		while (ScriptClass != nullptr && DirectScriptType(ScriptClass) == nullptr)
		{
			ScriptClass = ScriptClass->GetSuperClass();
		}
		if (ScriptClass == nullptr)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		asITypeInfo* ScriptType = DirectScriptType(ScriptClass);
		asIScriptModule* OwnerModule = ScriptType->GetModule();
		if (ScriptType->GetEngine() != Engine || OwnerModule == nullptr
			|| OwnerModule->GetEngine() != Engine)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		TSharedPtr<FAngelscriptModuleDesc> ModuleDesc = FAngelscriptManager::Get().GetModule(OwnerModule);
		TSharedPtr<FAngelscriptClassDesc> ClassDesc = ModuleDesc.IsValid()
			? ModuleDesc->GetClass(ScriptType)
			: nullptr;
		if (!ClassDesc.IsValid() || ClassDesc->Class != ScriptClass)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}

		const FString MethodDeclaration = FString::Printf(
			TEXT("%s %s(%s)"), *Request.ReturnDeclaration, *Request.ScriptMethodName, *FString::Join(Request.ParameterDeclarations, TEXT(",")));
		FTCHARToUTF8 MethodDeclarationUtf8(*MethodDeclaration);
		asIScriptFunction* Method = ScriptType->GetMethodByDecl(MethodDeclarationUtf8.Get());
		if (Request.ParameterDeclarations.Num() > 0 || Request.ReturnKind != Foundation::EScriptReturnKind::None)
		{
			Method = nullptr;
			for (asUINT I = 0; I < ScriptType->GetMethodCount(); ++I)
			{
				asIScriptFunction* Candidate = ScriptType->GetMethodByIndex(I);
				if (Candidate != nullptr && Candidate->GetName() != nullptr
					&& FString(UTF8_TO_TCHAR(Candidate->GetName())) == Request.ScriptMethodName
					&& Foundation::ValidateScriptReferenceArguments(Candidate, Request.Arguments)
					&& Foundation::ValidateScriptReturn(Candidate, Request.Return))
				{
					if (Method != nullptr) return EAdapterOverrideInvocationResult::NotExecuted;
					Method = Candidate;
				}
			}
		}
		if (Method == nullptr || Method->GetFuncType() != asFUNC_SCRIPT
			|| Method->GetObjectType() == nullptr || Method->GetParamCount() != uint32(Request.ParameterDeclarations.Num()))
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		asIScriptModule* MethodModule = Method->GetModule();
		asITypeInfo* MethodType = Method->GetObjectType();
		const char* MethodName = Method->GetName();
		if (Method->GetEngine() != Engine || MethodType->GetEngine() != Engine
			|| MethodModule == nullptr || MethodModule != MethodType->GetModule()
			|| MethodModule->GetEngine() != Engine
			|| MethodName == nullptr
			|| FString(UTF8_TO_TCHAR(MethodName)) != Request.ScriptMethodName)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		UClass* MethodClass = ScriptClass;
		while (MethodClass != nullptr && DirectScriptType(MethodClass) != MethodType)
		{
			MethodClass = MethodClass->GetSuperClass();
		}
		TSharedPtr<FAngelscriptModuleDesc> MethodModuleDesc = FAngelscriptManager::Get().GetModule(MethodModule);
		TSharedPtr<FAngelscriptClassDesc> MethodClassDesc = MethodModuleDesc.IsValid()
			? MethodModuleDesc->GetClass(MethodType)
			: nullptr;
		if (MethodClass == nullptr || !MethodClassDesc.IsValid() || MethodClassDesc->Class != MethodClass)
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (Request.Return.Declaration != Request.ReturnDeclaration || Request.Return.Kind != Request.ReturnKind
			|| !Foundation::ValidateScriptReturn(Method, Request.Return))
		{
			return EAdapterOverrideInvocationResult::NotExecuted;
		}

		Foundation::FScriptInvocationRequest InvocationRequest;
		InvocationRequest.Object = Request.Object;
		InvocationRequest.Function = Method;
		InvocationRequest.RequestedReturn = Request.ReturnKind;
		InvocationRequest.Return = Request.Return;
		if (Request.Arguments.Num() != Request.ParameterDeclarations.Num()) return EAdapterOverrideInvocationResult::NotExecuted;
		for (int32 I = 0; I < Request.Arguments.Num(); ++I)
		{
			if (Request.Arguments[I].Declaration != Request.ParameterDeclarations[I]) return EAdapterOverrideInvocationResult::NotExecuted;
		}
		InvocationRequest.Arguments = Request.Arguments;
		const FObjectKey ObjectKey(Request.Object);
		const FString TargetKey = Request.StableId;
		if (ActiveVoidTargets.FindOrAdd(ObjectKey).Contains(TargetKey)) return EAdapterOverrideInvocationResult::Failed;
		ActiveVoidTargets.FindOrAdd(ObjectKey).Add(TargetKey);
		ON_SCOPE_EXIT
		{
			if (auto* Targets = ActiveVoidTargets.Find(ObjectKey))
			{
				Targets->Remove(TargetKey);
				if (Targets->IsEmpty()) ActiveVoidTargets.Remove(ObjectKey);
			}
		};
		const Foundation::FScriptInvocationResult InvocationResult =
			Foundation::InvokeScriptFunction(InvocationRequest);
		switch (InvocationResult.Status)
		{
		case Foundation::EScriptInvocationStatus::Executed:
			return EAdapterOverrideInvocationResult::Executed;
		case Foundation::EScriptInvocationStatus::Failed:
			return EAdapterOverrideInvocationResult::Failed;
		default:
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
	}

	bool TryInvokeOverride(const FAdapterOverrideInvocationRequest& Request)
	{
		return InvokeOverride(Request) == EAdapterOverrideInvocationResult::Executed;
	}

	bool InvokeInputTriggerSupportedEventsOverride(
		const UObject* Object,
		uint64 ExpectedEpoch,
		uint8& OutValue,
		FString& OutDiagnostic)
	{
		OutValue = 1;
		OutDiagnostic.Reset();
		if (!IsInGameThread())
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: off-thread");
			return false;
		}
		if (Object == nullptr || !IsValid(Object) || Object->IsUnreachable()
			|| Object->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject
				| RF_BeginDestroyed | RF_FinishDestroyed))
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: invalid-object");
			return false;
		}
		if (ExpectedEpoch == 0 || Foundation::GetRuntimeEpoch() != ExpectedEpoch
			|| !Foundation::IsCurrentRuntimeEpoch(Foundation::FRuntimeEpochToken{ExpectedEpoch}))
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: stale-epoch");
			return false;
		}
		if (!FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData()
			|| !FAngelscriptManager::bIsInitialCompileFinished
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: runtime-unavailable");
			return false;
		}
		if (FAngelscriptManager::bIsHotReloading)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: hot-reload");
			return false;
		}

		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		UClass* ObjectClass = Object->GetClass();
		if (Engine == nullptr || ObjectClass == nullptr || DirectScriptType(ObjectClass) == nullptr)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: script-class-missing");
			return false;
		}
		asITypeInfo* ScriptType = DirectScriptType(ObjectClass);
		asIScriptModule* OwnerModule = ScriptType->GetModule();
		if (ScriptType->GetEngine() != Engine || OwnerModule == nullptr
			|| OwnerModule->GetEngine() != Engine)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: script-identity-mismatch");
			return false;
		}
		TSharedPtr<FAngelscriptModuleDesc> ModuleDesc = FAngelscriptManager::Get().GetModule(OwnerModule);
		TSharedPtr<FAngelscriptClassDesc> ClassDesc = ModuleDesc.IsValid()
			? ModuleDesc->GetClass(ScriptType) : nullptr;
		if (!ClassDesc.IsValid() || ClassDesc->Class != ObjectClass)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: unpublished-script-class");
			return false;
		}

		FTCHARToUTF8 DeclarationUtf8(TEXT("ETriggerEventsSupported GetSupportedTriggerEvents_Native() const"));
		FTCHARToUTF8 EnumUtf8(TEXT("ETriggerEventsSupported"));
		asIScriptFunction* Method = ScriptType->GetMethodByDecl(DeclarationUtf8.Get());
		asDWORD ReturnFlags = asTM_NONE;
		const int32 ExpectedEnumTypeId = Engine->GetTypeIdByDecl(EnumUtf8.Get());
		const bool bExactMethod = Method != nullptr
			&& Method->GetFuncType() == asFUNC_SCRIPT
			&& Method->GetEngine() == Engine
			&& Method->GetObjectType() == ScriptType
			&& Method->GetModule() == OwnerModule
			&& Method->GetModule()->GetEngine() == Engine
			&& Method->GetName() != nullptr
			&& FString(UTF8_TO_TCHAR(Method->GetName())) == TEXT("GetSupportedTriggerEvents_Native")
			&& Method->IsReadOnly()
			&& Method->GetParamCount() == 0
			&& Method->GetReturnTypeId(&ReturnFlags) == ExpectedEnumTypeId
			&& ReturnFlags == asTM_NONE;
		if (!bExactMethod)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: exact-script-signature-missing");
			return false;
		}
		Foundation::FScriptInvocationRequest Request;
		Request.Object = const_cast<UObject*>(Object);
		Request.Function = Method;
		Request.RequestedReturn = Foundation::EScriptReturnKind::DWord;
		return RunInputTriggerSupportedEventsAdapterRecursionGuard(
			[&Request](uint8& GuardedValue, FString& GuardedDiagnostic)
			{
				const Foundation::FScriptInvocationResult Result = Foundation::InvokeScriptFunction(Request);
				if (Result.Status != Foundation::EScriptInvocationStatus::Executed
					|| Result.ReturnKind != Foundation::EScriptReturnKind::DWord
					|| Result.ReturnValue > 7)
				{
					GuardedDiagnostic = Result.Status == Foundation::EScriptInvocationStatus::Failed
						? TEXT("input-trigger-events failed: script-execution-failed")
						: TEXT("input-trigger-events rejected: dword-return-invalid");
					return false;
				}
				GuardedValue = static_cast<uint8>(Result.ReturnValue);
				return true;
			},
			OutValue,
			OutDiagnostic);
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool ExerciseInputTriggerSupportedEventsAdapterProductionRouteForTesting(
		FInputTriggerSupportedEventsAdapterTestCallback Callback,
		uint8& OutValue,
		FString& OutDiagnostic)
	{
		if (!IsInGameThread() || !Callback)
		{
			OutValue = 1;
			OutDiagnostic = TEXT("input-trigger-events rejected: callback-unavailable");
			return false;
		}
		return RunInputTriggerSupportedEventsAdapterRecursionGuard(Callback, OutValue, OutDiagnostic);
	}
#endif

	EAdapterOverrideInvocationResult InvokeGameplayTagAssetInterfaceOverride(
		const FAdapterOverrideInvocationRequest& Request, const UObject* Object,
		FGameplayTagContainer& OutTags, FString& OutDiagnostic)
	{
		ResetProjectOutReference(FName(*Request.ScriptModule), &OutTags);
		OutDiagnostic.Reset();
		if (!IsInGameThread())
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: off-thread");
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}
		const FProjectAdapterProvider* Provider = ProjectAdapterProviders.Find(FName(*Request.ScriptModule));
		if (Provider == nullptr || Provider->InvokeOutReference == nullptr)
		{
			OutDiagnostic = TEXT("project typed out-reference provider is unavailable");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		return Provider->InvokeOutReference(Request, Object, &OutTags, OutDiagnostic);
	}

	TArray<FFoundationCapability> GetFoundationCapabilities()
	{
		if (!IsInGameThread())
		{
			return TArray<FFoundationCapability>();
		}
		TArray<FFoundationCapability> Capabilities;
		Capabilities.Reset();
		for (const Foundation::FFoundationBindingCapability& Source : Foundation::GetBindingCapabilities())
		{
			FFoundationCapability Capability;
			Capability.DependencyKey = Source.DependencyKey;
			Capability.Family = Source.Family;
			Capability.bRegistered = Source.bRegistered;
			Capability.bScriptUsable = Source.bScriptUsable;
			Capability.bScriptCallback = Source.bScriptCallbackAvailable;
			Capability.Reason = Source.Reason;
			Capability.bValueUsable = Source.bValueUsable;
			Capability.bNativeInvokeUsable = Source.bNativeInvokeUsable;
			Capability.bScriptCallbackAvailable = Source.bScriptCallbackAvailable;
			Capability.ScriptName = Source.ScriptName;
			Capability.CanonicalSignature = Source.CanonicalSignature;
			Capability.Fingerprint = Source.Fingerprint;
			Capability.Origin = Source.Origin;
			Capability.OwnerModule = Source.OwnerModule;
			Capability.RegisteredEpoch = Source.RegisteredEpoch;
			Capability.CollisionDecision = Source.CollisionDecision;
			Capabilities.Add(MoveTemp(Capability));
		}
		return Capabilities;
	}

	bool RegisterFoundationBindings()
	{
		return Foundation::RegisterBindings();
	}

	bool InstallAutoBindExecutionCallback(FAutoBindExecutionCallback Callback)
	{
		if (!IsInGameThread() || !Callback || CallbackState != EAdapterCallbackState::Uninstalled
			|| bGeneratedMethodUninstallLatch)
		{
			return false;
		}
		if (AutoBindPreCompileHandle.IsValid())
		{
			return false;
		}
		ExecutionCallback = MoveTemp(Callback);
		AutoBindPreCompileHandle = FAngelscriptCodeModule::GetPreCompile().AddLambda(
			[]()
			{
				if (!IsInGameThread())
				{
					return;
				}
				if (CallbackState != EAdapterCallbackState::Installed
					&& CallbackState != EAdapterCallbackState::Succeeded)
				{
					return;
				}
				const uint64 CurrentEpoch = Foundation::GetRuntimeEpoch();
				const uint64 NextEpoch = CurrentEpoch == MAX_uint64 ? 0 : CurrentEpoch + 1;
				const bool bCallbackSucceeded = ExecuteInstalledAutoBindCallback(NextEpoch);
				if (!bCallbackSucceeded)
				{
					const FString DiagnosticText = CallbackDiagnostics.Num() > 0
						? CallbackDiagnostics.Last()
						: TEXT("no callback diagnostic was recorded");
					UE_LOG(
						LogTemp,
						Error,
						TEXT("AngelscriptAutoBind Adapter PreCompile callback failed: state=%s epoch=%llu diagnostic=%s"),
						GetAdapterCallbackStateName(CallbackState),
						NextEpoch,
						*DiagnosticText);
					return;
				}
				UE_LOG(
					LogTemp,
					Display,
					TEXT("AngelscriptAutoBind Adapter PreCompile callback succeeded: epoch=%llu generatedValueTypes=%d generatedMethods=%d generatedVirtualOverrides=%d"),
					NextEpoch,
					GeneratedValueTypeDescriptors.Num(),
					GeneratedMethodDescriptors.Num(),
					GeneratedVirtualOverrideDescriptors.Num());
				// The Runtime PreCompile multicast broadcasts in reverse
				// registration order; late registrants from later-loading
				// modules hook here so they always run after the finalized
				// Foundation binding pass.
				for (const AngelscriptAutoBind::FPostFoundationPassCallback PostCallback : PostFoundationPassCallbacks)
				{
					if (PostCallback != nullptr)
					{
						PostCallback();
					}
				}
			});
		CallbackState = EAdapterCallbackState::Installed;
		CallbackDiagnostics.Add(TEXT("callback installed"));
		return true;
	}

	uint64 GetNextGeneratedMethodEpoch()
	{
		if (!IsInGameThread())
		{
			return 0;
		}
		const uint64 CurrentEpoch = Foundation::GetRuntimeEpoch();
		return CurrentEpoch == MAX_uint64 ? 0 : CurrentEpoch + 1;
	}

	bool IsGeneratedMethodRegisteredForEpoch(const FString& StableId, uint64 Epoch)
	{
		if (!IsInGameThread() || StableId.IsEmpty() || Epoch == 0
			|| CallbackState != EAdapterCallbackState::Succeeded)
		{
			return false;
		}
		const FGeneratedMethodDescriptor* Descriptor = GeneratedMethodDescriptors.FindByPredicate(
			[&StableId](const FGeneratedMethodDescriptor& Candidate)
			{
				return Candidate.StableId == StableId;
			});
		if (Descriptor == nullptr || Descriptor->Epoch != Epoch
			|| Descriptor->ScriptClass.IsEmpty() || Descriptor->ScriptDeclaration.IsEmpty())
		{
			return false;
		}
		if (Descriptor->CallbackKind == EGeneratedMethodCallbackKind::SharedPointer)
		{
			if (Descriptor->Callback == nullptr || Descriptor->BorrowedObjectCallback != nullptr)
				return false;
		}
		else if (Descriptor->CallbackKind == EGeneratedMethodCallbackKind::BorrowedObject)
		{
			if (Descriptor->BorrowedObjectCallback == nullptr || Descriptor->Callback != nullptr)
				return false;
		}
		else
		{
			return false;
		}
		return Foundation::GetRuntimeEpoch() == Epoch
			&& Foundation::IsCurrentRuntimeEpoch(Foundation::FRuntimeEpochToken{Epoch});
	}

	bool UninstallAutoBindExecutionCallback()
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (AutoBindPreCompileHandle.IsValid())
		{
			FAngelscriptCodeModule::GetPreCompile().Remove(AutoBindPreCompileHandle);
			AutoBindPreCompileHandle.Reset();
		}
		ExecutionCallback = nullptr;
		GeneratedValueTypeDescriptors.Empty();
		GeneratedMethodDescriptors.Empty();
		GeneratedVirtualOverrideDescriptors.Empty();
		bGeneratedMethodSubmissionClosed = false;
		bGeneratedVirtualOverrideSubmissionClosed = false;
		bGeneratedMethodUninstallLatch = true;
		CallbackState = EAdapterCallbackState::Uninstalled;
		return true;
	}

	bool RegisterPostFoundationPassCallback(FPostFoundationPassCallback Callback)
	{
		if (!IsInGameThread() || Callback == nullptr || PostFoundationPassCallbacks.Contains(Callback))
		{
			return false;
		}
		PostFoundationPassCallbacks.Add(Callback);
		return true;
	}

	bool UnregisterPostFoundationPassCallback(FPostFoundationPassCallback Callback)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		return PostFoundationPassCallbacks.RemoveSingle(Callback) > 0;
	}

	bool ExecuteInstalledAutoBindCallback(uint64 Epoch)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (CallbackState == EAdapterCallbackState::Succeeded && ExecutionCallback)
		{
			// Native registrations belong to the VM. A script reload renews leases
			// after observing that surface, without committing providers again.
			if (Epoch <= Foundation::GetRuntimeEpoch())
			{
				CallbackDiagnostics.Add(TEXT("epoch refresh rejected: epoch must advance"));
				return false;
			}
			CallbackState = EAdapterCallbackState::Running;
			++CallbackExecutionCount;
			if (!Foundation::BeginRuntimeEpoch(Epoch)
				|| (Foundation::IsBindingEnabled()
					&& (!RegisterFoundationBindings() || !Foundation::FinalizeBindingPassEpoch(Epoch)))
				|| !ExecutionCallback(Epoch))
			{
				CallbackState = EAdapterCallbackState::Failed;
				CallbackDiagnostics.Add(TEXT("epoch refresh rejected: Foundation surface or Core lifecycle failed"));
				return false;
			}
			for (FGeneratedMethodDescriptor& Descriptor : GeneratedMethodDescriptors)
			{
				Descriptor.Epoch = Epoch;
			}
			CallbackState = EAdapterCallbackState::Succeeded;
			CallbackDiagnostics.Add(TEXT("callback epoch refreshed without native re-registration"));
			return true;
		}
		if (CallbackState != EAdapterCallbackState::Installed || !ExecutionCallback)
		{
			CallbackDiagnostics.Add(TEXT("execution rejected: callback is not installed or already terminal"));
			return false;
		}
		CallbackState = EAdapterCallbackState::Running;
		bGeneratedMethodSubmissionClosed = true;
		bGeneratedVirtualOverrideSubmissionClosed = true;
		++CallbackExecutionCount;
		if (!Foundation::BeginRuntimeEpoch(Epoch))
		{
			CallbackState = EAdapterCallbackState::Failed;
			CallbackDiagnostics.Add(TEXT("execution rejected: Foundation runtime epoch was not accepted"));
			return false;
		}
		Foundation::MarkFoundationBindingsOwned();
		if (Foundation::IsBindingEnabled() && !RegisterFoundationBindings())
		{
			CallbackState = EAdapterCallbackState::Failed;
			CallbackDiagnostics.Add(TEXT("execution rejected: Foundation bindings were not registered"));
			return false;
		}
		FString GeneratedValueTypeReason;
		if (!RegisterGeneratedValueTypeDescriptors(Epoch, GeneratedValueTypeReason))
		{
			CallbackState = EAdapterCallbackState::Failed;
			CallbackDiagnostics.Add(FString::Printf(
				TEXT("callback failed: %s"), *GeneratedValueTypeReason));
			return false;
		}
		if (Foundation::IsBindingEnabled() && !Foundation::FinalizeBindingPassEpoch(Epoch))
		{
			CallbackState = EAdapterCallbackState::Failed;
			CallbackDiagnostics.Add(TEXT("execution rejected: Foundation binding pass was not finalized for the current engine and epoch"));
			return false;
		}
		const bool bCoreSuccess = ExecutionCallback(Epoch);
		if (!bCoreSuccess)
		{
			CallbackState = EAdapterCallbackState::Failed;
			CallbackDiagnostics.Add(TEXT("callback failed; generated method registration was not attempted"));
			return false;
		}

		FString GeneratedMethodReason;
		const bool bGeneratedMethodsSuccess = RegisterGeneratedMethodDescriptors(Epoch, GeneratedMethodReason);
		if (!bGeneratedMethodsSuccess)
		{
			CallbackState = EAdapterCallbackState::Failed;
			CallbackDiagnostics.Add(FString::Printf(
				TEXT("callback failed: %s"), *GeneratedMethodReason));
			return false;
		}

		CallbackState = EAdapterCallbackState::Succeeded;
		CallbackDiagnostics.Add(TEXT("callback succeeded"));
		return true;
	}

	EAdapterCallbackState GetAutoBindCallbackState()
	{
		return IsInGameThread() ? CallbackState : EAdapterCallbackState::Uninstalled;
	}

	int32 GetAutoBindCallbackExecutionCount()
	{
		return IsInGameThread() ? CallbackExecutionCount : 0;
	}

	const TArray<FString>& GetAutoBindCallbackDiagnostics()
	{
		return IsInGameThread() ? CallbackDiagnostics : EmptyCallbackDiagnostics;
	}

	bool RegisterProjectAdapterProvider(FName Module, const FProjectAdapterProvider& Provider)
	{
		if (!IsInGameThread() || Module.IsNone() || !Provider.Probe || !Provider.Commit || !Provider.Provenance
			|| ProjectAdapterProviders.Contains(Module) || CallbackState == EAdapterCallbackState::Running
			|| CallbackState == EAdapterCallbackState::Succeeded || CallbackState == EAdapterCallbackState::Failed)
			return false;
		FWriteScopeLock Lock(ProjectAdapterProviderLock);
		ProjectAdapterProviders.Add(Module, Provider);
		return true;
	}

	void UnregisterProjectAdapterProvider(FName Module)
	{
		check(IsInGameThread());
		FWriteScopeLock Lock(ProjectAdapterProviderLock);
		ProjectAdapterProviders.Remove(Module);
	}

	bool ResetProjectOutReference(FName Module, void* Output)
	{
		if (!Output) return false;
		FReadScopeLock Lock(ProjectAdapterProviderLock);
		const FProjectAdapterProvider* Provider = ProjectAdapterProviders.Find(Module);
		if (!Provider || !Provider->ResetOutReference) return false;
		Provider->ResetOutReference(Output);
		return true;
	}

	FAdapterProbeResult ProbeAutoBindRequest(const FAdapterBindingRequest& Request)
	{
		if (!IsInGameThread())
			return {EAdapterProbeState::Unsupported, TEXT("typed adapter probe requires the game thread")};
		const FProjectAdapterProvider* Provider = ProjectAdapterProviders.Find(FName(*Request.ScriptModule));
		return Provider ? Provider->Probe(Request)
			: FAdapterProbeResult{EAdapterProbeState::InvalidRequest, TEXT("adapter module and binding kind do not match")};
	}

	bool RegisterAutoBindRequest(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason)
	{
		if (!IsInGameThread())
		{
			OutReason = TEXT("typed adapter registration requires the game thread");
			return false;
		}
		const FProjectAdapterProvider* Provider = ProjectAdapterProviders.Find(FName(*Request.ScriptModule));
		if (!Provider)
		{
			OutReason = TEXT("adapter module and binding kind do not match");
			return false;
		}
		const bool Result = Provider->Commit(Request, Epoch, OutReason);
		if (Result) MergeProvenance(Provider->Provenance());
		return Result;
	}

	bool SubmitGeneratedMethodDescriptor(
		const FGeneratedMethodDescriptor& Descriptor,
		FString& OutReason)
	{
		OutReason.Reset();
		if (!IsInGameThread())
		{
			OutReason = TEXT("generated method descriptor submission requires the game thread");
			return false;
		}
		if (bGeneratedMethodUninstallLatch || bGeneratedMethodSubmissionClosed || CallbackState == EAdapterCallbackState::Running
			|| CallbackState == EAdapterCallbackState::Succeeded
			|| CallbackState == EAdapterCallbackState::Failed)
		{
			OutReason = bGeneratedMethodUninstallLatch
				? TEXT("generated method descriptor submission is closed after Adapter uninstall")
				: TEXT("generated method descriptor submission is closed after precompile execution started");
			return false;
		}
		if (!ValidateGeneratedMethodDescriptorShape(Descriptor, GetNextGeneratedMethodEpoch(), OutReason))
			return false;
		for (const FGeneratedMethodDescriptor& Existing : GeneratedMethodDescriptors)
		{
			if (Existing.StableId == Descriptor.StableId)
			{
				OutReason = FString::Printf(
					TEXT("generated method descriptor duplicates stable id '%s'"), *Descriptor.StableId);
				return false;
			}
			if (Existing.ScriptClass == Descriptor.ScriptClass
				&& Existing.ScriptDeclaration == Descriptor.ScriptDeclaration)
			{
				OutReason = FString::Printf(
					TEXT("generated method descriptor duplicates class and declaration '%s::%s'"),
					*Descriptor.ScriptClass, *Descriptor.ScriptDeclaration);
				return false;
			}
			if (Existing.Epoch != Descriptor.Epoch
				&& Existing.ScriptClass == Descriptor.ScriptClass)
			{
				OutReason = FString::Printf(
					TEXT("generated method descriptor conflicts with registration epoch for script class '%s'"),
					*Descriptor.ScriptClass);
				return false;
			}
		}
		GeneratedMethodDescriptors.Add(Descriptor);
		return true;
	}

	bool SubmitGeneratedVirtualOverrideDescriptor(
		const FGeneratedVirtualOverrideDescriptor& Descriptor,
		FString& OutReason)
	{
		OutReason.Reset();
		if (!IsInGameThread())
		{
			OutReason = TEXT("generated virtual override descriptor submission requires the game thread");
			return false;
		}
		if (bGeneratedMethodUninstallLatch || bGeneratedVirtualOverrideSubmissionClosed
			|| CallbackState == EAdapterCallbackState::Running
			|| CallbackState == EAdapterCallbackState::Succeeded
			|| CallbackState == EAdapterCallbackState::Failed)
		{
			OutReason = bGeneratedMethodUninstallLatch
				? TEXT("generated virtual override descriptor submission is closed after Adapter uninstall")
				: TEXT("generated virtual override descriptor submission is closed after precompile execution started");
			return false;
		}
		if (!ValidateGeneratedVirtualOverrideDescriptorShape(Descriptor, OutReason))
		{
			return false;
		}
		for (const FGeneratedVirtualOverrideDescriptor& Existing : GeneratedVirtualOverrideDescriptors)
		{
			if (Existing.StableId == Descriptor.StableId)
			{
				OutReason = FString::Printf(
					TEXT("generated virtual override descriptor duplicates stable id '%s'"),
					*Descriptor.StableId);
				return false;
			}
			if (Existing.NativeClassPath == Descriptor.NativeClassPath
				&& Existing.BridgeClassPath == Descriptor.BridgeClassPath
				&& Existing.ScriptModule == Descriptor.ScriptModule
				&& Existing.ScriptMethodName == Descriptor.ScriptMethodName
				&& Existing.CanonicalSignature == Descriptor.CanonicalSignature)
			{
				OutReason = FString::Printf(
					TEXT("generated virtual override descriptor duplicates routing identity '%s::%s'"),
					*Descriptor.ScriptModule, *Descriptor.ScriptMethodName);
				return false;
			}
		}
		GeneratedVirtualOverrideDescriptors.Add(Descriptor);
		return true;
	}

	const TArray<FGeneratedVirtualOverrideDescriptor>&
		GetSubmittedGeneratedVirtualOverrideDescriptors()
	{
		static const TArray<FGeneratedVirtualOverrideDescriptor> EmptyDescriptors;
		return IsInGameThread() ? GeneratedVirtualOverrideDescriptors : EmptyDescriptors;
	}

	bool SubmitGeneratedValueTypeDescriptor(
		const FGeneratedValueTypeDescriptor& Descriptor,
		FString& OutReason)
	{
		OutReason.Reset();
		if (!IsInGameThread())
		{
			OutReason = TEXT("generated value type descriptor submission requires the game thread");
			return false;
		}
		if (bGeneratedMethodUninstallLatch || bGeneratedMethodSubmissionClosed || CallbackState == EAdapterCallbackState::Running
			|| CallbackState == EAdapterCallbackState::Succeeded
			|| CallbackState == EAdapterCallbackState::Failed)
		{
			OutReason = TEXT("generated value type descriptor submission is closed after precompile execution started");
			return false;
		}
		if (!ValidateGeneratedValueTypeDescriptorShape(Descriptor, OutReason))
			return false;
		UScriptStruct* ScriptStruct = Descriptor.ScriptStruct.Get();
		if (ScriptStruct == nullptr
			|| !ScriptStruct->IsValidLowLevelFast()
			|| ScriptStruct->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)
			|| ScriptStruct->GetFName().IsNone()
			|| ScriptStruct->GetPropertiesSize() <= 0)
		{
			OutReason = FString::Printf(
				TEXT("generated value type %s rejected: reflected UScriptStruct is invalid"),
				*Descriptor.StableId);
			return false;
		}
		const bool bReflectedIsPOD = (ScriptStruct->StructFlags & STRUCT_IsPlainOldData) != 0;
		if (Descriptor.bReflectionIsPOD != bReflectedIsPOD)
		{
			OutReason = FString::Printf(
				TEXT("generated value type %s rejected: POD fact disagrees with reflection"),
				*Descriptor.StableId);
			return false;
		}
		for (const FGeneratedValueTypeDescriptor& Existing : GeneratedValueTypeDescriptors)
		{
			if (Existing.StableId == Descriptor.StableId)
			{
				OutReason = FString::Printf(
					TEXT("generated value type descriptor duplicates stable id '%s'"), *Descriptor.StableId);
				return false;
			}
			if (Existing.ScriptName == Descriptor.ScriptName)
			{
				OutReason = FString::Printf(
					TEXT("generated value type descriptor conflicts on script name '%s'"), *Descriptor.ScriptName);
				return false;
			}
			if (Existing.ScriptStruct == Descriptor.ScriptStruct)
			{
				OutReason = FString::Printf(
					TEXT("generated value type descriptor conflicts on reflected struct for '%s'"), *Descriptor.StableId);
				return false;
			}
		}
		GeneratedValueTypeDescriptors.Add(Descriptor);
		return true;
	}

	const TMap<FString, FString>& GetAutoBindProvenanceLedger()
	{
		return IsInGameThread() ? AutoBindProvenanceLedger : EmptyProvenanceLedger;
	}

	bool RecordGameplayTagsGeneratedDirectProvenance(const FString& ScriptQualifiedName, int32 FunctionId)
	{
		const FProjectAdapterProvider* Provider = IsInGameThread() ? ProjectAdapterProviders.Find(FName(TEXT("GameplayTags"))) : nullptr;
		if (!Provider || !Provider->RecordGenerated || !Provider->RecordGenerated(ScriptQualifiedName, FunctionId))
		{
			return false;
		}
		MergeProvenance(Provider->Provenance());
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool ValidateGeneratedMethodDescriptorShapeForTesting(
		const FGeneratedMethodDescriptor& Descriptor,
		uint64 ExpectedEpoch,
		FString& OutReason)
	{
		return ValidateGeneratedMethodDescriptorShape(Descriptor, ExpectedEpoch, OutReason);
	}

	bool ValidateGeneratedVirtualOverrideDescriptorShapeForTesting(
		const FGeneratedVirtualOverrideDescriptor& Descriptor,
		FString& OutReason)
	{
		return ValidateGeneratedVirtualOverrideDescriptorShape(Descriptor, OutReason);
	}

	void ResetGeneratedVirtualOverrideSubmissionsForTesting()
	{
		if (!IsInGameThread())
		{
			return;
		}
		GeneratedVirtualOverrideDescriptors.Empty();
		bGeneratedVirtualOverrideSubmissionClosed = false;
	}

	bool ValidateGeneratedValueTypeDescriptorShapeForTesting(
		const FGeneratedValueTypeDescriptor& Descriptor,
		FString& OutReason)
	{
		return ValidateGeneratedValueTypeDescriptorShape(Descriptor, OutReason);
	}

	bool HasDirectScriptClassIdentity(const UClass* Class)
	{
		return DirectScriptType(Class) != nullptr;
	}

	FGeneratedBridgeScriptProbe ProbeGeneratedBridgeScript(
		const FString& FixtureScriptClassName,
		const FString& BridgeScriptClassName,
		UClass* ExpectedObjectClass,
		const FString& VoidMethodName)
	{
		FGeneratedBridgeScriptProbe Probe;
		if (!IsInGameThread())
		{
			Probe.Reason = TEXT("generated bridge probe requires the game thread");
			return Probe;
		}
		if (FixtureScriptClassName.IsEmpty() || BridgeScriptClassName.IsEmpty()
			|| ExpectedObjectClass == nullptr || VoidMethodName.IsEmpty())
		{
			Probe.Reason = TEXT("generated bridge probe has an invalid request");
			return Probe;
		}
		if (!FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData()
			|| FAngelscriptManager::bIsHotReloading
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			Probe.Reason = TEXT("public Angelscript manager seam is unavailable");
			return Probe;
		}

		FAngelscriptManager& Manager = FAngelscriptManager::Get();
		asIScriptEngine* Engine = Manager.GetScriptEngine();
		if (Engine == nullptr || DirectScriptType(ExpectedObjectClass) == nullptr)
		{
			Probe.Reason = TEXT("fixture UObject has no public script identity");
			return Probe;
		}
		asITypeInfo* FixtureScriptType = DirectScriptType(ExpectedObjectClass);
		Probe.bFixtureIsScriptClass = FixtureScriptType->GetEngine() == Engine;
		if (!Probe.bFixtureIsScriptClass)
		{
			Probe.Reason = TEXT("fixture UObject script identity belongs to another engine");
			return Probe;
		}

		// Name lookup is retained only as a diagnostic cross-check.  UE-AS fork's
		// authoritative identity is the public direct class-state association; class
		// names can differ while a published descriptor remains valid.
		(void)Manager.GetClass(FixtureScriptClassName);

		FTCHARToUTF8 BridgeScriptNameUtf8(*BridgeScriptClassName);
		asITypeInfo* BridgeScriptType = Engine->GetTypeInfoByName(BridgeScriptNameUtf8.Get());
		Probe.bShadowsBridgeClass = BridgeScriptType != nullptr
			&& FixtureScriptType->ShadowsFrom(BridgeScriptType);

		UASClass* FixtureASClass = Cast<UASClass>(ExpectedObjectClass);
		asITypeInfo* DirectScriptType = FixtureASClass != nullptr
			? GetDirectAngelscriptClassScriptType(FixtureASClass)
			: nullptr;
		Probe.bDirectObjectAssociation = FixtureASClass != nullptr
			&& DirectScriptType == FixtureScriptType;

		TSharedPtr<FAngelscriptModuleDesc> FixtureModule =
			Manager.GetModule(FixtureScriptType->GetModule());
		TSharedPtr<FAngelscriptClassDesc> PublishedClassDesc = FixtureModule.IsValid()
			? FixtureModule->GetClass(FixtureScriptType)
			: nullptr;
		Probe.bPublishedDescriptorAssociation = PublishedClassDesc.IsValid()
			&& PublishedClassDesc->Class == ExpectedObjectClass;
		Probe.bFixtureFound = Probe.bPublishedDescriptorAssociation;
		if (!Probe.bFixtureFound)
		{
			Probe.Reason = TEXT("fixture script identity has no published descriptor association");
			return Probe;
		}

		const FString MethodDeclaration = FString::Printf(TEXT("void %s()"), *VoidMethodName);
		FTCHARToUTF8 MethodDeclarationUtf8(*MethodDeclaration);
		asIScriptFunction* Method = FixtureScriptType->GetMethodByDecl(MethodDeclarationUtf8.Get());
		asIScriptModule* FixtureModuleHandle = FixtureScriptType->GetModule();
		asIScriptModule* MethodModule = Method != nullptr ? Method->GetModule() : nullptr;
		FTCHARToUTF8 VoidTypeUtf8(TEXT("void"));
		asDWORD ReturnFlags = asTM_NONE;
		Probe.bExactVoidMethod = Method != nullptr
			&& Method->GetFuncType() == asFUNC_SCRIPT
			&& Method->GetEngine() == Engine
			&& Method->GetObjectType() == FixtureScriptType
			&& Method->GetParamCount() == 0
			&& MethodModule != nullptr
			&& MethodModule == FixtureModuleHandle
			&& Method->GetName() != nullptr
			&& FString(UTF8_TO_TCHAR(Method->GetName())) == VoidMethodName
			&& !Method->IsReadOnly()
			&& Method->GetReturnTypeId(&ReturnFlags) == Engine->GetTypeIdByDecl(VoidTypeUtf8.Get())
			&& ReturnFlags == asTM_NONE;
		if (!Probe.bShadowsBridgeClass || !Probe.bDirectObjectAssociation
			|| !Probe.bPublishedDescriptorAssociation || !Probe.bExactVoidMethod)
		{
			Probe.Reason = TEXT("generated bridge fixture identity or method validation failed");
		}
		return Probe;
	}

	bool ExecuteGeneratedBridgeDWordGetter(
		UObject* Object,
		const FString& GetterName,
		uint64& OutValue)
	{
		OutValue = 0;
		if (!IsInGameThread() || Object == nullptr || !IsValid(Object)
			|| GetterName.IsEmpty() || !FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData()
			|| FAngelscriptManager::bIsHotReloading
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			return false;
		}
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		UClass* ObjectClass = Object->GetClass();
		if (Engine == nullptr || ObjectClass == nullptr || DirectScriptType(ObjectClass) == nullptr)
		{
			return false;
		}
		asITypeInfo* ScriptType = DirectScriptType(ObjectClass);
		if (ScriptType->GetEngine() != Engine || ScriptType->GetModule() == nullptr)
		{
			return false;
		}
		const FString MethodDeclaration = FString::Printf(TEXT("int %s() const"), *GetterName);
		FTCHARToUTF8 MethodDeclarationUtf8(*MethodDeclaration);
		asIScriptFunction* Method = ScriptType->GetMethodByDecl(MethodDeclarationUtf8.Get());
		FTCHARToUTF8 DWordTypeUtf8(TEXT("int"));
		asDWORD ReturnFlags = asTM_NONE;
		if (Method == nullptr || Method->GetFuncType() != asFUNC_SCRIPT
			|| Method->GetEngine() != Engine
			|| Method->GetObjectType() != ScriptType || Method->GetParamCount() != 0
			|| Method->GetModule() != ScriptType->GetModule()
			|| Method->GetName() == nullptr
			|| FString(UTF8_TO_TCHAR(Method->GetName())) != GetterName
			|| !Method->IsReadOnly()
			|| Method->GetReturnTypeId(&ReturnFlags) != Engine->GetTypeIdByDecl(DWordTypeUtf8.Get())
			|| ReturnFlags != asTM_NONE)
		{
			return false;
		}

		Foundation::FScriptInvocationRequest Request;
		Request.Object = Object;
		Request.Function = Method;
		Request.RequestedReturn = Foundation::EScriptReturnKind::DWord;
		const Foundation::FScriptInvocationResult Result = Foundation::InvokeScriptFunction(Request);
		if (Result.Status != Foundation::EScriptInvocationStatus::Executed
			|| Result.ReturnKind != Foundation::EScriptReturnKind::DWord)
		{
			return false;
		}
		OutValue = Result.ReturnValue;
		return true;
	}
#endif
}

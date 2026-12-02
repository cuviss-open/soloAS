// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CS.AngelscriptAutoBind.Generated
// ASAB_GENERATED_OWNER=UAnimInstance
// ASAB_GENERATED_VERSION=stable-uht-bootstrap-v1
#include "Animation/UAnimInstance_Bridge.h"
#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreRegistry.h"
#include "AngelscriptBinds.h"
#include "GameFramework/Pawn.h"
namespace
{
	const TCHAR* NativeUpdateAnimationOverrideStableId = TEXT("AngelscriptAutoBind.Generated.AnimInstance.UAnimInstance.NativeUpdateAnimation");
	AngelscriptAutoBind::FAutoBindTargetRegistry& ScalarUpdateRegistrations() { static AngelscriptAutoBind::FAutoBindTargetRegistry Table; return Table; }
	bool SubmitNativeUpdateAnimationDescriptor(FString& OutReason)
	{
		AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor Descriptor;
		Descriptor.bPluginOwned = true;
		Descriptor.StableId = NativeUpdateAnimationOverrideStableId;
		Descriptor.NativeClassPath = UAnimInstance::StaticClass()->GetPathName();
		Descriptor.BridgeClassPath = UAnimInstance_Bridge::StaticClass()->GetPathName();
		Descriptor.ScriptModule = TEXT("Engine");
		Descriptor.ScriptMethodName = TEXT("NativeUpdateAnimation_Native");
		Descriptor.CanonicalSignature = TEXT("void(float)");
		Descriptor.ReturnDeclaration = TEXT("void");
		Descriptor.ReturnKind = AngelscriptAutoBind::Foundation::EScriptReturnKind::None;
		Descriptor.ParameterDeclarations.Add(TEXT("float"));
		Descriptor.Provenance = TEXT("ASAB.OwnedTarget.v3|owner=UAnimInstance");
		Descriptor.Fingerprint = TEXT("ASAB.OwnedTarget.v3|Engine.UAnimInstance.NativeUpdateAnimation");
		return AngelscriptAutoBind::SubmitGeneratedVirtualOverrideDescriptor(Descriptor, OutReason);
	}
	const TCHAR* NativeFinalizeAnimationOverrideStableId = TEXT("AngelscriptAutoBind.Generated.AnimInstance.UAnimInstance.NativeFinalizeAnimation");
	AngelscriptAutoBind::FAutoBindTargetRegistry& ScalarFinalizeRegistrations() { static AngelscriptAutoBind::FAutoBindTargetRegistry Table; return Table; }
// SOLOAS-COMPAT-BEGIN(>=5.8) [id: CS.Compatibility.ManualBindCore.UAnimInstance_Bridge.VersionGuard1]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8)
	bool SubmitNativeFinalizeAnimationDescriptor(FString& OutReason)
	{
		AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor Descriptor;
		Descriptor.bPluginOwned = true;
		Descriptor.StableId = NativeFinalizeAnimationOverrideStableId;
		Descriptor.NativeClassPath = UAnimInstance::StaticClass()->GetPathName();
		Descriptor.BridgeClassPath = UAnimInstance_Bridge::StaticClass()->GetPathName();
		Descriptor.ScriptModule = TEXT("Engine");
		Descriptor.ScriptMethodName = TEXT("NativeFinalizeAnimation_Native");
		Descriptor.CanonicalSignature = TEXT("void(bool)");
		Descriptor.ReturnDeclaration = TEXT("void");
		Descriptor.ReturnKind = AngelscriptAutoBind::Foundation::EScriptReturnKind::None;
		Descriptor.ParameterDeclarations.Add(TEXT("bool"));
		Descriptor.Provenance = TEXT("ASAB.OwnedTarget.v3|owner=UAnimInstance");
		Descriptor.Fingerprint = TEXT("ASAB.OwnedTarget.v3|Engine.UAnimInstance.NativeFinalizeAnimation");
		return AngelscriptAutoBind::SubmitGeneratedVirtualOverrideDescriptor(Descriptor, OutReason);
	}
#endif
// SOLOAS-COMPAT-END
	const TCHAR* GetLODLevelOverrideStableId = TEXT("AngelscriptAutoBind.Generated.AnimInstance.UAnimInstance.GetLODLevel");
	AngelscriptAutoBind::FAutoBindTargetRegistry& LODRegistrations() { static AngelscriptAutoBind::FAutoBindTargetRegistry Table; return Table; }
	bool SubmitGetLODLevelDescriptor(FString& OutReason)
	{
		AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor Descriptor;
		Descriptor.bPluginOwned = true;
		Descriptor.StableId = GetLODLevelOverrideStableId;
		Descriptor.NativeClassPath = UAnimInstance::StaticClass()->GetPathName();
		Descriptor.BridgeClassPath = UAnimInstance_Bridge::StaticClass()->GetPathName();
		Descriptor.ScriptModule = TEXT("Engine");
		Descriptor.ScriptMethodName = TEXT("GetLODLevel_Native");
		Descriptor.CanonicalSignature = TEXT("int32()");
		Descriptor.ReturnDeclaration = TEXT("int32");
		Descriptor.ReturnKind = AngelscriptAutoBind::Foundation::EScriptReturnKind::Int32;
		Descriptor.Provenance = TEXT("ASAB.OwnedTarget.v2|owner=UAnimInstance");
		Descriptor.Fingerprint = TEXT("ASAB.OwnedTarget.v2|Engine.UAnimInstance.GetLODLevel");
		return AngelscriptAutoBind::SubmitGeneratedVirtualOverrideDescriptor(Descriptor, OutReason);
	}
	const TCHAR* TryGetPawnOwnerOverrideStableId = TEXT("AngelscriptAutoBind.Generated.AnimInstance.UAnimInstance.TryGetPawnOwner");
	AngelscriptAutoBind::FAutoBindTargetRegistry& PawnRegistrations() { static AngelscriptAutoBind::FAutoBindTargetRegistry Table; return Table; }
	bool SubmitTryGetPawnOwnerDescriptor(FString& OutReason)
	{
		AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor Descriptor;
		Descriptor.bPluginOwned = true;
		Descriptor.StableId = TryGetPawnOwnerOverrideStableId;
		Descriptor.NativeClassPath = UAnimInstance::StaticClass()->GetPathName();
		Descriptor.BridgeClassPath = UAnimInstance_Bridge::StaticClass()->GetPathName();
		Descriptor.ScriptModule = TEXT("Engine");
		Descriptor.ScriptMethodName = TEXT("TryGetPawnOwner_Native");
		Descriptor.CanonicalSignature = TEXT("APawn()");
		Descriptor.ReturnDeclaration = TEXT("APawn");
		Descriptor.ReturnKind = AngelscriptAutoBind::Foundation::EScriptReturnKind::Object;
		Descriptor.Provenance = TEXT("ASAB.OwnedTarget.v2|owner=UAnimInstance");
		Descriptor.Fingerprint = TEXT("ASAB.OwnedTarget.v2|Engine.UAnimInstance.TryGetPawnOwner");
		return AngelscriptAutoBind::SubmitGeneratedVirtualOverrideDescriptor(Descriptor, OutReason);
	}
	const TCHAR* HandleNotifyOverrideStableId = TEXT("AngelscriptAutoBind.Generated.AnimInstance.UAnimInstance.HandleNotify");
	AngelscriptAutoBind::FAutoBindTargetRegistry& NotifyRegistrations() { static AngelscriptAutoBind::FAutoBindTargetRegistry Table; return Table; }
	bool SubmitHandleNotifyDescriptor(FString& OutReason)
	{
		AngelscriptAutoBind::FGeneratedVirtualOverrideDescriptor Descriptor;
		Descriptor.bPluginOwned = true;
		Descriptor.StableId = HandleNotifyOverrideStableId;
		Descriptor.NativeClassPath = UAnimInstance::StaticClass()->GetPathName();
		Descriptor.BridgeClassPath = UAnimInstance_Bridge::StaticClass()->GetPathName();
		Descriptor.ScriptModule = TEXT("Engine");
		Descriptor.ScriptMethodName = TEXT("HandleNotify_Native");
		Descriptor.CanonicalSignature = TEXT("bool(const FAnimNotifyEvent&in)");
		Descriptor.ReturnDeclaration = TEXT("bool");
		Descriptor.ReturnKind = AngelscriptAutoBind::Foundation::EScriptReturnKind::Bool;
		Descriptor.ParameterDeclarations.Add(TEXT("const FAnimNotifyEvent&in"));
		Descriptor.Provenance = TEXT("ASAB.OwnedTarget.v2|owner=UAnimInstance");
		Descriptor.Fingerprint = TEXT("ASAB.OwnedTarget.v2|Engine.UAnimInstance.HandleNotify");
		return AngelscriptAutoBind::SubmitGeneratedVirtualOverrideDescriptor(Descriptor, OutReason);
	}
}
namespace AngelscriptAutoBind::Generated::AnimInstance
{
	ANGELSCRIPTMANUALBINDCORE_API bool SubmitAnimInstanceBinding(FString& OutReason)
	{
		if (!SubmitNativeUpdateAnimationDescriptor(OutReason)) return false;
// SOLOAS-COMPAT-BEGIN(>=5.8) [id: CS.Compatibility.ManualBindCore.UAnimInstance_Bridge.VersionGuard2]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8)
		if (!SubmitNativeFinalizeAnimationDescriptor(OutReason)) return false;
#endif
// SOLOAS-COMPAT-END
		return SubmitGetLODLevelDescriptor(OutReason) && SubmitTryGetPawnOwnerDescriptor(OutReason) && SubmitHandleNotifyDescriptor(OutReason);
	}
}
AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AnimInstanceCurated(
	static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1200, []
{
	FString Reason;
	const bool bSubmitted = AngelscriptAutoBind::Generated::AnimInstance::SubmitAnimInstanceBinding(Reason);
	checkf(bSubmitted, TEXT("AnimInstance curated descriptors rejected: %s"), *Reason);
});

void UAnimInstance_Bridge::BeginDestroy()
{
	StopGeneratedScalarUpdateCallbacks();
	StopGeneratedScalarFinalizeCallbacks();
	StopGeneratedLODCallbacks();
	StopGeneratedPawnCallbacks();
	StopGeneratedNotifyCallbacks();
	Super::BeginDestroy();
}
bool UAnimInstance_Bridge::RegisterGeneratedScalarUpdateCallbacks()
{
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!Registry.IsGeneratedVirtualOverrideInvocationAllowed(NativeUpdateAnimationOverrideStableId, this)) return false;
	if (ScalarUpdateRegistration.IsAccepting(Epoch)) return true;
	if (!ScalarUpdateRegistration.IsDrained() && !ScalarUpdateRegistration.Stop()) return false;
	ScalarUpdateRegistration = ScalarUpdateRegistrations().Register(this, Epoch);
	if (!ScalarUpdateRegistration.IsAccepting(Epoch)) return false;
	bScalarUpdateAdmissionStopped = false;
	return true;
}
bool UAnimInstance_Bridge::StopGeneratedScalarUpdateCallbacks()
{
	if (!IsInGameThread()) return false;
	bScalarUpdateAdmissionStopped = true;
	return ScalarUpdateRegistration.Stop();
}
bool UAnimInstance_Bridge::AreGeneratedScalarUpdateCallbacksDrained() const
{
	return ScalarUpdateRegistration.IsDrained();
}
void UAnimInstance_Bridge::NativeUpdateAnimation_Bridge(float DeltaSeconds)
{
	NativeUpdateAnimation(DeltaSeconds);
}
void UAnimInstance_Bridge::NativeUpdateAnimation(float DeltaSeconds)
{
	if (!IsInGameThread()) return;
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	if (!Registry.IsObjectInvocationAllowed(this)) return;
	if (bScalarUpdateAdmissionStopped) return;
	const uint64 Epoch = Registry.GetActiveEpoch();
	RegisterGeneratedScalarUpdateCallbacks();
	AngelscriptAutoBind::FAutoBindTargetCall Call(ScalarUpdateRegistration, Epoch);
	if (ScalarUpdateRegistration.IsAccepting(Epoch) && !Call.IsEntered()) return;
#if WITH_DEV_AUTOMATION_TESTS
	++ScalarUpdateBridgeEntryCount;
#endif
	TArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;
	Arguments.Add({TEXT("float"), const_cast<float*>(&DeltaSeconds)});
	switch (Registry.InvokeGeneratedVirtualOverride(NativeUpdateAnimationOverrideStableId, this, Arguments))
	{
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed:
		return;
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed:
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::LifecycleRejected:
		return;
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::NotExecuted:
		break;
	default:
		return;
	}
#if WITH_DEV_AUTOMATION_TESTS
	++ScalarUpdateNativeFallbackCount;
#endif
	NativeUpdateAnimation_Super(DeltaSeconds);
}
void UAnimInstance_Bridge::NativeUpdateAnimation_Super(float DeltaSeconds)
{
	if (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return;
#if WITH_DEV_AUTOMATION_TESTS
	++ScalarUpdateQualifiedSuperEntryCount;
#endif
	UAnimInstance::NativeUpdateAnimation(DeltaSeconds);
}
bool UAnimInstance_Bridge::RegisterGeneratedScalarFinalizeCallbacks()
{
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!Registry.IsGeneratedVirtualOverrideInvocationAllowed(NativeFinalizeAnimationOverrideStableId, this)) return false;
	if (ScalarFinalizeRegistration.IsAccepting(Epoch)) return true;
	if (!ScalarFinalizeRegistration.IsDrained() && !ScalarFinalizeRegistration.Stop()) return false;
	ScalarFinalizeRegistration = ScalarFinalizeRegistrations().Register(this, Epoch);
	if (!ScalarFinalizeRegistration.IsAccepting(Epoch)) return false;
	bScalarFinalizeAdmissionStopped = false;
	return true;
}
bool UAnimInstance_Bridge::StopGeneratedScalarFinalizeCallbacks()
{
	if (!IsInGameThread()) return false;
	bScalarFinalizeAdmissionStopped = true;
	return ScalarFinalizeRegistration.Stop();
}
bool UAnimInstance_Bridge::AreGeneratedScalarFinalizeCallbacksDrained() const
{
	return ScalarFinalizeRegistration.IsDrained();
}
void UAnimInstance_Bridge::NativeFinalizeAnimation_Bridge(bool bWasEvaluated)
{
	NativeFinalizeAnimation(bWasEvaluated);
}
void UAnimInstance_Bridge::NativeFinalizeAnimation(bool bWasEvaluated)
{
	if (!IsInGameThread()) return;
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	if (!Registry.IsObjectInvocationAllowed(this)) return;
	if (bScalarFinalizeAdmissionStopped) return;
	const uint64 Epoch = Registry.GetActiveEpoch();
	RegisterGeneratedScalarFinalizeCallbacks();
	AngelscriptAutoBind::FAutoBindTargetCall Call(ScalarFinalizeRegistration, Epoch);
	if (ScalarFinalizeRegistration.IsAccepting(Epoch) && !Call.IsEntered()) return;
#if WITH_DEV_AUTOMATION_TESTS
	++ScalarFinalizeBridgeEntryCount;
#endif
	TArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;
	Arguments.Add({TEXT("bool"), const_cast<bool*>(&bWasEvaluated)});
	switch (Registry.InvokeGeneratedVirtualOverride(NativeFinalizeAnimationOverrideStableId, this, Arguments))
	{
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed:
		return;
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed:
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::LifecycleRejected:
		return;
	case AngelscriptAutoBind::EAutoBindOverrideInvocationResult::NotExecuted:
		break;
	default:
		return;
	}
#if WITH_DEV_AUTOMATION_TESTS
	++ScalarFinalizeNativeFallbackCount;
#endif
	NativeFinalizeAnimation_Super(bWasEvaluated);
}
void UAnimInstance_Bridge::NativeFinalizeAnimation_Super(bool bWasEvaluated)
{
	if (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return;
#if WITH_DEV_AUTOMATION_TESTS
	++ScalarFinalizeQualifiedSuperEntryCount;
#endif
// SOLOAS-COMPAT-BEGIN(>=5.8) [id: CS.Compatibility.ManualBindCore.UAnimInstance_Bridge.VersionGuard3]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8)
	UAnimInstance::NativeFinalizeAnimation(bWasEvaluated);
#endif
// SOLOAS-COMPAT-END
}
bool UAnimInstance_Bridge::RegisterGeneratedLODCallbacks()
{
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!Registry.IsGeneratedVirtualOverrideInvocationAllowed(GetLODLevelOverrideStableId, this)) return false;
	if (LODRegistration.IsAccepting(Epoch)) return true;
	if (!LODRegistration.IsDrained() && !LODRegistration.Stop()) return false;
	LODRegistration = LODRegistrations().Register(this, Epoch);
	if (!LODRegistration.IsAccepting(Epoch)) return false;
	bLODAdmissionStopped = false;
	return true;
}
bool UAnimInstance_Bridge::StopGeneratedLODCallbacks()
{
	if (!IsInGameThread()) return false;
	bLODAdmissionStopped = true;
	return LODRegistration.Stop();
}
bool UAnimInstance_Bridge::AreGeneratedLODCallbacksDrained() const
{
	return LODRegistration.IsDrained();
}
int32 UAnimInstance_Bridge::GetLODLevel_Bridge() const
{
	return GetLODLevel();
}
int32 UAnimInstance_Bridge::GetLODLevel() const
{
	auto Default = [](const TCHAR* Reason) { UE_LOG(LogTemp, Display, TEXT("AutoBind return-default target=GetLODLevel reason=%s"), Reason); return int32{}; };
	if (!IsInGameThread()) return Default(TEXT("thread"));
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	if (!Registry.IsObjectInvocationAllowed(this)) return Default(TEXT("lifecycle"));
	if (bLODAdmissionStopped) return Default(TEXT("stopped-or-draining"));
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!LODRegistration.IsAccepting(Epoch)) return Default(TEXT("unregistered-or-stale"));
	AngelscriptAutoBind::FAutoBindTargetCall Call(const_cast<UAnimInstance_Bridge*>(this)->LODRegistration, Epoch);
	if (!Call.IsEntered()) return Default(TEXT("recursive-or-draining"));
	TArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;
	int32 Result = int32{};
	AngelscriptAutoBind::Foundation::FScriptReturnStorage Return;
	Return.Declaration = TEXT("int32");
	Return.Kind = AngelscriptAutoBind::Foundation::EScriptReturnKind::Int32;
	Return.Destination = &Result;
	Return.Size = sizeof(Result);
	Return.Copy = [](void* Destination, const void* Source) { *static_cast<int32*>(Destination) = *static_cast<const int32*>(Source); };
	const auto Status = Registry.InvokeGeneratedVirtualOverride(GetLODLevelOverrideStableId, const_cast<UAnimInstance_Bridge*>(this), Arguments, Return);
	if (Status != AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed) return Default(Status == AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed ? TEXT("script-failed") : TEXT("not-executed-or-lifecycle"));
	return Result;
}
int32 UAnimInstance_Bridge::GetLODLevel_Super() const
{
	if (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return int32{};
	return UAnimInstance::GetLODLevel();
}
bool UAnimInstance_Bridge::RegisterGeneratedPawnCallbacks()
{
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!Registry.IsGeneratedVirtualOverrideInvocationAllowed(TryGetPawnOwnerOverrideStableId, this)) return false;
	if (PawnRegistration.IsAccepting(Epoch)) return true;
	if (!PawnRegistration.IsDrained() && !PawnRegistration.Stop()) return false;
	PawnRegistration = PawnRegistrations().Register(this, Epoch);
	if (!PawnRegistration.IsAccepting(Epoch)) return false;
	bPawnAdmissionStopped = false;
	return true;
}
bool UAnimInstance_Bridge::StopGeneratedPawnCallbacks()
{
	if (!IsInGameThread()) return false;
	bPawnAdmissionStopped = true;
	return PawnRegistration.Stop();
}
bool UAnimInstance_Bridge::AreGeneratedPawnCallbacksDrained() const
{
	return PawnRegistration.IsDrained();
}
APawn* UAnimInstance_Bridge::TryGetPawnOwner_Bridge() const
{
	return TryGetPawnOwner();
}
APawn* UAnimInstance_Bridge::TryGetPawnOwner() const
{
	auto Default = [](const TCHAR* Reason) { UE_LOG(LogTemp, Display, TEXT("AutoBind return-default target=TryGetPawnOwner reason=%s"), Reason); return nullptr; };
	if (!IsInGameThread()) return Default(TEXT("thread"));
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	if (!Registry.IsObjectInvocationAllowed(this)) return Default(TEXT("lifecycle"));
	if (bPawnAdmissionStopped) return Default(TEXT("stopped-or-draining"));
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!PawnRegistration.IsAccepting(Epoch)) return Default(TEXT("unregistered-or-stale"));
	AngelscriptAutoBind::FAutoBindTargetCall Call(const_cast<UAnimInstance_Bridge*>(this)->PawnRegistration, Epoch);
	if (!Call.IsEntered()) return Default(TEXT("recursive-or-draining"));
	TArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;
	APawn* Result = nullptr;
	AngelscriptAutoBind::Foundation::FScriptReturnStorage Return;
	Return.Declaration = TEXT("APawn");
	Return.Kind = AngelscriptAutoBind::Foundation::EScriptReturnKind::Object;
	Return.Destination = &Result;
	Return.Size = sizeof(Result);
	Return.Copy = [](void* Destination, const void* Source) { *static_cast<APawn**>(Destination) = static_cast<APawn*>(const_cast<void*>(Source)); };
	const auto Status = Registry.InvokeGeneratedVirtualOverride(TryGetPawnOwnerOverrideStableId, const_cast<UAnimInstance_Bridge*>(this), Arguments, Return);
	if (Status != AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed) return Default(Status == AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed ? TEXT("script-failed") : TEXT("not-executed-or-lifecycle"));
	if (Result && !IsValid(Result)) return Default(TEXT("invalid-object-return"));
	return Result;
}
APawn* UAnimInstance_Bridge::TryGetPawnOwner_Super() const
{
	if (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return nullptr;
	return UAnimInstance::TryGetPawnOwner();
}
bool UAnimInstance_Bridge::RegisterGeneratedNotifyCallbacks()
{
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!Registry.IsGeneratedVirtualOverrideInvocationAllowed(HandleNotifyOverrideStableId, this)) return false;
	if (NotifyRegistration.IsAccepting(Epoch)) return true;
	if (!NotifyRegistration.IsDrained() && !NotifyRegistration.Stop()) return false;
	NotifyRegistration = NotifyRegistrations().Register(this, Epoch);
	if (!NotifyRegistration.IsAccepting(Epoch)) return false;
	bNotifyAdmissionStopped = false;
	return true;
}
bool UAnimInstance_Bridge::StopGeneratedNotifyCallbacks()
{
	if (!IsInGameThread()) return false;
	bNotifyAdmissionStopped = true;
	return NotifyRegistration.Stop();
}
bool UAnimInstance_Bridge::AreGeneratedNotifyCallbacksDrained() const
{
	return NotifyRegistration.IsDrained();
}
bool UAnimInstance_Bridge::HandleNotify_Bridge(const FAnimNotifyEvent& AnimNotifyEvent)
{
	return HandleNotify(AnimNotifyEvent);
}
bool UAnimInstance_Bridge::HandleNotify(const FAnimNotifyEvent& AnimNotifyEvent)
{
	auto Default = [](const TCHAR* Reason) { UE_LOG(LogTemp, Display, TEXT("AutoBind return-default target=HandleNotify reason=%s"), Reason); return bool{}; };
	if (!IsInGameThread()) return Default(TEXT("thread"));
	auto& Registry = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	if (!Registry.IsObjectInvocationAllowed(this)) return Default(TEXT("lifecycle"));
	if (bNotifyAdmissionStopped) return Default(TEXT("stopped-or-draining"));
	const uint64 Epoch = Registry.GetActiveEpoch();
	if (!NotifyRegistration.IsAccepting(Epoch)) return Default(TEXT("unregistered-or-stale"));
	AngelscriptAutoBind::FAutoBindTargetCall Call(const_cast<UAnimInstance_Bridge*>(this)->NotifyRegistration, Epoch);
	if (!Call.IsEntered()) return Default(TEXT("recursive-or-draining"));
	TArray<AngelscriptAutoBind::Foundation::FScriptReferenceArgument> Arguments;
	Arguments.Add({TEXT("const FAnimNotifyEvent&in"), const_cast<FAnimNotifyEvent*>(&AnimNotifyEvent)});
	bool Result = bool{};
	AngelscriptAutoBind::Foundation::FScriptReturnStorage Return;
	Return.Declaration = TEXT("bool");
	Return.Kind = AngelscriptAutoBind::Foundation::EScriptReturnKind::Bool;
	Return.Destination = &Result;
	Return.Size = sizeof(Result);
	Return.Copy = [](void* Destination, const void* Source) { *static_cast<bool*>(Destination) = *static_cast<const bool*>(Source); };
	const auto Status = Registry.InvokeGeneratedVirtualOverride(HandleNotifyOverrideStableId, const_cast<UAnimInstance_Bridge*>(this), Arguments, Return);
	if (Status != AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed) return Default(Status == AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Failed ? TEXT("script-failed") : TEXT("not-executed-or-lifecycle"));
	return Result;
}
bool UAnimInstance_Bridge::HandleNotify_Super(const FAnimNotifyEvent& AnimNotifyEvent)
{
	if (!AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().IsObjectInvocationAllowed(this)) return bool{};
	return UAnimInstance::HandleNotify(AnimNotifyEvent);
}


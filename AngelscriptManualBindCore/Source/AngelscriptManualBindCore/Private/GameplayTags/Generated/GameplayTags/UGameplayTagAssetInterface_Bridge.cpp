// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CS.AngelscriptAutoBind.Generated
// ASAB_GENERATED_OWNER=IGameplayTagAssetInterface
// ASAB_GENERATED_VERSION=stable-uht-bootstrap-v1
#include "GameplayTags/UGameplayTagAssetInterface_Bridge.h"

#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreRegistry.h"

namespace
{
	AngelscriptAutoBind::FAutoBindOverrideDescriptor MakeGameplayTagDescriptor()
	{
		AngelscriptAutoBind::FAutoBindOverrideDescriptor Descriptor;
		Descriptor.NativeClassPath = UGameplayTagAssetInterface_Bridge::StaticClass()->GetPathName();
		Descriptor.BridgeClassPath = UGameplayTagAssetInterface_Bridge::StaticClass()->GetPathName();
		Descriptor.ScriptModule = TEXT("GameplayTags");
		Descriptor.ScriptMethodName = TEXT("GetOwnedGameplayTags_Native");
		Descriptor.CanonicalSignature = TEXT("void(FGameplayTagContainer&) const");
		Descriptor.Provenance = TEXT("ASAB.P4a.Override.v1|source=generated-bridge|owner=IGameplayTagAssetInterface");
		Descriptor.Fingerprint = TEXT("ASAB.P4a.OverrideFingerprint.v1|GameplayTags.UGameplayTagAssetInterface.GetOwnedGameplayTags");
		Descriptor.Epoch = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().GetActiveEpoch();
		return Descriptor;
	}
}

void UGameplayTagAssetInterface_Bridge::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.Reset();
	if (!IsInGameThread())
	{
		return;
	}

	AngelscriptAutoBind::FAutoBindOverrideRegistry& Registry =
		AngelscriptAutoBind::FAutoBindOverrideRegistry::Get();
	if (!Registry.IsObjectInvocationAllowed(this))
	{
		UE_LOG(LogTemp, Verbose,
			TEXT("gameplay-tag-interface invocation rejected: lifecycle reason=%s"),
			AngelscriptAutoBind::GetAutoBindLifecycleReasonName(Registry.GetLastLifecycleReason()));
		return;
	}
	UE_LOG(LogTemp, Verbose, TEXT("gameplay-tag-interface invocation bridge-entry"));

	const AngelscriptAutoBind::FAutoBindOverrideDescriptor Descriptor = MakeGameplayTagDescriptor();
	if (!Registry.RegisterOverride(Descriptor))
	{
		UE_LOG(LogTemp, Verbose, TEXT("gameplay-tag-interface invocation rejected: override-registration"));
		return;
	}

	// Keep the caller's storage completely isolated from a script out-reference.
	// Core owns the single recursion gate for this typed call path.
	FGameplayTagContainer Scratch;
	FString Diagnostic;
	const AngelscriptAutoBind::EAutoBindOverrideInvocationResult Result =
		Registry.InvokeGameplayTagAssetInterfaceOverride(Descriptor, this, Scratch, Diagnostic);
	UE_LOG(LogTemp, Verbose,
		TEXT("gameplay-tag-interface invocation bridge-result=%d scratch-num=%d"),
		static_cast<int32>(Result), Scratch.Num());
	if (Result == AngelscriptAutoBind::EAutoBindOverrideInvocationResult::Executed)
	{
		TagContainer = MoveTemp(Scratch);
		return;
	}
	TagContainer.Reset();
	if (!Diagnostic.IsEmpty())
	{
		UE_LOG(LogTemp, Verbose, TEXT("%s"), *Diagnostic);
	}
}

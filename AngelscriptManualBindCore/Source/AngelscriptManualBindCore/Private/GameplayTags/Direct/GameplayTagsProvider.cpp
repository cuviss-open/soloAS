// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreAdapter.h"
#include "GameplayTags/GameplayTagsDirect.h"
#include "GameplayTagContainer.h"
namespace AngelscriptAutoBind
{
EAdapterOverrideInvocationResult InvokeProjectGameplayTagAssetInterfaceOverride(const FAdapterOverrideInvocationRequest&, const UObject*, void*, FString&);
void InstallGameplayTagsProjectAdapter()
{
    FProjectAdapterProvider Provider;
    Provider.Probe = [](const FAdapterBindingRequest& Request) -> FAdapterProbeResult
    {
        if (Request.Kind != EAdapterBindingKind::TypeEvidence && Request.Kind != EAdapterBindingKind::GameplayTagsMethod)
            return {EAdapterProbeState::InvalidRequest, TEXT("adapter module and binding kind do not match")};
        return Direct::ProbeGameplayTags(Request);
    };
    Provider.Commit = [](const FAdapterBindingRequest& Request, uint64 Epoch, FString& Reason) -> bool
    {
        if (Request.Kind != EAdapterBindingKind::TypeEvidence && Request.Kind != EAdapterBindingKind::GameplayTagsMethod)
        {
            Reason = TEXT("adapter module and binding kind do not match");
            return false;
        }
        const FAdapterProbeResult Existing = Direct::ProbeGameplayTags(Request);
        Reason = Existing.Reason;
        return Existing.State == EAdapterProbeState::ExactExisting;
    };
    Provider.Provenance = &Direct::GetGameplayTagsProvenanceLedger;
    Provider.ResetOutReference = [](void* Output) { static_cast<FGameplayTagContainer*>(Output)->Reset(); };
    Provider.RecordGenerated = &Direct::RecordGeneratedDirectProvenance;
    Provider.InvokeOutReference = &InvokeProjectGameplayTagAssetInterfaceOverride;
    const bool bProviderInstalled = RegisterProjectAdapterProvider(FName(TEXT("GameplayTags")), Provider);
    checkf(bProviderInstalled, TEXT("Project adapter registration rejected"));
}
void UninstallGameplayTagsProjectAdapter() { UnregisterProjectAdapterProvider(FName(TEXT("GameplayTags"))); }
}

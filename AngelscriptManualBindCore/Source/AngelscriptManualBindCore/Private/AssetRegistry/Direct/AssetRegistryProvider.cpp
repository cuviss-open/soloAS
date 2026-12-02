// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreAdapter.h"
#include "AssetRegistry/AssetRegistryDirect.h"
namespace AngelscriptAutoBind
{
void InstallAssetRegistryProjectAdapter()
{
    FProjectAdapterProvider Provider;
    Provider.Probe = [](const FAdapterBindingRequest& Request) -> FAdapterProbeResult
    {
        if (Request.Kind != EAdapterBindingKind::TypeEvidence && Request.Kind != EAdapterBindingKind::AssetRegistryMethod)
            return {EAdapterProbeState::InvalidRequest, TEXT("adapter module and binding kind do not match")};
        return Direct::ProbeAssetRegistry(Request);
    };
    Provider.Commit = [](const FAdapterBindingRequest& Request, uint64 Epoch, FString& Reason) -> bool
    {
        if (Request.Kind != EAdapterBindingKind::TypeEvidence && Request.Kind != EAdapterBindingKind::AssetRegistryMethod)
        {
            Reason = TEXT("adapter module and binding kind do not match");
            return false;
        }
        const FAdapterProbeResult Existing = Direct::ProbeAssetRegistry(Request);
        Reason = Existing.Reason;
        return Existing.State == EAdapterProbeState::ExactExisting;
    };
    Provider.Provenance = &Direct::GetAssetRegistryProvenanceLedger;
    const bool bProviderInstalled = RegisterProjectAdapterProvider(FName(TEXT("AssetRegistry")), Provider);
    checkf(bProviderInstalled, TEXT("Project adapter registration rejected"));
}
void UninstallAssetRegistryProjectAdapter() { UnregisterProjectAdapterProvider(FName(TEXT("AssetRegistry"))); }
}

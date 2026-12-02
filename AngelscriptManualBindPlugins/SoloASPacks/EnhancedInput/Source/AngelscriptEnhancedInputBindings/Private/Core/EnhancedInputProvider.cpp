// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreAdapter.h"
#include "EnhancedInputDirect.h"
namespace AngelscriptAutoBind
{
void InstallEnhancedInputProjectAdapter()
{
    FProjectAdapterProvider Provider;
    Provider.Probe = [](const FAdapterBindingRequest& Request) -> FAdapterProbeResult
    {
        if (Request.Kind != EAdapterBindingKind::TypeEvidence && Request.Kind != EAdapterBindingKind::EnhancedInputMethod)
            return {EAdapterProbeState::InvalidRequest, TEXT("adapter module and binding kind do not match")};
        return Direct::ProbeEnhancedInput(Request);
    };
    Provider.Commit = [](const FAdapterBindingRequest& Request, uint64 Epoch, FString& Reason) -> bool
    {
        if (Request.Kind != EAdapterBindingKind::TypeEvidence && Request.Kind != EAdapterBindingKind::EnhancedInputMethod)
        {
            Reason = TEXT("adapter module and binding kind do not match");
            return false;
        }
        const FAdapterProbeResult Existing = Direct::ProbeEnhancedInput(Request);
        Reason = Existing.Reason;
        return Existing.State == EAdapterProbeState::ExactExisting;
    };
    Provider.Provenance = &Direct::GetEnhancedInputProvenanceLedger;
    const bool bProviderInstalled = RegisterProjectAdapterProvider(FName(TEXT("EnhancedInput")), Provider);
    checkf(bProviderInstalled, TEXT("Project adapter registration rejected"));
    const bool bInstalled = RegisterPostFoundationPassCallback(&Direct::BindEnhancedInputCurated);
    checkf(bInstalled, TEXT("EnhancedInput curated binding callback rejected"));
}
void UninstallEnhancedInputProjectAdapter()
{
    UnregisterPostFoundationPassCallback(&Direct::BindEnhancedInputCurated);
    UnregisterProjectAdapterProvider(FName(TEXT("EnhancedInput")));
}
}

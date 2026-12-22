                                                                                                   
// SPDX-License-Identifier: MIT
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once
#include "AngelscriptCoreExtensionPoints.h"
namespace AngelscriptCoreExtensionPoints::Private
{
// Core-owned decision state. No callback is invoked after Lock returns.
// Any number of providers may register while the policy is Open; the debug server starts only
// when the original path would start it and no provider denies. Providers are asked in
// registration order and the first denial ends the evaluation, so later providers may not be asked.
struct FDebugStartPolicyState
{
    enum class EPhase : uint8 { Open, Locked, Detached };
    struct FProvider
    {
        FDelegateHandle Handle;
        TFunction<bool()> Deny;
    };
    EPhase Phase = EPhase::Open;
    // Aggregate token, valid while at least one provider is registered. Runtime reads only its
    // validity to know that a policy owns the debug service; providers use their own handles.
    FDelegateHandle Handle;
    TArray<FProvider> Providers;
    bool bDeciding = false;

    EDebugPolicyRegistration Register(TFunction<bool()> Provider, FDelegateHandle& Out)
    {
        Out.Reset();
        // Lock moves the phase to Locked before it asks any provider, so a registration made from
        // inside a provider reports TooLate. Conflict is only an empty provider.
        if (Phase != EPhase::Open) return EDebugPolicyRegistration::TooLate;
        if (!Provider) return EDebugPolicyRegistration::Conflict;
        FProvider& Entry = Providers.AddDefaulted_GetRef();
        Entry.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
        Entry.Deny = MoveTemp(Provider);
        if (!Handle.IsValid()) Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
        Out = Entry.Handle;
        return EDebugPolicyRegistration::Registered;
    }
    ERemoveResult Remove(FDelegateHandle InHandle)
    {
        if (!InHandle.IsValid()) return ERemoveResult::Unknown;
        const int32 Index = Providers.IndexOfByPredicate([InHandle](const FProvider& Entry) { return Entry.Handle == InHandle; });
        if (Index == INDEX_NONE) return ERemoveResult::Unknown;
        if (Phase == EPhase::Locked || bDeciding) return ERemoveResult::Busy;
        Providers.RemoveAt(Index);
        if (Providers.IsEmpty()) Handle.Reset();
        return ERemoveResult::Removed;
    }
    bool Lock(bool bOriginalWouldStart)
    {
        check(IsInGameThread() && Phase == EPhase::Open);
        Phase = EPhase::Locked;
        TGuardValue<bool> Guard(bDeciding, true);
        if (!bOriginalWouldStart) return false;
        for (const FProvider& Entry : Providers)
            if (Entry.Deny()) return false;
        return true;
    }
    void Detach() { check(!bDeciding); Phase = EPhase::Detached; }
};
FDebugStartPolicyState& DebugStartPolicy();
}
                                                                                                 

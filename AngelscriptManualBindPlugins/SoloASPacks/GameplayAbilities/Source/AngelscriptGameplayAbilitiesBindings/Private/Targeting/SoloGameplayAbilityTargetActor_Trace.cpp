// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B8f trace target-actor property-write compatibility (ledger 168).
// The constructor retains the origin behavior through the shared one-shot
// helper, whose base-class scope unifies the Radius and Trace flag flips.

#include "SoloGameplayAbilityTargetActor_Trace.h"

#include "Shared/PropertyWriteOnce.h"

ASoloGameplayAbilityTargetActor_Trace::ASoloGameplayAbilityTargetActor_Trace(
	const FObjectInitializer& ObjectInitializer):Super(ObjectInitializer)
{
	MakePropertyWritableOnce(AGameplayAbilityTargetActor::StaticClass(), FName("StartLocation"));
}

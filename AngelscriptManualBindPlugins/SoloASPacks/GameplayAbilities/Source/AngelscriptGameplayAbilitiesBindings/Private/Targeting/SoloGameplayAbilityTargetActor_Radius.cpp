// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B8f radius target-actor property-write compatibility (ledger 166).
// The constructor retains the origin behavior through the shared one-shot
// helper, whose base-class scope unifies the Radius and Trace flag flips.

#include "SoloGameplayAbilityTargetActor_Radius.h"

#include "Shared/PropertyWriteOnce.h"

ASoloGameplayAbilityTargetActor_Radius::ASoloGameplayAbilityTargetActor_Radius(
	const FObjectInitializer& ObjectInitializer):Super(ObjectInitializer)
{
	MakePropertyWritableOnce(AGameplayAbilityTargetActor::StaticClass(), FName("StartLocation"));
}

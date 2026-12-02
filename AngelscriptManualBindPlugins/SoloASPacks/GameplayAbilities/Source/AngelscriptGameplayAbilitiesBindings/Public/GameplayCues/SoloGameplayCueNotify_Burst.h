// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B9h gameplay cue burst subclass (ledger 171). Trivial subclass kept
// verbatim apart from the API macro rename: origin scripts inherit from the
// legacy helper name directly, so the stock class alone does
// not cover the origin script surface.

#pragma once

#include "CoreMinimal.h"

#include "GameplayCueNotify_Burst.h"
#include "SoloGameplayCueNotify_Burst.generated.h"

#define UE_API ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API

/**
 * UGameplayCueNotify_Burst
 *
 *	This is a non-instanced gameplay cue notify for effects that are one-offs.
 *	Since it is not instanced, it cannot do latent actions such as delays and time lines.
 */
UCLASS(Blueprintable, Category = "GameplayCueNotify", Meta = (ShowWorldContextPin, DisplayName = "SoloGameplayCueNotify_Burst", ShortTooltip = "A one-off GameplayCueNotify that is never spawned into the world."))
class UE_API USoloGameplayCueNotify_Burst : public UGameplayCueNotify_Burst
{
	GENERATED_BODY()

public:
	USoloGameplayCueNotify_Burst();

public:

};

#undef UE_API

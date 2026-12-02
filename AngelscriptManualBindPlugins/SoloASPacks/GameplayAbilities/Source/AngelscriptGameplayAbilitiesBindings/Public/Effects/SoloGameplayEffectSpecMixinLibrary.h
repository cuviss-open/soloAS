// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include "GameplayEffect.h"
#include "GameplayEffectExecutionCalculation.h"


#include "SoloGameplayEffectSpecMixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FGameplayEffectSpec"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API USoloGameplayEffectSpecMixinLibrary : public UObject
{
 GENERATED_BODY()
public:
// Copyright Cuviss Studio. MPL-2.0 contribution.


public:
	UFUNCTION(BlueprintCallable, Category = "SoloGameplayEffectSpec")
	static const FGameplayEffectContextHandle& BP_GetEffectContext(const FGameplayEffectSpec& GameplayEffectSpec)
	{
		return GameplayEffectSpec.GetEffectContext();
	}


};

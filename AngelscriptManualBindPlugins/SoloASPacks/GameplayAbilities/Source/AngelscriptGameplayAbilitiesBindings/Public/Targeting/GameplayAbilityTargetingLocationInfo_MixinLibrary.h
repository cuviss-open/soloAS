// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include "Abilities/GameplayAbilityTargetTypes.h"

#include "GameplayAbilityTargetingLocationInfo_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FGameplayAbilityTargetingLocationInfo"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API UGameplayAbilityTargetingLocationInfo_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Ability System | TargetActor")
	static FTransform BP_GetTargetingTransform(const FGameplayAbilityTargetingLocationInfo& Info)
	{
		return Info.GetTargetingTransform();
	};
};

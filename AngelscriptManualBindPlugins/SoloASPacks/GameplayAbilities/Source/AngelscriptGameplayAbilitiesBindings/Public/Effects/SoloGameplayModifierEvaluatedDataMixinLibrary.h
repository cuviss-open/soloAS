// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include "GameplayEffectTypes.h"

#include "GameplayEffect.h"

#include "SoloGameplayModifierEvaluatedDataMixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FGameplayModifierEvaluatedData"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API USoloGameplayModifierEvaluatedDataMixinLibrary : public UObject
{
 GENERATED_BODY()
public:
// Copyright Cuviss Studio. MPL-2.0 contribution.


public:
	UFUNCTION(BlueprintCallable, category = Mixins)
	static FName BP_GetAttributeName(const FGameplayModifierEvaluatedData& GameplayModifierEvaluatedData)
	{
		return FName(GameplayModifierEvaluatedData.Attribute.AttributeName);
	}

	UFUNCTION(BlueprintCallable, category = Mixins)
	static FGameplayAttribute BP_GetAttributeValue(const FGameplayModifierEvaluatedData& GameplayModifierEvaluatedData)
	{
		return GameplayModifierEvaluatedData.Attribute;
	}


};

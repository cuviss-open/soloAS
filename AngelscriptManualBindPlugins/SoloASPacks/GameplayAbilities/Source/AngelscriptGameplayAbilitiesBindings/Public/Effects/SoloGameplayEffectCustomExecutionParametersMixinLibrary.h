// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "Mixin/GameplayEffectCustomExecutionParametersMixinLibrary.h"
#include "SoloGameplayEffectCustomExecutionParametersMixinLibrary.generated.h"
UCLASS(Meta=(ScriptMixin="FGameplayEffectCustomExecutionParameters"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API USoloGameplayEffectCustomExecutionParametersMixinLibrary : public UObject
{
 GENERATED_BODY()
public:
 UFUNCTION(ScriptCallable)
	static bool TryCalculateTransientAggregatorMagnitude(
		const FGameplayEffectCustomExecutionParameters& ExecutionParameters,
		const FGameplayTag& InAggregatorIdentifier,
		const FGameplayEffectExecutionParameters& InParams,
		float& OutMagnitude)
	{
		return ExecutionParameters.AttemptCalculateTransientAggregatorMagnitude(InAggregatorIdentifier, InParams.WrappedParams, OutMagnitude);
	}

};

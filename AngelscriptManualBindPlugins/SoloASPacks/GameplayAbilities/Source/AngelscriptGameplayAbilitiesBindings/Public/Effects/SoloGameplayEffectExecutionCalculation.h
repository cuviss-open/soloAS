// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B8e execution-calculation capture-list interposer (ledger 173).
// The class declaration and origin comments are retained verbatim apart from
// the module API macro rename.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "SoloGameplayEffectExecutionCalculation.generated.h"

#define UE_API ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API

/**
 * 
 */
UCLASS(Abstract, Blueprintable)
class UE_API
	USoloGameplayEffectExecutionCalculation : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()

public:
	USoloGameplayEffectExecutionCalculation(const FObjectInitializer& ObjectInitializer=FObjectInitializer::Get());
	
	UFUNCTION(BlueprintCallable, Category = Attributes)
	void AddRelevantAttributeToCapture(const FGameplayEffectAttributeCaptureDefinition& CaptureDefinition);
};

#undef UE_API

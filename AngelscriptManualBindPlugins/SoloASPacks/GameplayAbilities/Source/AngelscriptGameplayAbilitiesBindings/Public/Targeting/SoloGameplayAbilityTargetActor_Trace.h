// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B8f trace target-actor script override interposer (ledger 169).
// The class declaration and origin comments are retained verbatim apart from
// the module API macro rename.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTargetActor_Trace.h"
#include "SoloGameplayAbilityTargetActor_Trace.generated.h"

#define UE_API ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API

/**
 * Bridge
 */
UCLASS(Abstract, Blueprintable, notplaceable)
class UE_API
	ASoloGameplayAbilityTargetActor_Trace : public AGameplayAbilityTargetActor_Trace
{
	GENERATED_BODY()
	
public:
	ASoloGameplayAbilityTargetActor_Trace(const FObjectInitializer& ObjectInitializer=FObjectInitializer::Get());
	;
	
public:
	UFUNCTION(BlueprintCallable, category = GameplayAbilityTargetActor, BlueprintNativeEvent)
	void BP_StartTargeting(UGameplayAbility* Ability);
	void BP_StartTargeting_Implementation(UGameplayAbility* Ability) {return Super::StartTargeting(Ability); }
	virtual void StartTargeting(UGameplayAbility* Ability) override {return BP_StartTargeting(Ability); };
	
	UFUNCTION(BlueprintCallable, category = GameplayAbilityTargetActor, BlueprintNativeEvent)
	void BP_ConfirmTargetingAndContinue();
	void BP_ConfirmTargetingAndContinue_Implementation() {return Super::ConfirmTargetingAndContinue(); }
	virtual void ConfirmTargetingAndContinue() override {return BP_ConfirmTargetingAndContinue(); };
	
protected:
	UFUNCTION(BlueprintCallable, category = GameplayAbilityTargetActor, BlueprintNativeEvent, meta = (DisplayName = "Perform Trace", Tooltip = "This function must be implemented in Blueprint or AngelScript to define custom trace behavior."))
	FHitResult BP_PerformTrace(AActor* InSourceActor);
	FHitResult BP_PerformTrace_Implementation(AActor* InSourceActor)
	{
		UE_LOG(LogTemp, Error, TEXT("This function 'BP_PerformTrace' Form sub class of ADfbGameplayAbilityTargetActor_Trace must be implemented in Blueprint or AngelScript to define custom trace behavior."));
		return FHitResult();
	};
	virtual FHitResult PerformTrace(AActor* InSourceActor) override {return BP_PerformTrace(InSourceActor); };

	UFUNCTION(ScriptCallable, Category = "GameplayAbility", DisplayName="MakeTargetData")
	FGameplayAbilityTargetDataHandle K2_MakeTargetData(const FHitResult& HitResult) const
	{
		return MakeTargetData(HitResult);
	}
};

#undef UE_API

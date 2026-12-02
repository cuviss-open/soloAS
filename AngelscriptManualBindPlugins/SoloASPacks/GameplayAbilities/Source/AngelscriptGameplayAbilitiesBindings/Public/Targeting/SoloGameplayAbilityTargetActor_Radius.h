// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B8f radius target-actor script override interposer (ledger 167).
// The class declaration and origin comments are retained verbatim apart from
// the module API macro rename.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTargetActor_Radius.h"

#include "SoloGameplayAbilityTargetActor_Radius.generated.h"

#define UE_API ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API

/**
 * Bridge
 */
UCLASS(Abstract, Blueprintable, notplaceable)
class UE_API ASoloGameplayAbilityTargetActor_Radius : public AGameplayAbilityTargetActor_Radius
{
	GENERATED_BODY()
	
public:
	ASoloGameplayAbilityTargetActor_Radius(const FObjectInitializer& ObjectInitializer=FObjectInitializer::Get());
	;
	
public:
	UFUNCTION(BlueprintCallable, category =GameplayAbilityTargetActor, BlueprintNativeEvent)
	void BP_StartTargeting(UGameplayAbility* Ability);
	void BP_StartTargeting_Implementation(UGameplayAbility* Ability) {return Super::StartTargeting(Ability); }
	virtual void StartTargeting(UGameplayAbility* Ability) override {return BP_StartTargeting(Ability); };
	
	UFUNCTION(BlueprintCallable, category =GameplayAbilityTargetActor, BlueprintNativeEvent)
	void BP_ConfirmTargetingAndContinue();
	void BP_ConfirmTargetingAndContinue_Implementation() {return Super::ConfirmTargetingAndContinue(); }
	virtual void ConfirmTargetingAndContinue() override {return BP_ConfirmTargetingAndContinue(); };
	
	UFUNCTION(ScriptCallable, Category = "GameplayAbility", DisplayName="MakeTargetData")
	FGameplayAbilityTargetDataHandle K2_MakeTargetData(const TArray<TWeakObjectPtr<AActor>>& Actors, const FVector& Origin) const
	{
		return MakeTargetData(Actors, Origin);
	}
	
	UFUNCTION(ScriptCallable, Category = "GameplayAbility", DisplayName="PerformOverlap")
	TArray<TWeakObjectPtr<AActor> >	K2_PerformOverlap(const FVector& Origin)
	{
		return PerformOverlap(Origin);
	};
};

#undef UE_API

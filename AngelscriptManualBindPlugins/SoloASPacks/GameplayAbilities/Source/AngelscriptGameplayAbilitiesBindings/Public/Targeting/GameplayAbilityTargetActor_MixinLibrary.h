// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// ShouldProduceTargetData keeps the origin null guard; the two delegate
// broadcast wrappers dereference the actor exactly like the origin did, so
// script callers must pass a live target actor.
#pragma once

#include "CoreMinimal.h"

#include "Abilities/GameplayAbilityTargetActor.h"
#include "Abilities/GameplayAbilityTargetTypes.h"

#include "GameplayAbilityTargetActor_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "AGameplayAbilityTargetActor"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API UGameplayAbilityTargetActor_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Ability System | TargetActor")
	static bool BP_ShouldProduceTargetData(const AGameplayAbilityTargetActor* TargetActor)
	{
		if (!TargetActor) return false;
		return TargetActor->ShouldProduceTargetData();
	};

	UFUNCTION(ScriptCallable, Category = "Ability System | TargetActor")
	static void TargetDataReadyDelegateBroadcast(const AGameplayAbilityTargetActor* TargetActor, const FGameplayAbilityTargetDataHandle& Handle)
	{
		return TargetActor->TargetDataReadyDelegate.Broadcast(Handle);
	};

	UFUNCTION(ScriptCallable, Category = "Ability System | TargetActor")
	static void CanceledDelegateBroadcast(const AGameplayAbilityTargetActor* TargetActor, const FGameplayAbilityTargetDataHandle& Handle)
	{
		return TargetActor->CanceledDelegate.Broadcast(Handle);
	};
};

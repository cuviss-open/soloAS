// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The engine UAbilityTask_WaitTargetData::BeginSpawningActor/FinishSpawningActor
// are UFUNCTIONs carrying meta=(BlueprintInternalUseOnly), which the Runtime
// reflection pass skips (Bind_BlueprintCallable.cpp); these mixin wrappers are
// therefore the only script-visible face, same role as in the origin.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Abilities/GameplayAbilityTargetActor.h"
#include "Abilities/Tasks/AbilityTask_WaitTargetData.h"

#include "AbilityTask_WaitTargetData_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UAbilityTask_WaitTargetData"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API UAbilityTask_WaitTargetData_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable, Category = "Abilities")
	static bool BeginSpawningActor(UAbilityTask_WaitTargetData* WaitTargetData, UGameplayAbility* OwningAbility, TSubclassOf<AGameplayAbilityTargetActor> Class, AGameplayAbilityTargetActor*& SpawnedActor)
	{
		return WaitTargetData->BeginSpawningActor(OwningAbility, Class, SpawnedActor);
	}

	UFUNCTION(ScriptCallable, Category = "Abilities")
	static AGameplayAbilityTargetActor* BeginSpawningActorValue(UAbilityTask_WaitTargetData* WaitTargetData, UGameplayAbility* OwningAbility, TSubclassOf<AGameplayAbilityTargetActor> Class)
	{
		if (WaitTargetData == nullptr)
			return nullptr;

		AGameplayAbilityTargetActor* SpawnedActor = nullptr;
		WaitTargetData->BeginSpawningActor(OwningAbility, Class, SpawnedActor);
		return SpawnedActor;
	}

	UFUNCTION(ScriptCallable, Category = "Abilities")
	static void FinishSpawningActor(UAbilityTask_WaitTargetData* WaitTargetData, UGameplayAbility* OwningAbility, AGameplayAbilityTargetActor* SpawnedActor)
	{
		WaitTargetData->FinishSpawningActor(OwningAbility, SpawnedActor);
	}
};

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTargetTypes.h"

#include "GameplayAbilityTargetDataHandle_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FGameplayAbilityTargetDataHandle"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API UGameplayAbilityTargetDataHandle_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/// ~~ From FGameplayAbilityTargetData
	UFUNCTION(ScriptCallable)
	static void BP_GetAllTargetActorsByClass(const FGameplayAbilityTargetDataHandle& DataHandle,TArray<TWeakObjectPtr<AActor>>& InTargetActors, UClass* InClass)
	{
		for (int i = 0; i < DataHandle.Num(); ++i)
		{
			const FGameplayAbilityTargetData* TempTarget = DataHandle.Get(i);
			if (!TempTarget) continue;
			auto TempActors = TempTarget->GetActors();
			for (auto TempActor : TempActors)
			{
				if (!TempActor.Get()) continue;
				if (TempActor->IsA(InClass))
				{
					InTargetActors.Add(TempActor);
				}
			}
		}
	}

	UFUNCTION(ScriptCallable)
	static void BP_GetAllTargetActors(const FGameplayAbilityTargetDataHandle& DataHandle,TArray<TWeakObjectPtr<AActor>>& InTargetActors)
	{
		for (int i = 0; i < DataHandle.Num(); ++i)
		{
			const FGameplayAbilityTargetData* TempTarget = DataHandle.Get(i);
			if (!TempTarget) continue;
			auto TempActors = TempTarget->GetActors();
			for (auto TempActor : TempActors)
			{
				if (!TempActor.Get()) continue;
				InTargetActors.Add(TempActor);
			}
		}
	}
};

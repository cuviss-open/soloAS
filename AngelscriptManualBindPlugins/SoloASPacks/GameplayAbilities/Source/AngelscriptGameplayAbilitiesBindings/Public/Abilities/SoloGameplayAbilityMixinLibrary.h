// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include "Abilities/GameplayAbility.h"


#include "SoloGameplayAbilityMixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UGameplayAbility"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API USoloGameplayAbilityMixinLibrary : public UObject
{
 GENERATED_BODY()
public:
// Copyright Cuviss Studio. MPL-2.0 contribution.


public:
	// --------------------------------------
	//  Accessors
	// --------------------------------------

	/** Returns how the ability is instanced when executed. This limits what an ability can do in its implementation. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static EGameplayAbilityInstancingPolicy::Type BP_ReadInstancingPolicy(
		const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetInstancingPolicy();
	}

	/** How an ability replicates state/events to everyone on the network */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static EGameplayAbilityReplicationPolicy::Type BP_ReadReplicationPolicy(
		const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetReplicationPolicy();
	}

	/** Where does an ability execute on the network? Does a client "ask and predict", "ask and wait", "don't ask (just do it)" */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static EGameplayAbilityNetExecutionPolicy::Type BP_ReadNetExecutionPolicy(
		const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetNetExecutionPolicy();
	}

	/** Where should an ability execute on the network? Provides protection from clients attempting to execute restricted abilities. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static EGameplayAbilityNetSecurityPolicy::Type BP_ReadNetSecurityPolicy(
		const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetNetSecurityPolicy();
	}

	/** Gets the current actor info bound to this ability - can only be called on instanced abilities. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static const FGameplayAbilityActorInfo& BP_GetCurrentActorInfo(
		UGameplayAbility* GameplayAbility)
	{
		return *GameplayAbility->GetCurrentActorInfo();
	}

	/** Gets the current activation info bound to this ability - can only be called on instanced abilities. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static FGameplayAbilityActivationInfo BP_ReadCurrentActivationInfo(
		const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetCurrentActivationInfo();
	}

	/** Gets the current activation info bound to this ability - can only be called on instanced abilities. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static FGameplayAbilityActivationInfo& BP_ReadCurrentActivationInfoRef(
		UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetCurrentActivationInfoRef();
	}

	/** Gets the current AbilitySpecHandle- can only be called on instanced abilities. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static FGameplayAbilitySpecHandle BP_GetCurrentAbilitySpecHandle(
		const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->GetCurrentAbilitySpecHandle();
	}


	/** Retrieves the actual AbilitySpec for this ability. Can only be called on instanced abilities. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static FGameplayAbilitySpec& BP_GetCurrentAbilitySpec(
		const UGameplayAbility* GameplayAbility)
	{

		if (GameplayAbility->GetCurrentAbilitySpec())
		{
			return *GameplayAbility->GetCurrentAbilitySpec();
		}
		static FGameplayAbilitySpec EmptySpec;
		return EmptySpec;
	}

	/** Returns an effect context, given a specified actor info */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static FGameplayEffectContextHandle BP_MakeEffectContext(
		const UGameplayAbility* GameplayAbility, const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo& ActorInfo)
	{
		return GameplayAbility->MakeEffectContext(Handle, &ActorInfo);
	};

	/** Add the Ability's tags to the given GameplayEffectSpec. This is likely to be overridden per project. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static void BP_ApplyAbilityTagsToGameplayEffectSpec(
		const UGameplayAbility* GameplayAbility, FGameplayEffectSpec& Spec,
		FGameplayAbilitySpec& AbilitySpec)
	{
		GameplayAbility->ApplyAbilityTagsToGameplayEffectSpec(Spec, &AbilitySpec);
	};

	/** True if this ability is currently active */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static bool BP_IsActive(const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->IsActive();
	}

	/** Is this ability triggered from TriggerData (or is it triggered explicitly through input/game code) */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static bool BP_IsTriggered(const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->IsTriggered();
	};

	/** Is this ability running on a predicting client? This is false in single player. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static bool BP_IsPredictingClient(const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->IsPredictingClient();
	}

	/** True if this is on the server and is being executed for a non-local player, false in single player. */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static bool BP_IsForRemoteClient(const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->IsForRemoteClient();
	}

	/** True if this has been instanced, always true for blueprints */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static bool BP_IsInstantiated(const UGameplayAbility* GameplayAbility)
	{
		return GameplayAbility->IsInstantiated();
	}

	/** Returns all tags that can put this ability into cooldown */
	UFUNCTION(BlueprintCallable, Category = Ability)
	static const FGameplayTagContainer& BP_GetCooldownTags(const UGameplayAbility* GameplayAbility)
	{
		 return *GameplayAbility->GetCooldownTags();
	}


};

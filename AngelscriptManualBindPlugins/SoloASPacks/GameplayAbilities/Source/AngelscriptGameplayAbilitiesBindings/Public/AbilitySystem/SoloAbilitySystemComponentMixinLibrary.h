// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include "AbilitySystemComponent.h"

#include "AttributeSet.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayEffectTypes.h"

#include "SoloAbilitySystemComponentMixinLibrary.generated.h"

DECLARE_DYNAMIC_DELEGATE_TwoParams(FOnGameplayEffectTagCountChanged_Dynamic, const FGameplayTag, InTag, int32, InInt);

UCLASS(Meta = (ScriptMixin = "UAbilitySystemComponent"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API USoloAbilitySystemComponentMixinLibrary : public UObject
{
 GENERATED_BODY()
public:
// Copyright Cuviss Studio. MPL-2.0 contribution.


public:
#pragma region IGameplayTagAssetInterface
	/**
	 * Get any owned gameplay tags on the asset
	 *
	 * @param OutTags	[OUT] Set of tags on the asset
	 */
	UFUNCTION(ScriptCallable, Category = "AbilitySystemComponent | IGameplayTagAssetInterface")
	static void GetOwnedGameplayTags_Inf(const UAbilitySystemComponent* AbilitySystemComponent,
	                                     FGameplayTagContainer& TagContainer)
	{
		return AbilitySystemComponent->GetOwnedGameplayTags(TagContainer);
	}

	/**
	 * Check if the asset has a gameplay tag that matches against the specified tag (expands to include parents of asset tags)
	 *
	 * @param TagToCheck	Tag to check for a match
	 *
	 * @return True if the asset has a gameplay tag that matches, false if not
	 */
	UFUNCTION(ScriptCallable, Category = "AbilitySystemComponent | IGameplayTagAssetInterface")
	static bool HasMatchingGameplayTag_Inf(const UAbilitySystemComponent* Object,
	                                       FGameplayTag TagToCheck)
	{
		return Object->HasMatchingGameplayTag(TagToCheck);
	}

	/**
	 * Check if the asset has gameplay tags that matches against all of the specified tags (expands to include parents of asset tags)
	 *
	 * @param TagContainer			Tag container to check for a match
	 *
	 * @return True if the asset has matches all of the gameplay tags, will be true if container is empty
	 */
	UFUNCTION(ScriptCallable, Category = "AbilitySystemComponent | IGameplayTagAssetInterface")
	static bool HasAllMatchingGameplayTags_Inf(const UAbilitySystemComponent* Object,
	                                           const FGameplayTagContainer& TagContainer)
	{
		return Object->HasAllMatchingGameplayTags(TagContainer);
	}

	/**
	 * Check if the asset has gameplay tags that matches against any of the specified tags (expands to include parents of asset tags)
	 *
	 * @param TagContainer			Tag container to check for a match
	 *
	 * @return True if the asset has matches any of the gameplay tags, will be false if container is empty
	 */
	UFUNCTION(ScriptCallable, Category = "AbilitySystemComponent | IGameplayTagAssetInterface")
	static bool HasAnyMatchingGameplayTags_Inf(const UAbilitySystemComponent* Object,
	                                           const FGameplayTagContainer& TagContainer)
	{
		return Object->HasAnyMatchingGameplayTags(TagContainer);
	}
#pragma endregion


	/**
	 * Does this ability system component have this attribute?
	 *
	 * @param Attribute	Handle of the gameplay effect to retrieve target tags from
	 *
	 * @return true if Attribute is valid and this ability system component contains an attribute set that contains Attribute. Returns false otherwise.
	 */
	UFUNCTION(ScriptCallable)
	static bool HasAttributeSetForAttribute(
		const UAbilitySystemComponent* AbilitySystemComponent, FGameplayAttribute Attribute)
	{
		return AbilitySystemComponent->HasAttributeSetForAttribute(Attribute);
	};

	/** Remove all current AttributeSets and register the ones in the passed array. Note that it's better to call Add/Remove directly when possible. */
	UFUNCTION(ScriptCallable)
	static void ReplaceSpawnedAttributes(UAbilitySystemComponent* AbilitySystemComponent,
	                                 const TArray<UAttributeSet*>& NewAttributeSet)
	{
		return AbilitySystemComponent->SetSpawnedAttributes(NewAttributeSet);
	};

	/** Sets the base value of an attribute. Existing active modifiers are NOT cleared and will act upon the new base value. */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void BP_SetNumericAttributeBase(UAbilitySystemComponent* AbilitySystemComponent,
	                                       const FGameplayAttribute& Attribute,
	                                       float NewBaseValue)
	{
		return AbilitySystemComponent->SetNumericAttributeBase(Attribute, NewBaseValue);
	};

	/** Gets the base value of an attribute. That is, the value of the attribute with no stateful modifiers */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static float BP_GetNumericAttributeBase(
		const UAbilitySystemComponent* AbilitySystemComponent,
		const FGameplayAttribute& Attribute)
	{
		return AbilitySystemComponent->GetNumericAttributeBase(Attribute);
	};

	/**
	*	Applies an in-place mod to the given attribute. This correctly update the attribute's aggregator, updates the attribute set property,
	*	and invokes the OnDirty callbacks.
	*	This does not invoke Pre/PostGameplayEffectExecute calls on the attribute set. This does no tag checking, application requirements, immunity, etc.
	*	No GameplayEffectSpec is created or is applied!
	*	This should only be used in cases where applying a real GameplayEffectSpec is too slow or not possible.
	*/
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void BP_ApplyModToAttribute(UAbilitySystemComponent* AbilitySystemComponent,
	                                   const FGameplayAttribute& Attribute,
	                                   TEnumAsByte<EGameplayModOp::Type> ModifierOp,
	                                   float ModifierMagnitude)
	{
		return AbilitySystemComponent->ApplyModToAttribute(
			Attribute, ModifierOp, ModifierMagnitude);
	};

	/**
	 *  Applies an inplace mod to the given attribute. Unlike ApplyModToAttribute this function will run on the client or server.
	 *  This may result in problems related to prediction and will not roll back properly.
	 */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void BP_ApplyModToAttributeUnsafe(UAbilitySystemComponent* AbilitySystemComponent,
	                                         const FGameplayAttribute& Attribute,
	                                         TEnumAsByte<EGameplayModOp::Type> ModifierOp,
	                                         float ModifierMagnitude)
	{
		return AbilitySystemComponent->ApplyModToAttributeUnsafe(
			Attribute, ModifierOp, ModifierMagnitude);
	};

	/** Returns current (final) value of an attribute */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static float BP_GetNumericAttribute(const UAbilitySystemComponent* AbilitySystemComponent,
	                                    const FGameplayAttribute& Attribute)
	{
		return AbilitySystemComponent->GetNumericAttribute(Attribute);
	};

	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static float BP_GetNumericAttributeChecked(
		const UAbilitySystemComponent* AbilitySystemComponent,
		const FGameplayAttribute& Attribute)
	{
		return AbilitySystemComponent->GetNumericAttributeChecked(Attribute);
	};

	/** Returns an attribute value, after applying tag filters */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static float BP_GetFilteredAttributeValue(UAbilitySystemComponent* AbilitySystemComponent,
	                                          const FGameplayAttribute& Attribute,
	                                          const FGameplayTagRequirements& SourceTags,
	                                          const FGameplayTagContainer& TargetTags,
	                                          const TArray<FActiveGameplayEffectHandle>&
	                                          HandlesToIgnore)
	{
		return AbilitySystemComponent->GetFilteredAttributeValue(
			Attribute, SourceTags, TargetTags, HandlesToIgnore);
	};

	/// GE
	/** Returns the sum of StackCount of all gameplay effects that pass query */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static int32 BP_GetAggregatedStackCount(const UAbilitySystemComponent* AbilitySystemComponent, const FGameplayEffectQuery& Query)
	{
		return AbilitySystemComponent->GetAggregatedStackCount(Query);
	};

	/** Returns the total duration of a gameplay effect */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static float BP_GetGameplayEffectDuration(const UAbilitySystemComponent* AbilitySystemComponent, FActiveGameplayEffectHandle Handle)
	{
		return AbilitySystemComponent->GetGameplayEffectDuration(Handle);
	};

	/** Called whenever the server time replicates via the game state to keep our cooldown timers in sync with the server */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void BP_RecomputeGameplayEffectStartTimes(UAbilitySystemComponent* AbilitySystemComponent, const float WorldTime, const float ServerWorldTime)
	{
		return AbilitySystemComponent->RecomputeGameplayEffectStartTimes(WorldTime, ServerWorldTime);
	};

	/** Return start time and total duration of a gameplay effect */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void BP_GetGameplayEffectStartTimeAndDuration(const UAbilitySystemComponent* AbilitySystemComponent, FActiveGameplayEffectHandle Handle, float& StartEffectTime, float& Duration)
	{
		return AbilitySystemComponent->GetGameplayEffectStartTimeAndDuration(Handle, StartEffectTime, Duration);
	}

	/** Triggers an ability from a gameplay event, will only trigger on local/server depending on execution flags (ActorInfo and Component is not used by original code!)*/
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static bool BP_TriggerAbilityFromGameplayEvent(UAbilitySystemComponent* AbilitySystemComponent, FGameplayAbilitySpecHandle AbilityToTrigger, FGameplayAbilityActorInfo& ActorInfo, FGameplayTag Tag, const FGameplayEventData& Payload, UAbilitySystemComponent* Component)
	{
		if (!Component) return false;
		return  AbilitySystemComponent->TriggerAbilityFromGameplayEvent(AbilityToTrigger, &ActorInfo, Tag, &Payload, *Component);
	};

	/** Triggers an ability from a gameplay event, will only trigger on local/server depending on execution flags (ActorInfo and Component is not used by original code! Remove it here!)*/
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static bool BP_TriggerAbilityFromGameplayEvent_Simple(UAbilitySystemComponent* AbilitySystemComponent, FGameplayAbilitySpecHandle AbilityToTrigger, FGameplayTag Tag, const FGameplayEventData& Payload)
	{
		// (ActorInfo and Component is not used by original TriggerAbilityFromGameplayEvent!)
		FGameplayAbilityActorInfo ActorInfo {};
		return  AbilitySystemComponent->TriggerAbilityFromGameplayEvent(AbilityToTrigger, &ActorInfo, Tag, &Payload, *AbilitySystemComponent);
	};

	/** Forces avatar actor to update it's replication. Useful for things like needing to replication for movement / locations reasons. */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void ForceAvatarReplication(UAbilitySystemComponent* AbilitySystemComponent)
	{
		AbilitySystemComponent->ForceAvatarReplication();
	};

	/** When true, we will not replicate active gameplay effects for this ability system component, so attributes and tags */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void SetReplicationMode(UAbilitySystemComponent* AbilitySystemComponent, EGameplayEffectReplicationMode NewReplicationMode)
	{
		AbilitySystemComponent->SetReplicationMode(NewReplicationMode);
	};


};

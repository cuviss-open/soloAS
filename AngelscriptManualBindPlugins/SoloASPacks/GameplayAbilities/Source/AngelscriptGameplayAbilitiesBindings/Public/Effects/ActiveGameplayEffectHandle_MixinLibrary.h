// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "ActiveGameplayEffectHandle.h"

#include "ActiveGameplayEffectHandle_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FActiveGameplayEffectHandle"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API UActiveGameplayEffectHandle_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Returns the ability system component that created this handle */
	UFUNCTION(BlueprintCallable, category = ActiveGameplayEffectHandle)
	static UAbilitySystemComponent* BP_GetOwningAbilitySystemComponent(
		const FActiveGameplayEffectHandle& ThisStruct)
	{
		return ThisStruct.GetOwningAbilitySystemComponent();
	}

	/** Remove this from the GetOwningAbilitySystemComponent map */
	UFUNCTION(BlueprintCallable, category = ActiveGameplayEffectHandle)
	static void BP_RemoveFromGlobalMap(FActiveGameplayEffectHandle& ThisStruct)
	{
		ThisStruct.RemoveFromGlobalMap();
	};

	UFUNCTION(BlueprintCallable, category = ActiveGameplayEffectHandle)
	static FString BP_ToString(FActiveGameplayEffectHandle& ThisStruct)
	{
		return ThisStruct.ToString();
	}

	UFUNCTION(ScriptCallable, category = ActiveGameplayEffectHandle)
	static bool opEquals(const FActiveGameplayEffectHandle& ThisStruct,
						 const FActiveGameplayEffectHandle& Other)
	{
		return ThisStruct == Other;
	}

	UFUNCTION(ScriptCallable, category = ActiveGameplayEffectHandle)
	static bool opNotEquals(const FActiveGameplayEffectHandle& ThisStruct,
						 const FActiveGameplayEffectHandle& Other)
	{
		return ThisStruct != Other;
	}
};

UCLASS(Meta = (ScriptMixin = "UAbilitySystemComponent"))
class ANGELSCRIPTGAMEPLAYABILITIESBINDINGS_API UActiveGameplayEffectHandle_MixinLibrary_Generate : public UObject
{
	GENERATED_BODY()

public:
	/** Creates a new handle, will be set to successfully applied */
	UFUNCTION(BlueprintCallable, category = AbilitySystemComponent)
	static FActiveGameplayEffectHandle GenerateNewHandle(
		UAbilitySystemComponent* OwningComponent)
	{
		return FActiveGameplayEffectHandle::GenerateNewHandle(OwningComponent);
	};
};

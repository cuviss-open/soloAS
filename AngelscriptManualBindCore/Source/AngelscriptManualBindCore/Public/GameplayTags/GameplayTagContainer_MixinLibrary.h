// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B7b FGameplayTagContainer array support (inventory 113):
// GetGameplayTagArray remains a Manual mixin. GetByIndex and IsValidIndex are
// owned by the AutoBind Generated direct route so their VM registration has
// an exact owner record rather than an ambiguous pre-existing UFUNCTION.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

#include "GameplayTagContainer_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FGameplayTagContainer"))
class ANGELSCRIPTMANUALBINDCORE_API UGameplayTagContainer_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	
	UFUNCTION(ScriptCallable)
	static void GetGameplayTagArray(const FGameplayTagContainer& ThisStruct, TArray<FGameplayTag>& InOutGameplayTags)  
	{
		return ThisStruct.GetGameplayTagArray(InOutGameplayTags);
	}
};

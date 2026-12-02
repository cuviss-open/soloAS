// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Batch B8a scope (ledger 174): expose the protected gameplay-tag property
// mapping array
// through the value-type interposer; the declaration body is preserved.

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"
 
#include "SoloGameplayTagBlueprintPropertyMap.generated.h"

/*
 * PropertyMappings is protected, only can be editted in default
 * expose PropertyMappings to edit easily
 */
USTRUCT(BlueprintType)
struct FSoloGameplayTagBlueprintPropertyMap : public  FGameplayTagBlueprintPropertyMap
{
	GENERATED_BODY()
	
	void PropertyMappings_Add(const FGameplayTagBlueprintPropertyMapping& InPropertyMapping)
	{
		PropertyMappings.Add(InPropertyMapping);
	}

	void PropertyMappings_AddUnique(const FGameplayTagBlueprintPropertyMapping& InPropertyMapping)
	{
		for (auto PropertyMapping: PropertyMappings)
		{
			if (PropertyMapping.PropertyName == InPropertyMapping.PropertyName || PropertyMapping.PropertyToEdit == InPropertyMapping.PropertyToEdit)
			{
				return;
			}
		}
		PropertyMappings.Add(InPropertyMapping);
	}

	void PropertyMappings_Append(const TArray<FGameplayTagBlueprintPropertyMapping>& InPropertyMappings)
	{
		PropertyMappings.Append(InPropertyMappings);
	}
	
	TArray<FGameplayTagBlueprintPropertyMapping> GetPropertyMappings()
	{
		return PropertyMappings;
	}
};

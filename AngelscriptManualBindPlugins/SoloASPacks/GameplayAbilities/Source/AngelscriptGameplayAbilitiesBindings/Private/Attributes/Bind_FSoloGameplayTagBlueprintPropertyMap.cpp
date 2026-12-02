// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Batch B8a scope (ledger 93): manual value-type bindings for the derived
// gameplay-tag property map. The origin method declarations and binding order are kept.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "SoloGameplayTagBlueprintPropertyMap.h"


AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FSoloGameplayTagBlueprintPropertyMap((int32)FAngelscriptBinds::EOrder::Late + 200,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass( "FSoloGameplayTagBlueprintPropertyMap");

	// auto ThisBind = FAngelscriptBinds::ExistingClass("legacy helper");
#if PLATFORM_MAC
	ThisBind.Method("void Initialize(UObject Owner, UAbilitySystemComponent ASC)", [](FSoloGameplayTagBlueprintPropertyMap& Self, UObject* Owner, UAbilitySystemComponent* ASC) { Self.Initialize(Owner, ASC); });
#else
	ThisBind.Method("void Initialize(UObject Owner, UAbilitySystemComponent ASC)", METHODPR_TRIVIAL(void, FSoloGameplayTagBlueprintPropertyMap, Initialize, (UObject*, UAbilitySystemComponent*)));
#endif
	ThisBind.Method("void ApplyCurrentTags()", METHOD_TRIVIAL(FSoloGameplayTagBlueprintPropertyMap, ApplyCurrentTags));

	ThisBind.Method("void PropertyMappings_Add(const FGameplayTagBlueprintPropertyMapping& InPropertyMapping)", METHODPR_TRIVIAL(void, FSoloGameplayTagBlueprintPropertyMap, PropertyMappings_Add, (const FGameplayTagBlueprintPropertyMapping& InPropertyMapping)));
	ThisBind.Method("void PropertyMappings_AddUnique(const FGameplayTagBlueprintPropertyMapping& InPropertyMapping)", METHODPR_TRIVIAL(void, FSoloGameplayTagBlueprintPropertyMap, PropertyMappings_AddUnique, (const FGameplayTagBlueprintPropertyMapping& InPropertyMapping)));
	ThisBind.Method("void PropertyMappings_Append(const TArray<FGameplayTagBlueprintPropertyMapping>& InPropertyMappings)", METHODPR_TRIVIAL(void, FSoloGameplayTagBlueprintPropertyMap, PropertyMappings_Append, (const TArray<FGameplayTagBlueprintPropertyMapping>& InPropertyMappings)));
	ThisBind.Method("TArray<FGameplayTagBlueprintPropertyMapping> GetPropertyMappings()", METHOD_TRIVIAL(FSoloGameplayTagBlueprintPropertyMap, GetPropertyMappings));
});

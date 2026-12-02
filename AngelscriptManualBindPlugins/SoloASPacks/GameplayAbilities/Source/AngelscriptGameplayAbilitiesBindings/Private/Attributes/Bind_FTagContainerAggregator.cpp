// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FTagContainerAggregator is USTRUCT() without BlueprintType and without any
// BlueprintVisible property, so the Runtime reflection pass skips it; the
// origin used legacy registration macro. Mirrored here by setting the
// ForceAngelscriptBind metadata before Bind_StructDeclarations (Early - 1).
//
// UE-AS fork 5.7 deviation: FTagContainerAggregator::GetAggregatedTags returns
// const FGameplayTagContainer* (nullable when the cache is invalid) instead of
// a reference. The AS-visible signature stays byte-identical to the origin and
// falls back to FGameplayTagContainer::EmptyContainer on null.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "GameplayEffectTypes.h"

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FTagContainerAggregator((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	// Equivalent of the origin legacy registration macro(FTagContainerAggregator).
	if (UScriptStruct* Struct = FTagContainerAggregator::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTagContainerAggregator((int32)FAngelscriptBinds::EOrder::Late + 101, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FTagContainerAggregator");

	// keep-with-fix: the origin's explicit copy constructor is dropped; the
	// reflected (force-bound) UScriptStruct already registers one, and the
	// duplicate made FTagContainerAggregator(Other) calls ambiguous.

	ThisBind.Method("FGameplayTagContainer& GetActorTags()", [](FTagContainerAggregator& Address) -> FGameplayTagContainer&
	{
		return Address.GetActorTags();
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Returns tags from the source or target actor\n");

	ThisBind.Method("FGameplayTagContainer& GetSpecTags()", [](FTagContainerAggregator& Address) -> FGameplayTagContainer&
	{
		return Address.GetSpecTags();
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Get tags that came from the effect spec\n");

	ThisBind.Method("const FGameplayTagContainer& GetAggregatedTags() const", [](const FTagContainerAggregator& Address) -> const FGameplayTagContainer&
	{
		if (const FGameplayTagContainer* AggregatedTags = Address.GetAggregatedTags())
		{
			return *AggregatedTags;
		}
		return FGameplayTagContainer::EmptyContainer;
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Returns combination of spec and actor tags\n");
});

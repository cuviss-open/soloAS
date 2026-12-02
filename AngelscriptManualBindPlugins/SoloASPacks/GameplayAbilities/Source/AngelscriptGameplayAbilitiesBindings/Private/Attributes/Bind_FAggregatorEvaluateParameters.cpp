// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FAggregatorEvaluateParameters is a plain C++ struct (no USTRUCT), declared
// here through the Manual plain-struct helper.
//
// Excluded from the origin file: the FGameplayEffectExecutionParameters block
// (constructor + WrappedParams property). FGameplayEffectExecutionParameters is
// not an engine type in UE-AS fork UE 5.7; it is a USTRUCT owned by the AngelscriptGAS
// product (AngelscriptGAS/Source/Public/FunctionLibraries/AngelscriptGameplayEffectUtils.h),
// which AutoBind Manual may not reference under the AngelscriptAutoBind ->
// Angelscript-only dependency boundary. AngelscriptGAS already exposes the
// WrappedParams members through UGameplayEffectExecutionParametersMixinLibrary.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "GameplayEffectAggregator.h"

#include "Shared/ManualBindHelpers.h"

MANUAL_BIND_PLAIN_STRUCT(FAggregatorEvaluateParameters)

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FAggregatorEvaluateParameters((int32)FAngelscriptBinds::EOrder::Late + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FAggregatorEvaluateParameters");

	ThisBind.Constructor("void f()", [](FAggregatorEvaluateParameters* Address)
	{
		new(Address) FAggregatorEvaluateParameters();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FAggregatorEvaluateParameters");

	// Origin semantics: stores pointers to the caller's tag containers.
	// The stored pointers alias the script-side arguments and dangle once
	// those go out of scope; kept byte-identical to the origin on purpose.
	ThisBind.Constructor("void f(const FGameplayTagContainer& SourceTags,const FGameplayTagContainer& TargetTags)", [](FAggregatorEvaluateParameters* Address,
		const FGameplayTagContainer& SourceTags,
		const FGameplayTagContainer& TargetTags)
	{
		auto Temp = FAggregatorEvaluateParameters();
		Temp.SourceTags = &SourceTags;
		Temp.TargetTags = &TargetTags;
		new(Address) FAggregatorEvaluateParameters(Temp);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FAggregatorEvaluateParameters");

	ThisBind.Property("TArray<FActiveGameplayEffectHandle> IgnoreHandles", &FAggregatorEvaluateParameters::IgnoreHandles);
	ThisBind.Property("FGameplayTagContainer AppliedSourceTagFilter", &FAggregatorEvaluateParameters::AppliedSourceTagFilter);
	ThisBind.Property("FGameplayTagContainer AppliedTargetTagFilter", &FAggregatorEvaluateParameters::AppliedTargetTagFilter);
	ThisBind.Property("bool IncludePredictiveMods", &FAggregatorEvaluateParameters::IncludePredictiveMods);

	ThisBind.Method("const FGameplayTagContainer& GetSourceTags() const", [](const FAggregatorEvaluateParameters& Params) -> const FGameplayTagContainer&
	{
		if (!Params.SourceTags)
		{
			// return an empty FGameplayTagContainer
			return FGameplayTagContainer::EmptyContainer;
		}
		return *Params.SourceTags;
	});

	ThisBind.Method("const FGameplayTagContainer& GetTargetTags() const", [](const FAggregatorEvaluateParameters& Params) -> const FGameplayTagContainer&
	{
		if (!Params.TargetTags)
		{
			// return an empty FGameplayTagContainer
			return FGameplayTagContainer::EmptyContainer;
		}
		return *Params.TargetTags;
	});
});

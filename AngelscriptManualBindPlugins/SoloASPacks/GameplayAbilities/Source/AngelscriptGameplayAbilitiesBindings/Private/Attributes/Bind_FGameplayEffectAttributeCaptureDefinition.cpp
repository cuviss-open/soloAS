// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FGameplayEffectAttributeCaptureDefinition is USTRUCT(BlueprintType) and
// auto-registers; this adds the origin's three-argument constructor, the
// comparison operators, and ToSimpleString.
// The property binds remain commented out exactly as in the origin: the
// AngelscriptGAS product already covers member access through
// UGameplayEffectAttributeCaptureDefinitionMixinLibrary.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "GameplayEffectAttributeCaptureDefinition.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_GameplayEffectAttributeCaptureDefinition((int32)FAngelscriptBinds::EOrder::Late + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayEffectAttributeCaptureDefinition");

	ThisBind.Constructor("void f(FGameplayAttribute InAttribute, EGameplayEffectAttributeCaptureSource InSource, bool InSnapshot)", [](FGameplayEffectAttributeCaptureDefinition* Address, FGameplayAttribute InAttribute, EGameplayEffectAttributeCaptureSource InSource, bool InSnapshot)
	{
		new(Address) FGameplayEffectAttributeCaptureDefinition(InAttribute, InSource, InSnapshot);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FGameplayEffectAttributeCaptureDefinition");

	// ThisBind.Property("FGameplayAttribute AttributeToCapture", &FGameplayEffectAttributeCaptureDefinition::AttributeToCapture);
	// ThisBind.Property("EGameplayEffectAttributeCaptureSource AttributeSource",&FGameplayEffectAttributeCaptureDefinition::AttributeSource);
	// ThisBind.Property("bool bSnapshot",&FGameplayEffectAttributeCaptureDefinition::bSnapshot);

	ThisBind.Method("bool opEquals(const FGameplayEffectAttributeCaptureDefinition& Other) const", [](const FGameplayEffectAttributeCaptureDefinition& Address, const FGameplayEffectAttributeCaptureDefinition& Other)
	{
		return Address == Other;
	});
	ThisBind.Method("bool opNotEquals(const FGameplayEffectAttributeCaptureDefinition& Other) const", [](const FGameplayEffectAttributeCaptureDefinition& Address, const FGameplayEffectAttributeCaptureDefinition& Other)
	{
		return Address != Other;
	});

});

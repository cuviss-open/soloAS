// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"

namespace
{
bool SpecEquals(const FGameplayAbilitySpec& Spec, const FGameplayAbilitySpec& Other)
{
	return Spec.Handle == Other.Handle && Spec.Ability == Other.Ability && Spec.Level == Other.Level
		&& Spec.InputID == Other.InputID && Spec.SourceObject == Other.SourceObject;
}
}

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayAbilitySpec_Comparison(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Spec = FAngelscriptBinds::ExistingClass("FGameplayAbilitySpec");
	Spec.Method("bool IsValid() const", [](const FGameplayAbilitySpec& Value) { return !SpecEquals(Value, FGameplayAbilitySpec()); });
	Spec.Method("bool opEquals(const FGameplayAbilitySpec& Other) const", [](const FGameplayAbilitySpec& Value, const FGameplayAbilitySpec& Other) { return SpecEquals(Value, Other); });
	Spec.Method("bool opNotEquals(const FGameplayAbilitySpec& Other) const", [](const FGameplayAbilitySpec& Value, const FGameplayAbilitySpec& Other) { return !SpecEquals(Value, Other); });

	FAngelscriptBinds Handle = FAngelscriptBinds::ExistingClass("FGameplayAbilitySpecHandle");
	Handle.Method("bool IsValid() const", [](const FGameplayAbilitySpecHandle& Value) { return Value.IsValid(); });
	Handle.Method("bool opEquals(const FGameplayAbilitySpecHandle& Other) const", [](const FGameplayAbilitySpecHandle& Value, const FGameplayAbilitySpecHandle& Other) { return Value == Other; });
	Handle.Method("bool opNotEquals(const FGameplayAbilitySpecHandle& Other) const", [](const FGameplayAbilitySpecHandle& Value, const FGameplayAbilitySpecHandle& Other) { return Value != Other; });
	Handle.Method("FString ToString() const", [](const FGameplayAbilitySpecHandle& Value) { return Value.ToString(); });
});

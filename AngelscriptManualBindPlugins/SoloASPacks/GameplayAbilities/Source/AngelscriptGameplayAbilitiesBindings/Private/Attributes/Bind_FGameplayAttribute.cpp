// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "AttributeSet.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayAttribute_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("FGameplayAttribute");
	Bind.Method("void SetNumericValueChecked(float32& NewValue, UAttributeSet Dest)", [](FGameplayAttribute& Attribute, float& NewValue, UAttributeSet* Dest) { Attribute.SetNumericValueChecked(NewValue, Dest); });
	Bind.Method("float32 GetNumericValue(const UAttributeSet Src) const", [](const FGameplayAttribute& Attribute, const UAttributeSet* Src) { return Attribute.GetNumericValue(Src); });
	Bind.Method("float32 GetNumericValueChecked(const UAttributeSet Src) const", [](const FGameplayAttribute& Attribute, const UAttributeSet* Src) { return Attribute.GetNumericValueChecked(Src); });
	Bind.Method("const FGameplayAttributeData& GetGameplayAttributeData(const UAttributeSet Src) const", [](const FGameplayAttribute& Attribute, const UAttributeSet* Src) -> const FGameplayAttributeData& { return *Attribute.GetGameplayAttributeData(Src); });
	Bind.Method("FString GetName() const", [](const FGameplayAttribute& Attribute) { return Attribute.GetName(); });
	Bind.Method("bool IsEqualTo(const FGameplayAttribute& Other) const", [](const FGameplayAttribute& Attribute, const FGameplayAttribute& Other) { return Attribute == Other; });
	Bind.Method("bool IsNotEqualTo(const FGameplayAttribute& Other) const", [](const FGameplayAttribute& Attribute, const FGameplayAttribute& Other) { return Attribute != Other; });
});

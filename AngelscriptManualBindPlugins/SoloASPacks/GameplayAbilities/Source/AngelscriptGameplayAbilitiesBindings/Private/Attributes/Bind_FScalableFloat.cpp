// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FScalableFloat is USTRUCT(BlueprintType), so the Runtime reflection pass
// declares the value type; this file only adds the origin's extra constructors
// and methods on top of the reflected struct.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "ScalableFloat.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FScalableFloat(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FScalableFloat");

	ThisBind.Constructor("void f(float32 InInitialValue)", [](FScalableFloat* Address, float InInitialValue)
	{
		new(Address) FScalableFloat(InInitialValue);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FScalableFloat");

	// The engine methods take const FString* context; the origin AS signatures
	// take const FString& with a default and forward the address.
	ThisBind.Method("float32 GetValueAtLevel(const float32 Level, const FString& ContextString = FString()) const", [](const FScalableFloat& Address, const float Level, const FString& ContextString)
	{
		return Address.GetValueAtLevel(Level, &ContextString);
	});
	SCRIPT_BIND_DOCUMENTATION("Returns the scaled value at a given level");

	ThisBind.Method("float32 EvaluateAtLevelZero(const FString& ContextString = FString()) const", [](const FScalableFloat& Address, const FString& ContextString)
	{
		return Address.GetValue(&ContextString);
	});
	SCRIPT_BIND_DOCUMENTATION("Returns the scaled value at level 0");

	ThisBind.Method("bool AsBool(float32 Level = 0, const FString& ContextString = FString()) const", [](const FScalableFloat& Address, const float Level, const FString& ContextString)
	{
		return Address.AsBool(Level, &ContextString);
	});
	SCRIPT_BIND_DOCUMENTATION("Used when using a scalable float as a bool ");

	// Deviation note: the engine returns int32, but the origin AS signature
	// declares bool; the conversion is made explicit here. The AS-visible name
	// and signature stay byte-identical to the origin.
	ThisBind.Method("bool AsInteger(float32 Level = 0, const FString& ContextString = FString()) const", [](const FScalableFloat& Address, const float Level, const FString& ContextString) -> bool
	{
		return Address.AsInteger(Level, &ContextString) != 0;
	});
	SCRIPT_BIND_DOCUMENTATION("Returns the value as an int32 ");


	ThisBind.Method("void AssignConstantValue(float32 NewValue)", [](FScalableFloat& Address, float NewValue)
	{
		Address.SetValue(NewValue);
	});
	SCRIPT_BIND_DOCUMENTATION("Sets a constant value and clears the scaling curve.");

	ThisBind.Method("void SetScalingValue(float32 InCoefficient, FName InRowName, const UCurveTable& InTable)", [](FScalableFloat& Address, float InCoefficient, FName InRowName, UCurveTable* InTable)
	{
		Address.SetScalingValue(InCoefficient, InRowName, InTable);
	});
	SCRIPT_BIND_DOCUMENTATION("Overrides the raw value and curve reference of the scalable float.");




	ThisBind.Method("bool opEquals(const FScalableFloat& Other) const", [](const FScalableFloat& Address, const FScalableFloat& Other)
	{
		return Address == Other;
	});
	SCRIPT_BIND_DOCUMENTATION("Checks if two scalable floats are equal.");

	ThisBind.Method("bool opNotEquals(const FScalableFloat& Other) const", [](const FScalableFloat& Address, const FScalableFloat& Other)
	{
		return Address != Other;
	});
	SCRIPT_BIND_DOCUMENTATION("Checks if two scalable floats are not equal.");
});

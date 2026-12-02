// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

#include "Color_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FLinearColor"))
class ANGELSCRIPTMANUALBINDCORE_API ULinearColor_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Converts a LinearColor to a vector */
	UFUNCTION(ScriptCallable)
	static FVector ToRGBVector(const FLinearColor& InLinearColor)
	{
		return FVector(InLinearColor);
	}
};

UCLASS(Meta = (ScriptMixin = "FColor"))
class ANGELSCRIPTMANUALBINDCORE_API UColor_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable)
	static FLinearColor ToLinearColor(const FColor& InColor)
	{
		return FLinearColor(InColor);
	}

	UFUNCTION(ScriptCallable)
	static FVector ToRGBVector(const FColor& InColor)
	{
		return FVector(FLinearColor(InColor));
	}
};

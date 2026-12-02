// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// GetGeneratedClass is intentionally omitted because Runtime BlueprintMixinLibrary.h
// already exposes an equivalent UBlueprintCore/UBlueprint ScriptMixin method.
#pragma once

#include "CoreMinimal.h"
#include "Engine/Blueprint.h"

#include "Blueprint_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UBlueprint"))
class ANGELSCRIPTMANUALBINDCORE_API UBlueprint_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable)
	static UClass* GetParentClass(UBlueprint* Object)
	{
		return Object != nullptr ? Object->ParentClass : nullptr;
	}

	UFUNCTION(ScriptCallable)
	static void SetParentClass(UBlueprint* Object, const TSubclassOf<UObject>& NewParentClass)
	{
		Object->ParentClass = NewParentClass;
	}

	UFUNCTION(ScriptCallable)
	static void SetGeneratedClass(UBlueprint* Object, const TSubclassOf<UObject>& NewGeneratedClass)
	{
		Object->GeneratedClass = NewGeneratedClass;
	}
};

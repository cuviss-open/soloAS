// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "CollisionProfileName_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FCollisionProfileName"))
class ANGELSCRIPTMANUALBINDCORE_API UCollisionProfileName_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable)
	static void SetName(FCollisionProfileName& CollisionProfileName, const FName InName)
	{
		CollisionProfileName.Name = InName;
	}
};

UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UFCollisionProfileNameLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable)
	static FCollisionProfileName Make(const FName InName)
	{
		return FCollisionProfileName(InName);
	}
};

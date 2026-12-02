// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Actor_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "AActor"))
class ANGELSCRIPTMANUALBINDCORE_API UActor_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	// Origin also wrapped GetActorTransform; dropped here: the Runtime already
	// binds AActor::GetActorTransform (asALREADY_REGISTERED on co-registration).
	UFUNCTION(ScriptCallable)
	static void SetbCanEverTick(AActor* Actor, const bool bCanEverTick)
	{
		Actor->PrimaryActorTick.bCanEverTick = bCanEverTick;
	}
};

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Components/GameFrameworkComponentManager.h"
#include "ModularGameInstance_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UGameInstance"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UModularGameInstance_MixinLibrary : public UObject
{
    GENERATED_BODY()
public:
    UFUNCTION(ScriptCallable)
    static UGameFrameworkComponentManager* GetGameFrameworkComponentManager(const UGameInstance* Object)
    {
        return UGameInstance::GetSubsystem<UGameFrameworkComponentManager>(Object);
    }
};

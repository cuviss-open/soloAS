// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// Scope: B6b UGameFrameworkComponent owner accessors (inventory 5.1..5.5),
// carried over verbatim. The commented-out GetWorldTimerManager corpse stays
// behind in the origin per the ledger convention, so the TimerManager include
// that only served it is not carried over.
#pragma once

#include "CoreMinimal.h"
#include "Components/GameFrameworkComponent.h"
#include "Engine/GameInstance.h"

#include "GameFrameworkComponent_MixinLibrary.generated.h"

class UObject;
class UGameInstance;

UCLASS(Meta = (ScriptMixin = "UGameFrameworkComponent"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackGameFrameworkComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Gets the game instance this component is a part of, this will return null if not called during normal gameplay */
	UFUNCTION(BlueprintCallable, category = GameFrameworkComponent)
	static UGameInstance* GetGameInstance(const UGameFrameworkComponent* Object)
	{
		return Object->GetGameInstance<UGameInstance>();
	}

	/** Gets the game instance this component is a part of, this will return null if not called during normal gameplay */
	UFUNCTION(BlueprintCallable, Meta = (DeterminesOutputType = "TypedClass"), category = GameFrameworkComponent)
	static UGameInstance* GetGameInstanceTyped(const UGameFrameworkComponent* Object, TSubclassOf<UGameInstance> TypedClass)
	{
		return Object->GetGameInstance<UGameInstance>();
	}

	UFUNCTION(BlueprintCallable, category = GameFrameworkComponent)
	static UGameInstance* GetGameInstanceChecked(const UGameFrameworkComponent* Object)
	{
		return Object->GetGameInstanceChecked<UGameInstance>();
	}

	UFUNCTION(BlueprintCallable, Meta = (DeterminesOutputType = "TypedClass"), category = GameFrameworkComponent)
	static UGameInstance* GetGameInstanceTypedChecked(const UGameFrameworkComponent* Object, TSubclassOf<UGameInstance> TypedClass)
	{
		return Object->GetGameInstanceChecked<UGameInstance>();
	}

	/** Returns true if the owner's role is ROLE_Authority */
	UFUNCTION(BlueprintCallable, category = GameFrameworkComponent)
	static bool HasAuthority(const UGameFrameworkComponent* Object)
	{
		return Object->HasAuthority();
	};
};

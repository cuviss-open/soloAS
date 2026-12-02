// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// Scope: B6b UGameStateComponent owner accessors (inventory 6.1..6.6),
// carried over verbatim; the engine counterparts are template members in
// Components/GameStateComponent.h with no reflection coverage.
#pragma once

#include "CoreMinimal.h"

#include "Components/GameStateComponent.h"

#include "GameStateComponent_MixinLibrary.generated.h"


class UObject;
UCLASS(Meta = (ScriptMixin = "UGameStateComponent"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackGameStateComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Gets the game state that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, category = Mixins)
	static AGameStateBase* GetGameState(const UGameStateComponent* Object)
	{
		return Object->GetGameState<AGameStateBase>();
	};

	/** Gets the game state that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, category = Mixins, Meta = (DeterminesOutputType = "TypedClass"))
	static AGameStateBase* GetGameStateTyped(const UGameStateComponent* Object, TSubclassOf<AGameStateBase> TypedClass)
	{
		return Object->GetGameState<AGameStateBase>();
	};

	UFUNCTION(BlueprintCallable, category = Mixins)
	static AGameStateBase* GetGameStateChecked(const UGameStateComponent* Object)
	{
		return Object->GetGameStateChecked<AGameStateBase>();
	};

	UFUNCTION(BlueprintCallable, category = Mixins, Meta = (DeterminesOutputType = "TypedClass"))
	static AGameStateBase* GetGameStateTypedChecked(const UGameStateComponent* Object, TSubclassOf<AGameStateBase> TypedClass)
	{
		return Object->GetGameStateChecked<AGameStateBase>();
	};

	//////////////////////////////////////////////////////////////////////////////
	// GameState accessors, only valid if called during gameplay
	//////////////////////////////////////////////////////////////////////////////

	/** Gets the game mode that owns this component, this will always return null on the client */
	UFUNCTION(BlueprintCallable, category = Mixins)
	static AGameModeBase* GetGameMode(const UGameStateComponent* Object)
	{
		return Object->GetGameMode<AGameModeBase>();
	};

	/** Gets the game mode that owns this component, this will always return null on the client */
	UFUNCTION(BlueprintCallable, category = Mixins, Meta = (DeterminesOutputType = "TypedClass"))
	static AGameModeBase* GetGameModeTyped(const UGameStateComponent* Object, TSubclassOf<AGameModeBase> TypedClass)
	{
		return Object->GetGameMode<AGameModeBase>();
	};

};

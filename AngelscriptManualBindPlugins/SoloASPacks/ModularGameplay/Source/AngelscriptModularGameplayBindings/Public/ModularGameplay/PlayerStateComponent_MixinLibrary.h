// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// Scope: B6b UPlayerStateComponent owner accessors (inventory 8.1..8.6),
// carried over verbatim; the engine counterparts are template members in
// Components/PlayerStateComponent.h with no reflection coverage.
#pragma once

#include "CoreMinimal.h"

#include "Components/PlayerStateComponent.h"
#include "GameFramework/Pawn.h"

#include "PlayerStateComponent_MixinLibrary.generated.h"

class UObject;
UCLASS(Meta = (ScriptMixin = "UPlayerStateComponent"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackPlayerStateComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Gets the player state that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APlayerState* GetPlayerState(const UPlayerStateComponent* Object)
	{
		return Object->GetPlayerState<APlayerState>();
	};

	/** Gets the player state that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static APlayerState* GetPlayerStateTyped(const UPlayerStateComponent* Object, TSubclassOf<APlayerState> TypedClass)
	{
		return Object->GetPlayerState<APlayerState>();
	};

	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APlayerState* GetPlayerStateChecked(const UPlayerStateComponent* Object)
	{
		return Object->GetPlayerStateChecked<APlayerState>();
	};

	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static APlayerState* GetPlayerStateTypedChecked(const UPlayerStateComponent* Object, TSubclassOf<APlayerState> TypedClass)
	{
		return Object->GetPlayerStateChecked<APlayerState>();
	};

	//////////////////////////////////////////////////////////////////////////////
	// PlayerState accessors, only valid if called during gameplay
	//////////////////////////////////////////////////////////////////////////////

	/** Gets the pawn from the APlayerState that owns the component, this will return null if the pawn does not exist or is still replicating */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APawn* GetPawn(const UPlayerStateComponent* Object)
	{
		return Object->GetPawn<APawn>();
	};

	/** Gets the pawn from the APlayerState that owns the component, this will return null if the pawn does not exist or is still replicating */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static APawn* GetPawnTyped(const UPlayerStateComponent* Object, TSubclassOf<APawn> TypedClass)
	{
		return Object->GetPawn<APawn>();
	};
};

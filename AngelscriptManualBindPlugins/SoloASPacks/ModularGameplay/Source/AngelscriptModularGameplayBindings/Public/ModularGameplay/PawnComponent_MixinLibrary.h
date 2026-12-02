// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// Scope: B6b UPawnComponent owner accessors (inventory 7.1..7.8),
// carried over verbatim; the engine counterparts are template members in
// Components/PawnComponent.h with no reflection coverage.
#pragma once

#include "CoreMinimal.h"

#include "Components/PlayerStateComponent.h"
#include "Components/PawnComponent.h"
#include "GameFramework/Controller.h"

#include "PawnComponent_MixinLibrary.generated.h"

class UObject;
UCLASS(Meta = (ScriptMixin = "UPawnComponent"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackPawnComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Gets the pawn that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APawn* GetPawn(const UPawnComponent* Object)
	{
		return Object->GetPawn<APawn>();
	};

	/** Gets the pawn that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static APawn* GetPawnTyped(const UPawnComponent* Object, TSubclassOf<APawn> TypedClass)
	{
		return Object->GetPawn<APawn>();
	};

	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APawn* GetPawnChecked(const UPawnComponent* Object)
	{
		return Object->GetPawnChecked<APawn>();
	};

	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static APawn* GetPawnTypedChecked(const UPawnComponent* Object, TSubclassOf<APawn> TypedClass)
	{
		return Object->GetPawnChecked<APawn>();
	};

	//////////////////////////////////////////////////////////////////////////////
	// Pawn accessors, only valid if called during gameplay
	//////////////////////////////////////////////////////////////////////////////

	/** Gets the player state that owns the component, this can return null on clients for player pawns that are still being replicated */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APlayerState* GetPlayerState(const UPawnComponent* Object)
	{
		return Object->GetPlayerState<APlayerState>();
	};

	/** Gets the player state that owns the component, this can return null on clients for player pawns that are still being replicated */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static APlayerState* GetPlayerStateTyped(const UPawnComponent* Object, TSubclassOf<APlayerState> TypedClass)
	{
		return Object->GetPlayerState<APlayerState>();
	};

	/** Gets the controller that owns the component, this will usually be null on clients */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static AController* GetController(const UPawnComponent* Object)
	{
		return Object->GetController<AController>();
	};

	/** Gets the controller that owns the component, this will usually be null on clients */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "TypedClass"))
	static AController* GetControllerTyped(const UPawnComponent* Object, TSubclassOf<AController> TypedClass)
	{
		return Object->GetController<AController>();
	};
};

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// Scope: B6b UControllerComponent owner accessors (inventory 3.1..3.13),
// carried over verbatim; the engine counterparts are template members or
// non-reflection methods in Components/ControllerComponent.h, so the
// reflection auto-binder has no coverage of this face.
#pragma once

#include "CoreMinimal.h"
#include "Components/ControllerComponent.h"
#include "Components/PlayerStateComponent.h"
#include "Engine/Player.h"
#include "GameFramework/Pawn.h"

#include "ControllerComponent_MixinLibrary.generated.h"

class UObject;
UCLASS(Meta = (ScriptMixin = "UControllerComponent"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackControllerComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Gets the controller that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static AController* GetController(const UControllerComponent* Object)
	{
		return Object->GetController<AController>();
	};

	/** Gets the controller that owns the component, this will always be valid during gameplay but can return null in the editor */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "ControllerType"))
	static AController* GetControllerTyped(const UControllerComponent* Object, TSubclassOf<AController> ControllerType)
	{
		return Object->GetController<AController>();
	};


	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static AController* GetControllerChecked(const UControllerComponent* Object)
	{
		return Object->GetControllerChecked<AController>();
	};

	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "ControllerType"))
	static AController* GetControllerTypedChecked(const UControllerComponent* Object, TSubclassOf<AController> ControllerType)
	{
		return Object->GetControllerChecked<AController>();
	};

	//////////////////////////////////////////////////////////////////////////////
	// Controller accessors
	// Usable for any type of AController owner, only valid if called during gameplay
	//////////////////////////////////////////////////////////////////////////////

	/** Returns the pawn that is currently possessed by the owning controller, will often return null */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APawn* GetPawn(const UControllerComponent* Object)
	{
		return Object->GetPawn<APawn>();
	}

	/** Returns the pawn that is currently possessed by the owning controller, will often return null */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "PawnType"))
	static APawn* GetPawnTyped(const UControllerComponent* Object, TSubclassOf<APawn> PawnType)
	{
		return Object->GetPawn<APawn>();
	}

	/** Returns the actor that is serving as the current view target for the owning controller */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APawn* GetViewTarget(const UControllerComponent* Object)
	{
		return Object->GetViewTarget<APawn>();
	}

	/** If this controller is possessing a pawn return the pawn, if not return the view target */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APawn* GetPawnOrViewTarget(const UControllerComponent* Object)
	{
		return Object->GetPawnOrViewTarget<APawn>();
	}

	/** Returns the player state attached to this controller if there is one */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static APlayerState* GetPlayerState(const UControllerComponent* Object)
	{
		return Object->GetPlayerState<APlayerState>();
	}

	/** Returns the player state attached to this controller if there is one */
	UFUNCTION(BlueprintCallable, Category = "Mixins", Meta = (DeterminesOutputType = "PlayerStateType"))
	static APlayerState* GetPlayerStateTyped(const UControllerComponent* Object, TSubclassOf<APlayerState> PlayerStateType)
	{
		return Object->GetPlayerState<APlayerState>();
	}

	/** Returns true if the owning controller is considered to be local */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static bool IsLocalController(const UControllerComponent* Object)
	{
		return Object->IsLocalController();
	}

	/** Returns the point of view for either a player or controlled pawn */
	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static void GetPlayerViewPoint(const UControllerComponent* Object, FVector& Location, FRotator& Rotation)
	{
		return Object->GetPlayerViewPoint(Location, Rotation);
	};

	//////////////////////////////////////////////////////////////////////////////
	// PlayerController accessors
	// Only returns correct values for APlayerController owners
	//////////////////////////////////////////////////////////////////////////////

	UFUNCTION(BlueprintCallable, Category = "Mixins")
	static UPlayer* GetPlayer(const UControllerComponent* Object)
	{
		return Object->GetPlayer<UPlayer>();
	};
};

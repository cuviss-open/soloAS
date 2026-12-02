// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
// Scope: B6c manager face (inventory 4.0..4.5): the shared-pointer request
// handle wrapper, AddExtensionHandler, AddComponentRequest,
// SendGameFrameworkComponentExtensionEvent, and the Clear mixin.
// Deviations from the origin kept in this file:
//  - C++ default arguments are removed (batch rule); the origin AS-visible
//    default for bOnlyInGameWorlds is preserved through CPP_Default_ metadata.
//  - The origin class-internal native delegate mirror
//    FExtensionHandlerDelegateInternal is dropped; the engine public typedef
//    UGameFrameworkComponentManager::FExtensionHandlerDelegate (identical
//    two-parameter signature) is used directly inside AddExtensionHandler.
//  - The origin dynamic delegate FASPackExtensionHandlerDelegate_Dynamic is
//    kept as the script-visible parameter form of AddExtensionHandler and is
//    bridged to the native engine delegate inside the function body (same
//    shape as the B5e tag-event entries); no mirror variant is added.
//  - The unused TimerManager.h include of the origin file is dropped.
#pragma once

#include "CoreMinimal.h"
#include "Components/GameFrameworkComponentManager.h"

#include "GameFrameworkComponentManager_MixinLibrary.generated.h"

USTRUCT(BlueprintType)
struct FASPackComponentRequestHandle_SharedPtr_Wrapper
{
	GENERATED_BODY()

	FASPackComponentRequestHandle_SharedPtr_Wrapper()
		: ComponentRequests(nullptr){}

	FASPackComponentRequestHandle_SharedPtr_Wrapper(TSharedPtr<FComponentRequestHandle> InHandle)
	: ComponentRequests(InHandle){}

	TSharedPtr<FComponentRequestHandle> ComponentRequests;

	void Clear()
	{
		ComponentRequests = nullptr;
	}
};

DECLARE_DYNAMIC_DELEGATE_TwoParams(FASPackExtensionHandlerDelegate_Dynamic, AActor*, Actor,  FName, Name);

class UObject;
class UGameInstance;

UCLASS(Meta = (ScriptMixin = "UGameFrameworkComponentManager"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackGameFrameworkComponentManager_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/** Adds an extension handler to run on actors of the given class. Returns a handle that will keep the handler "alive" until it is destructed, at which point the delegate is removed */
	UFUNCTION(ScriptCallable)
	static FASPackComponentRequestHandle_SharedPtr_Wrapper AddExtensionHandler(UGameFrameworkComponentManager* Manager, const TSoftClassPtr<AActor>& ReceiverClass, FASPackExtensionHandlerDelegate_Dynamic ExtensionHandler)
	{
		return Manager->AddExtensionHandler(ReceiverClass, UGameFrameworkComponentManager::FExtensionHandlerDelegate::CreateWeakLambda(ExtensionHandler.GetUObject(), [ExtensionHandler](AActor* Actor,  FName  Name)
		{
			ExtensionHandler.ExecuteIfBound(Actor, Name);
		})
		);
	};

	/**
	* Adds a request to instantiate components on actors of the given classes.
	*
	* @param ReceiverClass		The class on which we should add the component onto
	* @param ComponentClass		The component class to add on the new instance
	* @param AdditionFlags (optional)	Set of flags to considered at component creation,  default = EGameFrameworkAddComponentFlags::None
	*
	* @return Returns a handle that will keep the request "alive" until it is destructed, at which point the request is removed. Will return null if there is already an active request with same Receiver & Component classes.
	*/
	UFUNCTION(ScriptCallable)
	static FASPackComponentRequestHandle_SharedPtr_Wrapper AddComponentRequest(UGameFrameworkComponentManager* Manager, const TSoftClassPtr<AActor>& ReceiverClass, TSubclassOf<UActorComponent> ComponentClass, const EGameFrameworkAddComponentFlags AdditionFlags)
	{
		return Manager->AddComponentRequest(ReceiverClass, ComponentClass, AdditionFlags);
	};

	/** Sends an arbitrary extension event that can be listened for by other systems */
	UFUNCTION(ScriptCallable, meta = (CPP_Default_bOnlyInGameWorlds = "true"))
	static void SendGameFrameworkComponentExtensionEvent(UGameFrameworkComponentManager* Manager,AActor* Receiver, const FName& EventName, bool bOnlyInGameWorlds)
	{
		Manager->SendGameFrameworkComponentExtensionEvent(Receiver, EventName, bOnlyInGameWorlds);
	};
};

UCLASS(Meta = (ScriptMixin = "FASPackComponentRequestHandle_SharedPtr_Wrapper"))
class ANGELSCRIPTMODULARGAMEPLAYBINDINGS_API UASPackComponentRequestHandle_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable)
	static void BP_Clear(FASPackComponentRequestHandle_SharedPtr_Wrapper& ThisStruct)
	{
		ThisStruct.Clear();
	}
};

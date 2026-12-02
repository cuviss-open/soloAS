// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CS.AngelscriptAutoBind.Generated
// ASAB_GENERATED_OWNER=IGameplayTagAssetInterface
// ASAB_GENERATED_VERSION=stable-uht-bootstrap-v1
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "UGameplayTagAssetInterface_Bridge.generated.h"

/** UHT-visible interposer for the fixed C++-only GameplayTags interface method. */
UCLASS(Abstract, Blueprintable)
class ANGELSCRIPTMANUALBINDCORE_API UGameplayTagAssetInterface_Bridge
	: public UObject, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	/** Canonical native interface slot: void(FGameplayTagContainer&) const. */
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
};

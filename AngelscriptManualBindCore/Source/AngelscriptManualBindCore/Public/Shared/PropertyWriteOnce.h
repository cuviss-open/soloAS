// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Shared B8e/B8f property-write compatibility helper.
// origin flipped per-construction; hoisted to one-shot, identical first-CDO-construction semantics.
// The flag relaxation is a global side
// effect on the reflected base property and therefore affects all users of
// that property, including users outside these interposer classes.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectKey.h"
#include "UObject/UnrealType.h"

inline void MakePropertyWritableOnce(UClass* OwnerScope, FName PropertyName)
{
	using FPropertyWriteKey = TPair<FObjectKey, FName>;
	static TSet<FPropertyWriteKey> WrittenProperties;

	if (OwnerScope == nullptr)
	{
		return;
	}

	const FPropertyWriteKey Key(FObjectKey(OwnerScope), PropertyName);
	if (WrittenProperties.Contains(Key))
	{
		return;
	}

	if (FProperty* ThisProperty = FindFProperty<FProperty>(OwnerScope, PropertyName))
	{
		WrittenProperties.Add(Key);

		// CPF_BlueprintReadWrite  // cannot be used with BlueprintReadOnly
		ThisProperty->SetPropertyFlags(CPF_BlueprintVisible);
		ThisProperty->ClearPropertyFlags(CPF_BlueprintReadOnly);
	}
}

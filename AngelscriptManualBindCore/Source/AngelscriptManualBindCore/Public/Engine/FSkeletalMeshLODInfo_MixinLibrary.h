// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "Engine/SkinnedAssetCommon.h"

#include "FSkeletalMeshLODInfo_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FSkeletalMeshLODInfo"))
class ANGELSCRIPTMANUALBINDCORE_API USkeletalMeshLODInfo_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	// Script accessors are generated from the native field, preserving its declaration.
	/** Keeps this LODs data on the CPU so it can be used for things such as sampling in FX. */
	static void SetbAllowCPUAccess(FSkeletalMeshLODInfo& ThisStruct, const bool Value)
	{
		ThisStruct.bAllowCPUAccess = Value;
	}

	static bool GetbAllowCPUAccess(const FSkeletalMeshLODInfo& ThisStruct)
	{
		return ThisStruct.bAllowCPUAccess;
	}
};

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Origin declared this as UFUNCTION(BlueprintCallable); normalized to ScriptCallable so the
// ScriptMixin is actually exposed to Angelscript (AS-visible name unchanged).
// Origin included Components/MeshComponent.h only; this header needs the full
// USkeletalMeshComponent declaration for GetMorphTargetCurves.
#pragma once

#include "CoreMinimal.h"
#include "Components/SkeletalMeshComponent.h"

#include "SkeletalMeshComponent_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "USkeletalMeshComponent"))
class ANGELSCRIPTMANUALBINDCORE_API USkeletalMeshComponent_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(ScriptCallable, Category = "Material")
	static bool HasMorphTarget(const USkeletalMeshComponent* Target, FName MorphTargetName)
	{
		const float* CurveValPtr = Target->GetMorphTargetCurves().Find(MorphTargetName);

		return CurveValPtr != nullptr;
	}
};

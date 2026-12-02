// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Provides the PCG target-actor adapter. The consuming project must enable PCG.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PCGContext.h"
#include "Data/PCGSpatialData.h"

#include "SoloPCGLibrary.generated.h"

UCLASS()
class ANGELSCRIPTPCGBINDINGS_API USoloPCGLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Forward onto FPCGContext::GetTargetActor (PCGContext.h, a non-UFUNCTION
	// engine method, so no stock AS binding covers it).
	UFUNCTION(ScriptCallable)
	static AActor* GetTargetActor(UPARAM(ref) FPCGContext& Context, UPCGSpatialData* InSpatialData);
};

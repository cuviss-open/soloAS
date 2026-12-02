// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "BlueprintCompilerExtension.h"
#include "ManualBindNativeStructCompilerExtension.generated.h"

struct FBPVariableDescription;

UCLASS()
class UManualBindNativeStructCompilerExtension : public UBlueprintCompilerExtension
{
    GENERATED_BODY()
public:
    static bool RequiresTransientFlag(const FBPVariableDescription& Variable);
protected:
    void ProcessBlueprintCompiled(const FKismetCompilerContext& Context, const FBlueprintCompiledData& Data) override;
};

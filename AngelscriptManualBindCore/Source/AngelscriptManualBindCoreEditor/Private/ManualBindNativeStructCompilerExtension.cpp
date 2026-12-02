// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "ManualBindNativeStructCompilerExtension.h"
#include "Shared/Templates/AngelscriptNativeStruct.h"
#include "Engine/Blueprint.h"
#include "Kismet2/CompilerResultsLog.h"

bool UManualBindNativeStructCompilerExtension::RequiresTransientFlag(const FBPVariableDescription& Variable)
{
    return (Variable.PropertyFlags & CPF_Transient) == 0
        && (AngelscriptAutoBind::Foundation::NativeStructRequiresTransient(
                Cast<UScriptStruct>(Variable.VarType.PinSubCategoryObject.Get()))
            || AngelscriptAutoBind::Foundation::NativeStructRequiresTransient(
                Cast<UScriptStruct>(Variable.VarType.PinValueType.TerminalSubCategoryObject.Get())));
}

void UManualBindNativeStructCompilerExtension::ProcessBlueprintCompiled(
    const FKismetCompilerContext& Context, const FBlueprintCompiledData&)
{
    for (const FBPVariableDescription& Variable : Context.Blueprint->NewVariables)
        if (RequiresTransientFlag(Variable))
            Context.MessageLog.Error(*FString::Printf(
                TEXT("Opaque native variable '%s' requires the explicit Transient flag because its value cannot be persisted."),
                *Variable.VarName.ToString()));
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// GetVariable* mixin family on UNiagaraComponent. Every entry returns a
// TOptional that is empty when the component is null, has no asset, or does
// not carry the named variable; signatures match the origin, whose shipped
// UHT output proves this toolchain accepts TOptional UFUNCTION returns.
// Batch rule: the origin C++ default argument `= false` on
// bGetDefaultValueOnly is removed from all 16 declarations; the AS-visible
// default is preserved through CPP_Default_bGetDefaultValueOnly metadata.
// keep-with-fix (cpp only, AS surface unchanged): the origin bodies queried
// the parameter store with LWC/pointer types whose sizes this engine rejects
// (NiagaraParameterStore.h:417); the cpp queries the float-precision store
// types and converts. See the cpp header comment for the per-variant table.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Niagara_MixinLibrary.generated.h"

class UTextureRenderTarget;
class UNiagaraComponent;
/**
 * 
 */
UCLASS(Meta = (ScriptMixin = "UNiagaraComponent"))
class ANGELSCRIPTNIAGARABINDINGS_API UNiagara_MixinLibrary : public UObject
{
	GENERATED_BODY()
public:
	// Relate to SetVariableFloat
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<float> GetVariableFloat(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableInt
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<int> GetVariableInt(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableBool
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<bool> GetVariableBool(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableLinearColor
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FLinearColor> GetVariableLinearColor(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableVec2
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FVector2D> GetVariableVec2(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);
	
	// Relate to SetVariableVec3
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FVector> GetVariableVec3(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);
	
	// Relate to SetVariableVec4
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FVector4> GetVariableVec4(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariablePosition
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FVector> GetVariablePosition(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableQuat
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FQuat> GetVariableQuat(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableMatrix
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<FMatrix> GetVariableMatrix(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);
	
	// Relate to SetVariableMaterial
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<UMaterialInterface*> GetVariableMaterial(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);
	
	// Relate to SetVariableTexture
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<UTexture*> GetVariableTexture(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableTextureRenderTarget
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<UTextureRenderTarget*> GetVariableTextureRenderTarget(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableStaticMesh
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<UStaticMesh*> GetVariableStaticMesh(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);
	
	// Relate to SetVariableObject
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<UObject*> GetVariableObject(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);

	// Relate to SetVariableActor
	UFUNCTION(BlueprintCallable, Category="Niagara|Parameters", meta = (CPP_Default_bGetDefaultValueOnly = "false"))
	static TOptional<AActor*> GetVariableActor(const UNiagaraComponent* NiagaraComp, const FName VarName, const bool bGetDefaultValueOnly);
};

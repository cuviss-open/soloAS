// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
//
// keep-with-fix (origin defect on this engine, gate run r66 evidence):
// FNiagaraParameterStore::GetParameterOptionalValue<T> opens with
// check(Parameter.GetSizeInBytes() == sizeof(T)) (NiagaraParameterStore.h:417),
// and the Niagara store types are all float-precision while the origin queried
// the double-precision LWC types. On this engine the origin bodies check-fail
// for every variant except Float/Int/LinearColor:
//  - Bool:    GetBoolDef()  is FNiagaraBool (4)  vs sizeof(bool)      1
//  - Vec2:    GetVec2Def()  is FVector2f (8)     vs sizeof(FVector2D) 16
//  - Vec3:    GetVec3Def()  is FVector3f (12)    vs sizeof(FVector)   24
//  - Vec4:    GetVec4Def()  is FVector4f (16)    vs sizeof(FVector4)  32
//  - Position: GetPositionDef() is FNiagaraPosition (12) vs sizeof(FVector) 24
//  - Quat:    GetQuatDef()  is FQuat4f (16)      vs sizeof(FQuat)     32
//  - Matrix:  GetMatrix4Def() is FMatrix44f (64) vs sizeof(FMatrix)  128
//  - Material/Texture/TextureRenderTarget/StaticMesh/Object (and Actor through
//    Object): class typedefs report size 0 (NiagaraTypes.h GetSize TODO), so
//    the same check fails; the engine reads object parameters through the
//    separate UObjects array via FNiagaraParameterStore::GetUObject.
// The AS-visible signatures (TOptional of the LWC/public types) are preserved
// verbatim; only the internal store query type changed, converting through the
// public type constructor. This mirrors the engine's own FNiagaraTypeDefinition::Get
// mapping table (NiagaraTypes.h:1211-1227).

#include "Niagara_MixinLibrary.h"

#include "NiagaraComponent.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraTypes.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Texture.h"
#include "Engine/TextureRenderTarget.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"

// Store-query variant: the store holds StoreType; the public answer converts
// through PublicType(StoreValue). Identity conversions (Float/Int/LinearColor)
// keep the origin shape for the variants that were already correct.
#define GET_NIAGARA_TYPED_VARIABLE(PublicType, StoreType, FuncSuffix, FuncGetTypeDef) \
TOptional<PublicType> UNiagara_MixinLibrary::GetVariable##FuncSuffix(const UNiagaraComponent* NiagaraComp, \
    const FName VarName, const bool bGetDefaultValueOnly) \
{ \
    if (!NiagaraComp) \
        return {}; \
\
    const FNiagaraVariable Var(FNiagaraTypeDefinition::FuncGetTypeDef(), VarName); \
\
    auto GetDefaultValue = [&]() -> TOptional<PublicType> { \
        if (UNiagaraSystem* System = NiagaraComp->GetAsset()) \
        { \
            if (auto Value = System->GetExposedParameters().GetParameterOptionalValue<StoreType>(Var)) \
                return PublicType(*Value); \
        } \
        return {}; \
    }; \
\
    if (bGetDefaultValueOnly) \
        return GetDefaultValue(); \
\
    if (auto OverrideValue = NiagaraComp->GetOverrideParameters().GetParameterOptionalValue<StoreType>(Var)) \
        return PublicType(*OverrideValue); \
\
    return GetDefaultValue(); \
}

// Object variant: object parameters live in the store's separate UObjects
// array, so the read goes through GetUObject plus a typed cast, preserving the
// origin's override-first-then-default order.
#define GET_NIAGARA_UOBJECT_VARIABLE(Type, FuncSuffix, FuncGetTypeDef) \
TOptional<Type*> UNiagara_MixinLibrary::GetVariable##FuncSuffix(const UNiagaraComponent* NiagaraComp, \
    const FName VarName, const bool bGetDefaultValueOnly) \
{ \
    if (!NiagaraComp) \
        return {}; \
\
    const FNiagaraVariable Var(FNiagaraTypeDefinition::FuncGetTypeDef(), VarName); \
\
    auto GetDefaultValue = [&]() -> TOptional<Type*> { \
        if (UNiagaraSystem* System = NiagaraComp->GetAsset()) \
        { \
            if (Type* Typed = Cast<Type>(System->GetExposedParameters().GetUObject(Var))) \
                return Typed; \
        } \
        return {}; \
    }; \
\
    if (bGetDefaultValueOnly) \
        return GetDefaultValue(); \
\
    if (Type* Typed = Cast<Type>(NiagaraComp->GetOverrideParameters().GetUObject(Var))) \
        return Typed; \
\
    return GetDefaultValue(); \
}

GET_NIAGARA_TYPED_VARIABLE(float, float, Float, GetFloatDef)

GET_NIAGARA_TYPED_VARIABLE(int, int32, Int, GetIntDef)

GET_NIAGARA_TYPED_VARIABLE(bool, FNiagaraBool, Bool, GetBoolDef)

GET_NIAGARA_TYPED_VARIABLE(FLinearColor, FLinearColor, LinearColor, GetColorDef)

GET_NIAGARA_TYPED_VARIABLE(FVector2D, FVector2f, Vec2, GetVec2Def)

GET_NIAGARA_TYPED_VARIABLE(FVector, FVector3f, Vec3, GetVec3Def)

GET_NIAGARA_TYPED_VARIABLE(FVector4, FVector4f, Vec4, GetVec4Def)

GET_NIAGARA_TYPED_VARIABLE(FVector, FNiagaraPosition, Position, GetPositionDef)

GET_NIAGARA_TYPED_VARIABLE(FQuat, FQuat4f, Quat, GetQuatDef)

GET_NIAGARA_TYPED_VARIABLE(FMatrix, FMatrix44f, Matrix, GetMatrix4Def)

GET_NIAGARA_UOBJECT_VARIABLE(UMaterialInterface, Material, GetUMaterialDef)

GET_NIAGARA_UOBJECT_VARIABLE(UTexture, Texture, GetUTextureDef)

GET_NIAGARA_UOBJECT_VARIABLE(UTextureRenderTarget, TextureRenderTarget, GetUTextureRenderTargetDef)

GET_NIAGARA_UOBJECT_VARIABLE(UStaticMesh, StaticMesh, GetUStaticMeshDef)

GET_NIAGARA_UOBJECT_VARIABLE(UObject, Object, GetUObjectDef)

TOptional<AActor*> UNiagara_MixinLibrary::GetVariableActor(const UNiagaraComponent* NiagaraComp,
    FName const VarName, const bool bGetDefaultValueOnly)
{
    auto Actor =  Cast<AActor>(GetVariableObject(NiagaraComp, VarName, bGetDefaultValueOnly).Get(nullptr));
    if (!Actor) return {};
    return Actor;
}

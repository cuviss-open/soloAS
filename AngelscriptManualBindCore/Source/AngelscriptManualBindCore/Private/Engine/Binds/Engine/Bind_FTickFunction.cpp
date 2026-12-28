// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The origin's legacy registration macro macro (Bind_Helper.h, not
// migrated) is inlined here: legacy registration macro becomes the
// ForceAngelscriptBind metadata set at Early - 1 (the auto-binding Runtime
// keys engine UScriptStruct registration on that metadata, see
// Bind_UStruct.cpp ShouldBindEngineType), and the six bit-field accessors
// attach to the reflected class at Late + 1.
//
// All ten bound types were verified to exist in UE-AS fork UE 5.7 with public
// bCanEverTick/bHighPriority/bRunOnAnyThread bit-fields:
//   Engine/EngineBaseTypes.h: FTickFunction, FActorTickFunction,
//     FActorComponentTickFunction
//   Engine/World.h:           FStartPhysicsTickFunction, FEndPhysicsTickFunction
//   GameFramework/CharacterMovementComponent.h:
//     FCharacterMovementComponentPrePhysicsTickFunction,
//     FCharacterMovementComponentPostPhysicsTickFunction
//   Particles/ParticleSystemManager.h: FParticleSystemWorldManagerTickFunction
//   Components/SkeletalMeshComponent.h: FSkeletalMeshComponentClothTickFunction,
//     FSkeletalMeshComponentEndPhysicsTickFunction
// The types the origin left commented out stay commented out.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
// SOLOAS-COMPAT-BEGIN(<5.9) UE 5.9 moves Cascade ParticleSystemManager out of Engine [test: Editor build] [id: CS.Compatibility.ManualBindCore.Bind_FTickFunction.ParticleSystemManager]
#if ENGINE_MAJOR_VERSION < 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 9)
#include "Particles/ParticleSystemManager.h"
#endif
// SOLOAS-COMPAT-END
#include "Components/SkeletalMeshComponent.h"

template<typename T>
static void Bind_FTickFunction_Common(FAngelscriptBinds& ThisBind)
{
	// Bit-fields which we can't directly bind as properties
	ThisBind.Method("void SetbCanEverTick(const bool bValue)", [](T& Address, const bool bInValue)
	{
		Address.bCanEverTick = bInValue;
	});
	ThisBind.Method("bool GetbCanEverTick() const", [](const T& Address)
	{
		return Address.bCanEverTick != 0;
	});

	ThisBind.Method("void SetbHighPriority(const bool bValue)", [](T& Address, const bool bInValue)
	{
		Address.bHighPriority = bInValue;
	});
	ThisBind.Method("bool GetbHighPriority() const", [](const T& Address)
	{
		return Address.bHighPriority != 0;
	});

	ThisBind.Method("void SetbRunOnAnyThread(const bool bValue)", [](T& Address, const bool bInValue)
	{
		Address.bRunOnAnyThread = bInValue;
	});
	ThisBind.Method("bool GetbRunOnAnyThread() const", [](const T& Address)
	{
		return Address.bRunOnAnyThread != 0;
	});
}

// keep-as-is semantics of the origin legacy registration macro(FTickFunction, T):
// force-bind metadata at Early - 1, bit-field accessors on the reflected class
// at Late + 1. The metadata half needs WITH_METADATA for UScriptStruct::SetMetaData.
#if WITH_METADATA
#define MANUAL_BIND_TICK_FUNCTION(TypeToBind) \
	AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_##TypeToBind(static_cast<int32>(FAngelscriptBinds::EOrder::Early) - 1, [] \
	{ \
		if (UScriptStruct* Struct = TypeToBind::StaticStruct()) \
		{ \
			Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT("")); \
		} \
	}); \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, [] \
	{ \
		FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(#TypeToBind); \
		Bind_FTickFunction_Common<TypeToBind>(ThisBind); \
	});
#else
#define MANUAL_BIND_TICK_FUNCTION(TypeToBind) \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, [] \
	{ \
		FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(#TypeToBind); \
		Bind_FTickFunction_Common<TypeToBind>(ThisBind); \
	});
#endif

MANUAL_BIND_TICK_FUNCTION(FTickFunction)
MANUAL_BIND_TICK_FUNCTION(FActorTickFunction)
MANUAL_BIND_TICK_FUNCTION(FActorComponentTickFunction)

MANUAL_BIND_TICK_FUNCTION(FCharacterMovementComponentPostPhysicsTickFunction)
MANUAL_BIND_TICK_FUNCTION(FCharacterMovementComponentPrePhysicsTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FConstraintTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FDeformableEndTickFunction)
MANUAL_BIND_TICK_FUNCTION(FEndPhysicsTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FMassProcessingPhase)
// MANUAL_BIND_TICK_FUNCTION(FMoverDynamicBasedMovementTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FNiagaraWorldManagerTickFunction)
// SOLOAS-COMPAT-BEGIN(<5.9) UE 5.9 moves Cascade ParticleSystemManager out of Engine [test: Editor build] [id: CS.Compatibility.ManualBindCore.Bind_FTickFunction.ParticleSystemManager]
#if ENGINE_MAJOR_VERSION < 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 9)
MANUAL_BIND_TICK_FUNCTION(FParticleSystemWorldManagerTickFunction)
#endif
// SOLOAS-COMPAT-END
// MANUAL_BIND_TICK_FUNCTION(FScheduleBeginTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FScheduleEndTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FScheduleTickFunction)
MANUAL_BIND_TICK_FUNCTION(FSkeletalMeshComponentClothTickFunction)
MANUAL_BIND_TICK_FUNCTION(FSkeletalMeshComponentEndPhysicsTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FSkinWeightProfileManagerTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FSourceFilteringTickFunction)
MANUAL_BIND_TICK_FUNCTION(FStartPhysicsTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FTestTickFunction)
// MANUAL_BIND_TICK_FUNCTION(FTickAnimationSharingFunction)

#undef MANUAL_BIND_TICK_FUNCTION

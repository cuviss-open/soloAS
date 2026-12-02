// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The origin force-bound three engine USTRUCTs and plain-bound four POD
// structs. Only the USTRUCT force-binds are migrated, inlined as
// ForceAngelscriptBind metadata at Early - 1 (Bind_Helper.h is not migrated;
// the Runtime auto-binding pass at Early + 1 honors the metadata, see
// Bind_UStruct.cpp ShouldBindEngineType). FAnimUpdateContext is required by
// origin scripts (anim-node update-function signatures in DeeAnim_Layer_Base.as
// and DeeAnimInstanceForLyra.as); FAnimNode_Base and FRootMotionMovementParams
// are kept for origin parity.
// The four plain structs (FGraphTraversalCounter, FBoneContainer,
// FMontageEvaluationState, FAnimationEvaluationContext) have no origin script
// usage and are excluded as dead registration weight; ledger 53 records this
// split.

#include "AngelscriptBinds.h"

#include "Animation/AnimExecutionContext.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimationAsset.h"

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FAnimUpdateContext((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	if (UScriptStruct* Struct = FAnimUpdateContext::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});

AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FAnimNode_Base((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	if (UScriptStruct* Struct = FAnimNode_Base::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});

AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FRootMotionMovementParams((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	if (UScriptStruct* Struct = FRootMotionMovementParams::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

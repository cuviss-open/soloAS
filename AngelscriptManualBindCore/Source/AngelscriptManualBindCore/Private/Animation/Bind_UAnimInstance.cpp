// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Animation/AnimInstance.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UAnimInstance_AnimationGetters(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UAnimInstance");
	Bind.Method("float32 GetInstanceCurrentStateElapsedTime(int32 MachineIndex)", [](UAnimInstance* Object, int32 MachineIndex)
	{
		return Object->GetInstanceCurrentStateElapsedTime(MachineIndex);
	});
	Bind.Method("bool WasAnimNotifyStateActiveInSourceState(int32 MachineIndex, int32 StateIndex, TSubclassOf<UAnimNotifyState> AnimNotifyStateType)",
		[](UAnimInstance* Object, int32 MachineIndex, int32 StateIndex, TSubclassOf<UAnimNotifyState> AnimNotifyStateType)
		{
			return Object->WasAnimNotifyStateActiveInSourceState(MachineIndex, StateIndex, AnimNotifyStateType);
		});
});

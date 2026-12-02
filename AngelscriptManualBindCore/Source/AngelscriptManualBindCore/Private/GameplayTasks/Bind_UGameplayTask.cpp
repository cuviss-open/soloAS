// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "GameplayTask.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UGameplayTask_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UGameplayTask");
	Bind.Method("void ExternalConfirm(bool bEndTask)", [](UGameplayTask* Task, bool bEndTask) { Task->ExternalConfirm(bEndTask); });
	Bind.Method("void ExternalCancel()", [](UGameplayTask* Task) { Task->ExternalCancel(); });
	Bind.Method("void MarkOwnerFinished()", [](UGameplayTask* Task) { Task->MarkOwnerFinished(); });
	Bind.Method("FString GetDebugString() const", [](const UGameplayTask* Task) { return Task->GetDebugString(); });
	Bind.Method("AActor GetOwnerActor() const", [](const UGameplayTask* Task) { return Task->GetOwnerActor(); });
	Bind.Method("AActor GetAvatarActor() const", [](const UGameplayTask* Task) { return Task->GetAvatarActor(); });
	Bind.Method("void TaskOwnerEnded()", [](UGameplayTask* Task) { Task->TaskOwnerEnded(); });
	Bind.Method("EGameplayTaskState GetState() const", [](const UGameplayTask* Task) { return Task->GetState(); });
	Bind.Method("bool IsActive() const", [](const UGameplayTask* Task) { return Task->IsActive(); });
	Bind.Method("bool IsPaused() const", [](const UGameplayTask* Task) { return Task->IsPaused(); });
	Bind.Method("bool IsFinished() const", [](const UGameplayTask* Task) { return Task->IsFinished(); });
	Bind.Method("UGameplayTask GetChildTask() const", [](const UGameplayTask* Task) { return Task->GetChildTask(); });
	Bind.Method("UGameplayTasksComponent GetGameplayTasksComponent() const", [](const UGameplayTask* Task) { return Task->GetGameplayTasksComponent(); });
	Bind.Method("bool IsOwnedByTasksComponent() const", [](const UGameplayTask* Task) { return Task->IsOwnedByTasksComponent(); });
});

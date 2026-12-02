// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Kismet/BlueprintAsyncActionBase.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UBlueprintAsyncActionBase_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UBlueprintAsyncActionBase");
	Bind.Method("void Activate()", [](UBlueprintAsyncActionBase* Action) { Action->Activate(); });
	Bind.Method("void SetReadyToDestroy()", [](UBlueprintAsyncActionBase* Action) { Action->SetReadyToDestroy(); });
	Bind.Method("void RegisterWithGameInstance(const UObject WorldContextObject)", [](UBlueprintAsyncActionBase* Action, const UObject* WorldContextObject)
	{
		Action->RegisterWithGameInstance(WorldContextObject);
	});
});

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Engine/GameInstance.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UGameInstance_ReferencedObjects(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UGameInstance");
	Bind.Method("APlayerController GetPrimaryPlayerController(bool bRequiresValidUniqueId = true) const", [](const UGameInstance* Instance, bool bRequiresValidUniqueId)
	{
		return Instance->GetPrimaryPlayerController(bRequiresValidUniqueId);
	});
	Bind.Method("void RegisterReferencedObject(UObject ObjectToReference)", [](UGameInstance* Instance, UObject* ObjectToReference)
	{
		Instance->RegisterReferencedObject(ObjectToReference);
	});
	Bind.Method("void UnregisterReferencedObject(UObject ObjectToReference)", [](UGameInstance* Instance, UObject* ObjectToReference)
	{
		Instance->UnregisterReferencedObject(ObjectToReference);
	});
});

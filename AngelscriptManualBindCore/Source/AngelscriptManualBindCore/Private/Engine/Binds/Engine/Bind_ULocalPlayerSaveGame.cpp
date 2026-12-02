// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "GameFramework/SaveGame.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_ULocalPlayerSaveGame_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("ULocalPlayerSaveGame");
	Bind.Method("void AssignSaveSlotName(const FString& SlotName)", [](ULocalPlayerSaveGame* Save, const FString& SlotName) { Save->SetSaveSlotName(SlotName); });
	Bind.Method("const ULocalPlayer GetLocalPlayer() const", [](const ULocalPlayerSaveGame* Save) { return Save->GetLocalPlayer(); });
	Bind.Method("void SetLocalPlayer(const ULocalPlayer LocalPlayer)", [](ULocalPlayerSaveGame* Save, const ULocalPlayer* LocalPlayer) { Save->SetLocalPlayer(LocalPlayer); });
	Bind.Method("void InitializeSaveGame(const ULocalPlayer LocalPlayer, const FString& InSlotName, bool bWasLoaded)",
		[](ULocalPlayerSaveGame* Save, const ULocalPlayer* LocalPlayer, const FString& InSlotName, bool bWasLoaded)
		{
			Save->InitializeSaveGame(LocalPlayer, InSlotName, bWasLoaded);
		});
});

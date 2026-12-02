// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// (ledger 62). The Runtime Bind_ULocalPlayer.cpp binds only
// GetWorld/GetGameInstance/GetControllerId; this pair is not covered. The
// ScriptMixin route used by LocalPlayer_MixinLibrary.h cannot take
// FPlatformUserId (a plain C++ struct) through UHT, so the origin's direct
// FAngelscriptBinds route is kept verbatim. In UE-AS fork flavor FPlatformUserId is
// registered engine-side (the Runtime Bind_InputEvents.cpp binds it
// unguarded); on stock this bind fails closed with a bind-time message, same
// as the origin.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Engine/LocalPlayer.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Runtime/Launch/Resources/Version.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_ULocalPlayer_PlatformUserId(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1110, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("ULocalPlayer");
	ThisBind.Method("int32 GetPlatformUserIndex() const", [](const ULocalPlayer* Player) { return Player->GetPlatformUserIndex(); });
	ThisBind.Method("int32 GetLocalPlayerIndex() const", [](const ULocalPlayer* Player) { return Player->GetLocalPlayerIndex(); });
	ThisBind.Method("FString GetNickname() const", [](const ULocalPlayer* Player) { return Player->GetNickname(); });
	ThisBind.Method("FString GetGameLoginOptions() const", [](const ULocalPlayer* Player) { return Player->GetGameLoginOptions(); });
	ThisBind.Method("int32 GetIndexInGameInstance() const", [](const ULocalPlayer* Player) { return Player->GetIndexInGameInstance(); });
	ThisBind.Method("ULocalPlayerSubsystem GetSubsystem(TSubclassOf<ULocalPlayerSubsystem> SubsystemClass) const", [](const ULocalPlayer* Player, TSubclassOf<ULocalPlayerSubsystem> SubsystemClass)
	{
		return Player->GetSubsystemBase(SubsystemClass);
	});
	FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(0);
	ThisBind.Method("TArray<ULocalPlayerSubsystem> GetSubsystemArrayCopy(TSubclassOf<ULocalPlayerSubsystem> SubsystemClass) const", [](const ULocalPlayer* Player, TSubclassOf<ULocalPlayerSubsystem>)
	{
// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 provides the array by reference [test: Editor build]
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 5
		return Player->GetSubsystemArray<ULocalPlayerSubsystem>();
#else
		return Player->GetSubsystemArrayCopy<ULocalPlayerSubsystem>();
#endif
// SOLOAS-COMPAT-END
	});
	FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(0);
	ThisBind.Method("bool IsPrimaryPlayer() const", [](const ULocalPlayer* Player) { return Player->IsPrimaryPlayer(); });

	ThisBind.Method("void SetPlatformUserId(FPlatformUserId InPlatformUserId)", METHODPR_TRIVIAL(void, ULocalPlayer, SetPlatformUserId, (FPlatformUserId InPlatformUserId)));
	SCRIPT_BIND_DOCUMENTATION("Changes the platform user that is assigned to this player");

	ThisBind.Method("FPlatformUserId GetPlatformUserId() const", METHOD_TRIVIAL(ULocalPlayer, GetPlatformUserId));
	SCRIPT_BIND_DOCUMENTATION("Returns the platform user that is assigned to this player");
});

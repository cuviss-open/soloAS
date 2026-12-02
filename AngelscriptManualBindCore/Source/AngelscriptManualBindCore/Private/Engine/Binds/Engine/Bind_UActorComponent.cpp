// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Components/ActorComponent.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UActorComponent_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UActorComponent");
	Bind.Method("void SetbWantsInitializeComponent(bool bWantsInitializeComponent)", [](UActorComponent* Component, bool Value)
	{
		Component->bWantsInitializeComponent = Value;
	});
	Bind.Method("bool HasBeenInitialized() const", [](const UActorComponent* Component) { return Component->HasBeenInitialized(); });
	Bind.Method("bool IsRegistered() const", [](const UActorComponent* Component) { return Component->IsRegistered(); });
	Bind.Method("void RegisterComponent()", [](UActorComponent* Component) { Component->RegisterComponent(); });
	Bind.Method("void UnregisterComponent()", [](UActorComponent* Component) { Component->UnregisterComponent(); });
	Bind.Method("void ReregisterComponent()", [](UActorComponent* Component) { Component->ReregisterComponent(); });
	Bind.Method("bool IsNetSimulating() const", [](const UActorComponent* Component) { return Component->IsNetSimulating(); });
	Bind.Method("ENetRole GetOwnerRole() const", [](const UActorComponent* Component) { return Component->GetOwnerRole(); });
});

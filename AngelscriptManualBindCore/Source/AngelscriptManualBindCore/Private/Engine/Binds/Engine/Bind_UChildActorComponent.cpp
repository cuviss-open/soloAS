// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Components/ChildActorComponent.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UChildActorComponent_Operations(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("UChildActorComponent");
	Bind.Method("void SetChildActorClass(TSubclassOf<AActor> InClass, AActor NewChildActorTemplate)", [](UChildActorComponent* Component, TSubclassOf<AActor> InClass, AActor* Template) { Component->SetChildActorClass(InClass, Template); });
	Bind.Method("AActor GetChildActorTemplate() const", [](const UChildActorComponent* Component) { return Component->GetChildActorTemplate(); });
	Bind.Method("AActor GetChildActorTemplateTyped(TSubclassOf<AActor> TypedClass) const", [](const UChildActorComponent* Component, TSubclassOf<AActor>) { return Component->GetChildActorTemplate(); });
	FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(0);
	Bind.Method("AActor GetSpawnableChildActorTemplate() const", [](const UChildActorComponent* Component) { return Component->GetSpawnableChildActorTemplate(); });
	Bind.Method("FName GetChildActorName() const", [](const UChildActorComponent* Component) { return Component->GetChildActorName(); });
	Bind.Method("void SetChildActorName(FName InName)", [](UChildActorComponent* Component, FName InName) { Component->SetChildActorName(InName); });
	Bind.Method("void DestroyChildActor()", [](UChildActorComponent* Component) { Component->DestroyChildActor(); });
});

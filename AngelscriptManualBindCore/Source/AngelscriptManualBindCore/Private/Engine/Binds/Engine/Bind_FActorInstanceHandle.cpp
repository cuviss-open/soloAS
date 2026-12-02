// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Verbatim migration. FActorInstanceHandle is USTRUCT(BlueprintType), so the
// Runtime reflection pass binds the class itself; this file only adds the
// constructor and methods. No Bind_Helper.h macros are used (that header is
// not migrated).

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "Engine/ActorInstanceHandle.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FActorInstanceHandle(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 10, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FActorInstanceHandle");

	ThisBind.Constructor("void f(AActor InActor)", [](FActorInstanceHandle* Address, AActor* InActor)
	{
		new(Address) FActorInstanceHandle(InActor);
	});
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FActorInstanceHandle");

	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FActorInstanceHandle, IsValid));

	ThisBind.Method("UClass GetRepresentedClass() const", METHOD_TRIVIAL(FActorInstanceHandle, GetRepresentedClass));

	ThisBind.Method("ULevel GetLevel() const", METHOD_TRIVIAL(FActorInstanceHandle, GetLevel));

	ThisBind.Method("FVector GetLocation() const", METHOD_TRIVIAL(FActorInstanceHandle, GetLocation));

	ThisBind.Method("FRotator GetRotation() const", METHOD_TRIVIAL(FActorInstanceHandle, GetRotation));

	ThisBind.Method("FTransform GetTransform() const", METHOD_TRIVIAL(FActorInstanceHandle, GetTransform));

	ThisBind.Method("FName GetFName() const", METHOD_TRIVIAL(FActorInstanceHandle, GetFName));

	ThisBind.Method("FString GetName() const", METHOD_TRIVIAL(FActorInstanceHandle, GetName));

	ThisBind.Method("AActor GetManagingActor() const", METHOD_TRIVIAL(FActorInstanceHandle, GetManagingActor));
	SCRIPT_BIND_DOCUMENTATION("If this handle has a valid actor, return it; otherwise return the actor responsible for managing the instances.");

	ThisBind.Method("USceneComponent GetRootComponent() const", METHOD_TRIVIAL(FActorInstanceHandle, GetRootComponent));
	SCRIPT_BIND_DOCUMENTATION("Returns either the actor's root component or the root component for the manager associated with the handle");

	ThisBind.Method("AActor FetchActor() const", [](const FActorInstanceHandle& Self)
	{
		return Self.FetchActor();
	});
	SCRIPT_BIND_DOCUMENTATION("Returns the actor specified by this handle. This may require loading and creating the actor object.");

	ThisBind.Method("AActor GetCachedActor() const", METHOD_TRIVIAL(FActorInstanceHandle, GetCachedActor));

	ThisBind.Method("void SetCachedActor(AActor InActor) const", METHODPR_TRIVIAL(void, FActorInstanceHandle, SetCachedActor, (AActor* InActor) const));

	ThisBind.Method("int32 GetInstanceIndex() const", METHOD_TRIVIAL(FActorInstanceHandle, GetInstanceIndex));
	SCRIPT_BIND_DOCUMENTATION("Returns the index used internally by the manager");

	ThisBind.Method("bool opEquals(const FActorInstanceHandle& Other) const", [](const FActorInstanceHandle& Self, const FActorInstanceHandle& Other)
	{
		return Self == Other;
	});

	ThisBind.Method("bool opNotEquals(const FActorInstanceHandle& Other) const", [](const FActorInstanceHandle& Self, const FActorInstanceHandle& Other)
	{
		return Self != Other;
	});

	ThisBind.Method("bool DoesRepresentClass(const UClass OtherClass) const", METHODPR_TRIVIAL(bool, FActorInstanceHandle, DoesRepresentClass, (const UClass* OtherClass) const));
});

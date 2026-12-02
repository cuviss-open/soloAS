// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Deviation from origin: the origin declared "bool opAssign(const FObjectKey& Other) const"
// while its lambda returned FObjectKey&; we bind the same opAssign operator with the
// correct FObjectKey& return, matching the origin's FDelegateHandle pattern.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "UObject/ObjectKey.h"

#include "Shared/ManualBindHelpers.h"

MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FObjectKey, "FObjectKey is an immutable, copyable key which can be used to uniquely identify an object for the lifetime of the application")

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_ObjectKey((int32)FAngelscriptBinds::EOrder::Late + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FObjectKey");

	ThisBind.Constructor("void f()", [](FObjectKey* Address)
	{
		new(Address) FObjectKey();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FObjectKey");

	ThisBind.Constructor("void f(const FObjectKey& Other)", [](FObjectKey* Address, const FObjectKey& Other)
	{
		new(Address) FObjectKey(Other);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FObjectKey");

	ThisBind.Constructor("void f(const UObject Object)", [](FObjectKey* Address, const UObject& Object)
	{
		new(Address) FObjectKey(&Object);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FObjectKey");

	ThisBind.Method("FObjectKey& opAssign(const FObjectKey& Other)", [](FObjectKey* Address, const FObjectKey& Other) -> FObjectKey*
	{
		*Address = Other;
		return Address;
	});
	SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(ThisBind, "FObjectKey");

	ThisBind.Method("bool opEquals(const FObjectKey& Other) const", [](const FObjectKey& Address, const FObjectKey& Other)
	{
		return Address.operator==(Other);
	});
	ThisBind.Method("bool opNotEquals(const FObjectKey& Other) const", [](const FObjectKey& Address, const FObjectKey& Other)
	{
		return Address.operator!=(Other);
	});

	ThisBind.Method("int opCmp(const FObjectKey& Other) const", [](const FObjectKey& Address, const FObjectKey& Other)
	{
		if (Address.operator<(Other)) return -1;
		if (Address.operator>(Other)) return 1;
		return 0;
	});

	ThisBind.Method("UObject ResolveObjectPtr() const", METHOD_TRIVIAL(FObjectKey, ResolveObjectPtr));
	SCRIPT_BIND_DOCUMENTATION(
		"Attempt to access the object from which this key was constructed.\n"
		"Returns:The object used to construct this key, or nullptr if it is no longer valid\n");

	ThisBind.Method("UObject ResolveObjectPtrEvenIfGarbage() const", METHOD_TRIVIAL(FObjectKey, ResolveObjectPtrEvenIfGarbage));
	SCRIPT_BIND_DOCUMENTATION(
		"Attempt to access the object from which this key was constructed, even if it is marked as Garbage.\n"
		"Returns:The object used to construct this key, or nullptr if it is no longer valid\n");

	ThisBind.Method("UObject ResolveObjectPtrEvenIfUnreachable() const", METHOD_TRIVIAL(FObjectKey, ResolveObjectPtrEvenIfUnreachable));
	SCRIPT_BIND_DOCUMENTATION(
		"Attempt to access the object from which this key was constructed, even if it is RF_PendingKill or RF_Unreachable\n"
		"Returns:The object used to construct this key, or nullptr if it is no longer valid\n");

	ThisBind.Method("uint32 GetTypeHash() const", [](const FObjectKey& Address)
	{
		return (uint32)GetTypeHash(Address);
	});
});

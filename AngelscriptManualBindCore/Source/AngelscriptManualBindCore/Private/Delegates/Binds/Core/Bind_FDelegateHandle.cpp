// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "Delegates/IDelegateInstance.h"

#include "Shared/ManualBindHelpers.h"

MANUAL_BIND_PLAIN_STRUCT(FDelegateHandle)

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FDelegateHandle((int32)FAngelscriptBinds::EOrder::Late + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FDelegateHandle");

	ThisBind.Constructor("void f()", [](FDelegateHandle* Address)
	{
		new(Address) FDelegateHandle();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FDelegateHandle");

	ThisBind.Method("bool opEquals(const FDelegateHandle& Rhs) const", [](const FDelegateHandle& Address, const FDelegateHandle& Rhs)
	{
		return Address.operator==(Rhs);
	});
	ThisBind.Method("bool opNotEquals(const FDelegateHandle& Other) const", [](const FDelegateHandle& Address, const FDelegateHandle& Rhs)
	{
		return Address.operator!=(Rhs);
	});

	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FDelegateHandle, IsValid));
	SCRIPT_BIND_DOCUMENTATION(
		"Returns true if this was ever bound to a delegate, but you need to check with the owning delegate to confirm it is still valid\n");

	ThisBind.Method("void Reset()", METHOD_TRIVIAL(FDelegateHandle, Reset));
	SCRIPT_BIND_DOCUMENTATION(
		"Clear handle to indicate it is no longer bound\n");

	ThisBind.Method("uint32 GetTypeHash() const", [](const FDelegateHandle& Address)
	{
		return (uint32)GetTypeHash(Address);
	});

	ThisBind.Method("FDelegateHandle& opAssign(const FDelegateHandle& Other)", [](FDelegateHandle* Address, const FDelegateHandle& Other) -> FDelegateHandle*
	{
		*Address = Other;
		return Address;
	});
	SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(ThisBind, "FDelegateHandle");
});

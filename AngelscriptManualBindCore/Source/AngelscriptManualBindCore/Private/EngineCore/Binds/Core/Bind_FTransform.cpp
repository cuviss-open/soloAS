// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// EAxis is already registered by the current Runtime binaries (verified:
// asALREADY_REGISTERED on a duplicate registration attempt); do not rebind it.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FTransform_Addon(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1110, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FTransform");

	ThisBind.Method("FVector GetUnitAxis(EAxis InAxis) const", [](const FTransform& ThisStruct, EAxis::Type InAxis)
	{
		return ThisStruct.GetUnitAxis(InAxis);
	});

	ThisBind.Method("FVector GetScaledAxis(EAxis InAxis) const", [](const FTransform& ThisStruct, EAxis::Type InAxis)
	{
		return ThisStruct.GetScaledAxis(InAxis);
	});

	ThisBind.Method("bool IsIdentity() const", [](const FTransform& ThisStruct)
	{
		return ThisStruct.Equals(FTransform::Identity);
	});
	SCRIPT_BIND_DOCUMENTATION("Check if Equals to FTransform::Identity")
});

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// UNavigationSystemV1::Build/CancelBuild are NAVIGATIONSYSTEM_API virtuals,
// not UFUNCTIONs (NavigationSystem.h:1083/:1086), so reflection never sees
// them; this adds the origin's two method binds at the origin's Late+1000
// registration order.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "NavigationSystem.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UNavigationSystemV1(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1000,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UNavigationSystemV1");

	ThisBind.Method("void Build()", METHOD_TRIVIAL(UNavigationSystemV1, Build));
	SCRIPT_BIND_DOCUMENTATION("Triggers navigation building on all eligible navigation data.")

	ThisBind.Method("void CancelBuild()", METHOD_TRIVIAL(UNavigationSystemV1, CancelBuild));
	SCRIPT_BIND_DOCUMENTATION("Cancels all currently running navigation builds")
});

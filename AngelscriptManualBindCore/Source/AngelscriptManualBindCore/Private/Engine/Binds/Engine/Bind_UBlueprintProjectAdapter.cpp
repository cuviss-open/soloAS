// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The origin file was already a project-adapter block; the adapter markers are
// dropped because the Manual module is Cuviss-owned throughout. AS-visible
// name GetParentClassForAngelscript kept verbatim; the body reads the public
// UBlueprint::ParentClass property exactly as the origin did.
#include "AngelscriptBinds.h"

#include "Engine/Blueprint.h"

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_UBlueprintProjectAdapter(
	static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 200,
	[]
	{
		auto ThisBind = FAngelscriptBinds::ExistingClass("UBlueprint");

		ThisBind.Method("UClass GetParentClassForAngelscript() const",
			[](const UBlueprint* Object) -> UClass*
			{
				return Object != nullptr ? Object->ParentClass : nullptr;
			});
	});

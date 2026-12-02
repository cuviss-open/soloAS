// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Only the three field properties and the EmptyHitResult global are migrated.
// The origin's SetComponent/GetComponent/SetActor/GetActor/Reset/
// SetPhysMaterial/GetPhysMaterial and the bBlockingHit/bStartPenetrating
// accessors are already covered by the Runtime AngelscriptHitResultLibrary
// ScriptMixin (dedup.zh.md 2.8) and are dropped to avoid duplicate
// registration.
//
// The FBind symbol is named Bind_FHitResult_Addon because the Runtime
// (AngelscriptCode Bind_FHitResult.cpp) already exports a global
// Bind_FHitResult symbol; AS-visible names are unaffected.

#include "Engine/Bind_FHitResult.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Engine/HitResult.h"
#include "Engine/ActorInstanceHandle.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FHitResult_Addon(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FHitResult");

	ThisBind.Property("FActorInstanceHandle HitObjectHandle", &FHitResult::HitObjectHandle);
	ThisBind.Property("TWeakObjectPtr<UPrimitiveComponent> Component", &FHitResult::Component);
	ThisBind.Property("TWeakObjectPtr<UPhysicalMaterial> PhysMaterial", &FHitResult::PhysMaterial);

	{
		FAngelscriptBinds::FNamespace ns("FHitResult");
		FAngelscriptBinds::BindGlobalVariable("const FHitResult EmptyHitResult", &EmptyHitResult);
	}
});

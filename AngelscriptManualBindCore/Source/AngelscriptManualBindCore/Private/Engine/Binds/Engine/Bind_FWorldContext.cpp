// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The origin's legacy registration macro(FWorldContext) is inlined as
// ForceAngelscriptBind metadata at Early - 1 (Bind_Helper.h is not migrated).
// FWorldContext is USTRUCT() whose UPROPERTY members carry no Edit/Blueprint
// flags, so without the metadata the Runtime reflection pass skips it
// (Bind_UStruct.cpp ShouldBindEngineType).
//
// keep-as-is: the "unresolved_object" property declarations are kept verbatim.
// The keyword is supported by this Runtime (angelscript token, and the Runtime
// itself ships it in Bind_FLatentActionInfo.cpp), so the plan's fallback to
// getter methods was not needed. The members are TObjectPtr<UGameViewportClient>
// / TObjectPtr<UGameInstance>, layout-compatible with the raw object pointer
// slot the unresolved_object property binder expects.
//

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Engine/Engine.h"

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FWorldContext(static_cast<int32>(FAngelscriptBinds::EOrder::Early) - 1, []
{
	// Equivalent of the origin legacy registration macro(FWorldContext).
	if (UScriptStruct* Struct = FWorldContext::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FWorldContext(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 50, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FWorldContext");

	ThisBind.Property("UGameViewportClient unresolved_object GameViewport", &FWorldContext::GameViewport);
	ThisBind.Property("UGameInstance unresolved_object OwningGameInstance", &FWorldContext::OwningGameInstance);

	ThisBind.Method("void SetCurrentWorld(UWorld World)", [](FWorldContext& Address, UWorld* World)
	{
		Address.SetCurrentWorld(World);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Set CurrentWorld and update external reference pointers to reflect this\n");

	ThisBind.Method("UWorld World() const", METHOD_TRIVIAL(FWorldContext, World));
	SCRIPT_BIND_DOCUMENTATION(
		"Get ThisCurrentWorld\n");
});

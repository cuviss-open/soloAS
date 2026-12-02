// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The origin FPhysicalSurfaceNameWrapper mirror struct (Bind_UPhysicsSettings.h)
// is disposition-excluded (mirror-duplicate) and is NOT migrated. Per dedup
// 2.16, GetPhysicalSurfaceNameWrappers keeps its AS-visible name but returns
// TArray<FPhysicalSurfaceName> directly instead of the wrapper array.
// FPhysicalSurfaceName is USTRUCT() without BlueprintType and its properties
// carry no BlueprintVisible/Edit flags, so the Runtime reflection pass skips
// it; it needs the ForceAngelscriptBind metadata before
// Bind_StructDeclarations (Early + 1), same as the origin legacy registration macro.
// The explicit Property binds run at EOrder::Late, before the Runtime
// Bind_StructDetails pass (Late + 105) which skips already-bound accessors,
// so there is no double registration.
#include "CoreMinimal.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "PhysicsEngine/PhysicsSettings.h"

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FPhysicalSurfaceName((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	// Equivalent of the origin legacy registration macro(FPhysicalSurfaceName).
	if (UScriptStruct* Struct = FPhysicalSurfaceName::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FPhysicalSurfaceName_Late((int32)FAngelscriptBinds::EOrder::Late,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FPhysicalSurfaceName");

	ThisBind.Constructor("void f(EPhysicalSurface InType, const FName& InName)" , [](FPhysicalSurfaceName* Address, EPhysicalSurface InType, const FName& InName)
	{
		new(Address) FPhysicalSurfaceName(InType, InName);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FPhysicalSurfaceName");

	ThisBind.Property("EPhysicalSurface Type",&FPhysicalSurfaceName::Type);
	ThisBind.Property("FName Name",&FPhysicalSurfaceName::Name);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UPhysicsSettings_Late((int32)FAngelscriptBinds::EOrder::Late +100,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UPhysicsSettings");

	// keep-with-fix: returns TArray<FPhysicalSurfaceName> instead of the
	// excluded FPhysicalSurfaceNameWrapper array; AS-visible name unchanged.
	ThisBind.Method("TArray<FPhysicalSurfaceName> GetPhysicalSurfaceNameWrappers() const",[](const UPhysicsSettings* Address) ->
		TArray<FPhysicalSurfaceName>
	{
		return Address->PhysicalSurfaces;
	});
	SCRIPT_BIND_DOCUMENTATION("PhysicalMaterial Surface Types")
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_UPhysicsSettings_Late_GlobalFunction((int32)FAngelscriptBinds::EOrder::Late +100 + 1, []
{
	FAngelscriptBinds::FNamespace ns("UPhysicsSettings");
	// keep-with-fix: the origin used the original project FUNC() macro; an explicit
	// lambda keeps the same signature on the Runtime public surface.
	FAngelscriptBinds::BindGlobalFunction(
	  "UPhysicsSettings Get() ",
		[]() -> UPhysicsSettings*
	{
		return UPhysicsSettings::Get();
	});
});

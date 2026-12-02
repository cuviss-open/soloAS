// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// keep-with-fix: the origin Create lambda declared a C++ default argument
// (FName Name = NAME_None). C++ default arguments do not narrow the thunk
// parameter list, so the default stays only in the AS declaration string and
// the lambda takes the full parameter list.
#include "Runtime/Launch/Resources/Version.h"
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "Materials/MaterialInstanceDynamic.h"
// SOLOAS-COMPAT-BEGIN(<5.7) Older engines expose parameter types in MaterialTypes.h [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 7)
#include "Materials/MaterialParameters.h"
#else
#include "MaterialTypes.h"
#endif
// SOLOAS-COMPAT-END

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_MaterialInstanceDynamic_Static(FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds::FNamespace ns("UMaterialInstanceDynamic");

	FAngelscriptBinds::BindGlobalFunction("UMaterialInstanceDynamic Create(UMaterialInterface ParentMaterial, UObject InOuter, FName Name = NAME_None)", [](UMaterialInterface* ParentMaterial, UObject* InOuter, FName Name)
	{
		return UMaterialInstanceDynamic::Create(ParentMaterial, InOuter, Name);
	});
	SCRIPT_BIND_DOCUMENTATION("Create a material instance dynamic parented to the specified material. [Optional] Specify name.")
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_MaterialInstanceDynamic((int32)FAngelscriptBinds::EOrder::Late + 200, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass ("UMaterialInstanceDynamic" );

	ThisBind.Method("void SetFontParameterValue(const FMaterialParameterInfo& ParameterInfo, UFont FontValue, int32 FontPage)", [](UMaterialInstanceDynamic* MID, const FMaterialParameterInfo& ParameterInfo, class UFont* FontValue, int32 FontPage)
	{
		MID->SetFontParameterValue(ParameterInfo, FontValue, FontPage);
	});
	SCRIPT_BIND_DOCUMENTATION("Set the value of the given font parameter.\n"
	 "@param ParameterName - The name of the font parameter\n"
	 "@param OutFontValue - New font value to set for this MIC\n"
	 "@param OutFontPage - New font page value to set for this MIC\n")

	ThisBind.Method("void ClearParameterValues()",METHOD_TRIVIAL(UMaterialInstanceDynamic, ClearParameterValues));
	SCRIPT_BIND_DOCUMENTATION("Remove all parameter values\n")
});

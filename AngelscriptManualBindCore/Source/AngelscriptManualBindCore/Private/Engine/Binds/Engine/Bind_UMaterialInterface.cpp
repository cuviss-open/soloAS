// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FMaterialParameterMetadata is a plain (non-USTRUCT) engine struct, so the
// origin legacy registration macrongelscriptType maps to
// the Manual MANUAL_BIND_PLAIN_STRUCT replacement (ManualBindHelpers.h).
// The editor-only metadata properties keep their WITH_EDITORONLY_DATA guard,
// matching the member layout of the engine struct.

#include "Runtime/Launch/Resources/Version.h"
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Materials/MaterialInterface.h"
// SOLOAS-COMPAT-BEGIN(<5.7) Older engines expose parameter types in MaterialTypes.h [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 7)
#include "Materials/MaterialParameters.h"
#else
#include "MaterialTypes.h"
#endif
// SOLOAS-COMPAT-END

#include "Shared/ManualBindHelpers.h"

MANUAL_BIND_PLAIN_STRUCT(FMaterialParameterMetadata)

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FMaterialParameterMetadata_Late((int32)FAngelscriptBinds::EOrder::Late + 99,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass ("FMaterialParameterMetadata" );

	// keep-with-fix: the origin registered no constructor/destructor, so a
	// script-side local of this type could not even be declared (the origin
	// only ever consumed it through TMap out parameters). Bind the trivial
	// pair the value semantics require.
	ThisBind.Constructor("void f()", [](FMaterialParameterMetadata* Address)
	{
		new(Address) FMaterialParameterMetadata();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FMaterialParameterMetadata");

	ThisBind.Destructor("void f()", [](FMaterialParameterMetadata* This)
	{
		This->~FMaterialParameterMetadata();
	});

#if WITH_EDITORONLY_DATA
	/** Name of the parameter's group */
	ThisBind.Property("FName Group",&FMaterialParameterMetadata::Group );
	/** Description of the parameter, typically taken from the 'Desc' field of the parameter's UMaterialExpression */
	ThisBind.Property("FString Description",&FMaterialParameterMetadata::Description );
	/** UI range for scalar values */
	ThisBind.Property("float32 ScalarMin",&FMaterialParameterMetadata::ScalarMin );
	ThisBind.Property("float32 ScalarMax",&FMaterialParameterMetadata::ScalarMax );
	/** Used for sorting parameter within the group, in the UI */
	ThisBind.Property("int32 SortPriority",&FMaterialParameterMetadata::SortPriority );
	/** GUID of the UMaterialExpression this parameter came from */
	ThisBind.Property("FGuid ExpressionGuid",&FMaterialParameterMetadata::ExpressionGuid );
#endif

	/** Is a Static Switch parameter using a dynamic branch? */
	ThisBind.Property("bool bDynamicSwitchParameter",&FMaterialParameterMetadata::bDynamicSwitchParameter);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UMaterialInterface((int32)FAngelscriptBinds::EOrder::Late + 100,[]
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UMaterialInterface");

	ThisBind.Method("void GetAllParametersOfType(EMaterialParameterType Type, TMap<FMaterialParameterInfo, FMaterialParameterMetadata>& OutParameters) const", [](const UMaterialInterface* MaterialInterface, EMaterialParameterType Type, TMap<FMaterialParameterInfo, FMaterialParameterMetadata>& OutParameters)
	{
		MaterialInterface->GetAllParametersOfType(Type, OutParameters);
	});

	ThisBind.Method("void GetAllParameterInfoOfType(EMaterialParameterType Type, TArray<FMaterialParameterInfo>& OutParameterInfo, TArray<FGuid>& OutParameterIds) const", [](const UMaterialInterface* MaterialInterface, EMaterialParameterType Type, TArray<FMaterialParameterInfo>& OutParameterInfo, TArray<FGuid>& OutParameterIds)
	{
		MaterialInterface->GetAllParameterInfoOfType(Type,OutParameterInfo, OutParameterIds);
	});

});

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptManager.h"
#include "PropertyPathHelpers.h"

bool GetPropertyValueAsString_ForUObject(UObject* InContainer,
                                                             const FString& InPropertyPath,
                                                             FString& OutValue)
{
	// keep-as-is thin engine wrapper.
	return PropertyPathHelpers::GetPropertyValueAsString(InContainer, InPropertyPath,
	                                                     OutValue);
}

bool GetPropertyValueAsString_ForUStructType(void* InContainer, int TypeId,
	const FString& InPropertyPath, FString& OutValue)
{
	// keep-as-is; the UStruct resolution uses the Runtime public API
	// (AngelscriptManager.h GetUnrealStructFromAngelscriptTypeId).
	UStruct* InStruct = FAngelscriptManager::Get().
		GetUnrealStructFromAngelscriptTypeId(TypeId);
	return PropertyPathHelpers::GetPropertyValueAsString(InContainer, InStruct, InPropertyPath,
	                                                     OutValue);
}

bool GetPropertyValueAsString_ForUObject_ByFCachedPropertyPath(
	UObject* InContainer,
	const FCachedPropertyPath& InPropertyPath, FString& OutValue)
{
	// keep-as-is thin engine wrapper.
	return PropertyPathHelpers::GetPropertyValueAsString(InContainer, InPropertyPath,
	                                                     OutValue);
}

bool GetPropertyValueAsString_ForUStructType_ByFCachedPropertyPath(
	void* InContainer, int TypeId,
	const FCachedPropertyPath& InPropertyPath, FString& OutValue)
{
	// keep-as-is.
	UStruct* InStruct = FAngelscriptManager::Get().
		GetUnrealStructFromAngelscriptTypeId(TypeId);
	return PropertyPathHelpers::GetPropertyValueAsString(InContainer, InStruct, InPropertyPath,
	                                                     OutValue);
}

bool SetPropertyValueFromString_ForUObject(UObject* InContainer,
	const FString& InPropertyPath, const FString& InValue)
{
	// keep-as-is thin engine wrapper.
	return PropertyPathHelpers::SetPropertyValueFromString(
		InContainer, InPropertyPath, InValue);
}

bool SetPropertyValueFromString_ForUStructType(void* InContainer,
	int TypeId, const FString& InPropertyPath, const FString& InValue)
{
	// keep-as-is.
	UStruct* InStruct = FAngelscriptManager::Get().
		GetUnrealStructFromAngelscriptTypeId(TypeId);
	return PropertyPathHelpers::SetPropertyValueFromString(
		InContainer, InStruct, InPropertyPath, InValue);
}

bool SetPropertyValueFromString_ForUObject_ByFCachedPropertyPath(
	UObject* InContainer, const FCachedPropertyPath& InPropertyPath, const FString& InValue)
{
	// keep-as-is thin engine wrapper.
	return PropertyPathHelpers::SetPropertyValueFromString(
		InContainer, InPropertyPath, InValue);
}

bool SetPropertyValueFromString_ForUStructType_ByFCachedPropertyPath(
	void* InContainer, int TypeId,
	const FCachedPropertyPath& InPropertyPath, const FString& InValue)
{
	// keep-as-is.
	UStruct* InStruct = FAngelscriptManager::Get().
		GetUnrealStructFromAngelscriptTypeId(TypeId);
	return PropertyPathHelpers::SetPropertyValueFromString(
		InContainer, InStruct, InPropertyPath, InValue);
}

// ----- FCachedPropertyPath script face (support for the wrappers) -----
// The four ByFCachedPropertyPath wrappers take FCachedPropertyPath in their AS
// declarations, so the type must be script-visible. Editor bind-cache
// generation discovers this otherwise-hidden UScriptStruct through
// ForceAngelscriptBind metadata. Game targets compile with WITH_METADATA=0 and
// load the editor-generated bind cache, so the metadata call is excluded there
// while the addon remains in the same order.
AS_FORCE_LINK const FAngelscriptBinds::FBind ASPack_ForceBoundUScriptStruct_FCachedPropertyPath(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) - 1, []
{
#if WITH_METADATA
	if (UScriptStruct* Struct = FCachedPropertyPath::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
#endif
});

// keep-as-is trimmed subset of the origin's Bind_FCachedPropertyPath: only the
// constructors and methods the migrated tests and wrappers actually use. The
// origin's FPropertyPathSegment block, the segment-typed constructor and
// methods (GetSegment/GetLastSegment), GetCachedFunction, RemoveFromEnd/Start
// and the path-to-path opEquals are not ported; they are not needed by the
// eight wrappers and would drag in a second force-bound engine struct.
AS_FORCE_LINK FAngelscriptBinds::FBind ASPack_Bind_FCachedPropertyPath_ManualAddon(
	static_cast<int32>(FAngelscriptBinds::EOrder::Late) - 1, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(
		"FCachedPropertyPath");

	ThisBind.Constructor("void f(const FString& Path)",
	                     [](FCachedPropertyPath* Address, const FString& Path)
	                     {
		                     new(Address) FCachedPropertyPath(Path);
	                     });
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FCachedPropertyPath");

	ThisBind.Constructor("void f(const TArray<FString>& PathSegments)",
	                     [](FCachedPropertyPath* Address,
	                        const TArray<FString>& PathSegments)
	                     {
		                     new(Address) FCachedPropertyPath(PathSegments);
	                     });
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FCachedPropertyPath");

	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FCachedPropertyPath, IsValid));
	SCRIPT_BIND_DOCUMENTATION("Check whether this property path is non-empty")

	ThisBind.Method("int32 GetNumSegments() const",
	                METHOD_TRIVIAL(FCachedPropertyPath, GetNumSegments));

	ThisBind.Method("FString ToString() const",
	                METHOD_TRIVIAL(FCachedPropertyPath, ToString));
	SCRIPT_BIND_DOCUMENTATION("Make a string representation of this property path")

	ThisBind.Method("bool opEquals(const FString& Other) const",
	                METHODPR_TRIVIAL(bool, FCachedPropertyPath, operator==,
	                                 (const FString& Other) const));
	SCRIPT_BIND_DOCUMENTATION("Compares this property path to a string")
});

// ----- PropertyPathHelpers registration (both namespaces, origin semantics) -----

static void Bind_PropertyPathHelpers()
{
	// --- GetPropertyValueAsString overloads ---
	FAngelscriptBinds::BindGlobalFunction(
		"bool GetPropertyValueAsString(UObject InContainer, const FString& InPropertyPath, FString& OutValue)",
		&GetPropertyValueAsString_ForUObject);
	SCRIPT_BIND_DOCUMENTATION(
		"Get the value represented by this property path as a string\n"
		"@param InContainer The container object to resolve the property path against\n"
		"@param InPropertyPath The property path string\n"
		"@param OutValue The string to write the properties value to\n"
		"@return true if the property value was successfully copied"
	);

	FAngelscriptBinds::BindGlobalFunction(
		"bool GetPropertyValueAsString(?&out InContainer,  const FString& InPropertyPath, FString& OutValue)",
		&GetPropertyValueAsString_ForUStructType);
	SCRIPT_BIND_DOCUMENTATION(
		"Get the value represented by this property path as a string\n"
		"@param InContainer A pointer to the container structure to resolve the property path against\n"
		""
		"@param InPropertyPath The property path string\n"
		"@param OutValue The string to write the properties value to\n"
		"@return true if the property value was successfully copied"
	);

	FAngelscriptBinds::BindGlobalFunction(
		"bool GetPropertyValueAsString(UObject InContainer, const FCachedPropertyPath& InPropertyPath, FString& OutValue)",
		&GetPropertyValueAsString_ForUObject_ByFCachedPropertyPath);
	SCRIPT_BIND_DOCUMENTATION(
		"Get the value represented by this property path as a string\n"
		"@param InContainer The container object to resolve the property path against\n"
		"@param InPropertyPath The property path (cached)\n"
		"@param OutValue The string to write the properties value to\n"
		"@return true if the property value was successfully copied"
	);

	FAngelscriptBinds::BindGlobalFunction(
		"bool GetPropertyValueAsString(?&out InContainer,  const FCachedPropertyPath& InPropertyPath, FString& OutValue)",
		&GetPropertyValueAsString_ForUStructType_ByFCachedPropertyPath);
	SCRIPT_BIND_DOCUMENTATION(
		"Get the value represented by this property path as a string\n"
		"@param InContainer A pointer to the container structure to resolve the property path against\n"
		""
		"@param InPropertyPath The property path (cached)\n"
		"@param OutValue The string to write the properties value to\n"
		"@return true if the property value was successfully copied"
	);

	// --- SetPropertyValueFromString overloads ---

	FAngelscriptBinds::BindGlobalFunction(
		"bool SetPropertyValueFromString(UObject InContainer, const FString& InPropertyPath, const FString& InValue)",
		&SetPropertyValueFromString_ForUObject);
	SCRIPT_BIND_DOCUMENTATION(
		"Set the value represented by this property path from a string\n"
		"@param InContainer The container object to resolve the property path against\n"
		"@param InPropertyPath The property path string\n"
		"@param InValue The string to read the properties value from\n"
		"@return true if the property value was successfully copied"
	);

	FAngelscriptBinds::BindGlobalFunction(
		"bool SetPropertyValueFromString(?&out InContainer, const FString& InPropertyPath, const FString& InValue)",
		&SetPropertyValueFromString_ForUStructType);
	SCRIPT_BIND_DOCUMENTATION(
		"Set the value represented by this property path from a string\n"
		"@param InContainer A pointer to the container structure to resolve the property path against\n"
		""
		"@param InPropertyPath The property path string\n"
		"@param InValue The string to read the properties value from\n"
		"@return true if the property value was successfully copied"
	);

	FAngelscriptBinds::BindGlobalFunction(
		"bool SetPropertyValueFromString(UObject InContainer, const FCachedPropertyPath& InPropertyPath, const FString& InValue)",
		&SetPropertyValueFromString_ForUObject_ByFCachedPropertyPath);
	SCRIPT_BIND_DOCUMENTATION(
		"Set the value represented by this property path from a string\n"
		"@param InContainer The container object to resolve the property path against\n"
		"@param InPropertyPath The property path (cached)\n"
		"@param InValue The string to read the properties value from\n"
		"@return true if the property value was successfully copied"
	);

	FAngelscriptBinds::BindGlobalFunction(
		"bool SetPropertyValueFromString(?&out InContainer, const FCachedPropertyPath& InPropertyPath, const FString& InValue)",
		&SetPropertyValueFromString_ForUStructType_ByFCachedPropertyPath);
	SCRIPT_BIND_DOCUMENTATION(
		"Set the value represented by this property path from a string\n"
		"@param InContainer A pointer to the container structure to resolve the property path against\n"
		""
		"@param InPropertyPath The property path (cached)\n"
		"@param InValue The string to read the properties value from\n"
		"@return true if the property value was successfully copied"
	);
}

// keep-as-is: the origin registers the same eight wrappers under
// PropertyPathHelpers:: at EOrder::Late.
AS_FORCE_LINK FAngelscriptBinds::FBind ASPack_Bind_PropertyPathHelpers_Global(
	FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds::FNamespace ns("ASPackPropertyPathHelpers");

	Bind_PropertyPathHelpers();
});


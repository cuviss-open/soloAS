// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B7f — the 4 FSlateBrush resource mixins, carried over verbatim.
// Evidence notes (b7-out/inventory.zh.md section 124, dedup.zh.md section 1):
//  - The origin class name has a double-suffix typo
//    (USlateBrush_MixinLibrary_MixinLibrary); the class name never enters the
//    AS-visible face (only the mixin method names do), and per the verbatim
//    disposition it is kept as-is.
//  - keep-with-fix on the include set: origin included "GameplayTask.h", a
//    vestigial copy-paste that provides nothing for FSlateBrush and would drag
//    a GameplayTasks module dependency into this SlateCore batch. It is
//    replaced with "Styling/SlateBrush.h", the actual home of FSlateBrush
//    (SlateBrush.h:234). Method bodies are byte-verbatim.
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"

#include "SlateBrush_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "FSlateBrush"))
class ANGELSCRIPTMANUALBINDCORE_API USlateBrush_MixinLibrary_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:

	/**
	 * Checks whether this brush has a UTexture object
	 *
	 * @return true if it has a UTexture object, false otherwise.
	 */
	UFUNCTION(ScriptCallable)
	static bool HasUObject(const FSlateBrush& ThisStruct)
	{
		return ThisStruct.HasUObject();
	}

	/**
	 * Gets the UObject that represents the brush resource, if any.
	 *
	 * The object may be a UMaterialInterface or a UTexture.
	 *
	 * @return The resource object, or nullptr if it is not set.
	 */
	UFUNCTION(ScriptCallable)
	static UObject* ResolveResourceObject(const FSlateBrush& ThisStruct)
	{
		return ThisStruct.GetResourceObject();
	}

	/**
	 * Sets the UObject that represents the brush resource.
	 */
	UFUNCTION(ScriptCallable)
	static void AssignResourceObject(FSlateBrush& ThisStruct, UObject* InResourceObject)
	{
		return ThisStruct.SetResourceObject(InResourceObject);
	}

	/**
	 * Gets the name of the resource object, if any.
	 *
	 * @return Resource name, or NAME_None if the resource object is not set.
	 */
	UFUNCTION(ScriptCallable)
	static FName ResolveResourceName(const FSlateBrush& ThisStruct)
	{
		return ThisStruct.GetResourceName();
	}
};

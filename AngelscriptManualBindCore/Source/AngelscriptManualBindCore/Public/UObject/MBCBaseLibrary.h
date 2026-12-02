// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "UObject/UObjectGlobals.h"
#include "UObject/SoftObjectPath.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "MBCBaseLibrary.generated.h"

UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UMBCBaseLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// const UObject to UObject, used it carefully!
	UFUNCTION(ScriptCallable, Meta = (DeterminesOutputType = "Object"))
	static UObject* ConstCastObject(const UObject* Object)
	{
		if (!Object) return nullptr;
		return const_cast<UObject*>(Object); 
	}

	// Get all the valid Typed UObjects to an array
	UFUNCTION(ScriptCallable, Meta = (DeterminesOutputType = "TypedClass"))
	static TArray<UObject*> TypedObjectArray(const TArray<UObject*>& ObjectArray, TSubclassOf<UObject> TypedClass)
	{
		TArray<UObject*> TempArray;
		for (int32 i = 0; i < ObjectArray.Num(); i++)
		{
			if (ObjectArray[i] != nullptr && ObjectArray[i]->IsA(TypedClass))
			{
				TempArray.Add(ObjectArray[i]);
			}
		}
		return TempArray;
	}

/**
	 * Convenience template for duplicating an object
	 *
	 * @param SourceObject the object being copied
	 * @param Outer the outer to use for the object
	 * @param Name the optional name of the object
	 *
	 * @return the copied object or null if it failed for some reason
	 */
	UFUNCTION(ScriptCallable, Meta = (DeterminesOutputType = "SourceObject", CPP_Default_Name = "None"))
	static UObject* DuplicateObject(UObject const* SourceObject, UObject* Outer, const FName Name)
	{
		return StaticDuplicateObject(SourceObject, Outer, Name);
	}

	// Version of StaticLoadObject() that will load classes
	UFUNCTION(BlueprintCallable, category = Base)
	static UClass*  BP_StaticLoadClass(UClass* BaseClass, UObject* InOuter, const FString& ClassPath)
	{
		if (ClassPath.StartsWith(TEXT("/Script/")))
		{
			FSoftClassPath RedirectedPath(ClassPath);
			if (RedirectedPath.FixupCoreRedirects())
				return StaticLoadClass(BaseClass, InOuter, *RedirectedPath.ToString());
		}
		return StaticLoadClass(BaseClass, InOuter, *ClassPath);
	}

	/**
	 * Find or load an object by string name with optional outer and filename specifications.
	 * These are optional because the InName can contain all of the necessary information.
	 *
	 * @param Class			The class (or a superclass) of the object to be loaded.
	 * @param InOuter		An optional object to narrow where to find/load the object from
	 * @param Name			String name of the object. If it's not fully qualified, InOuter and/or Filename will be needed
	 *
	 * @return The object that was loaded or found. nullptr for a failure.
	 */
	UFUNCTION(BlueprintCallable, category = Base)
	static UObject* BP_StaticLoadObject(UClass* Class,  UObject* InOuter, const FString& Name);

};

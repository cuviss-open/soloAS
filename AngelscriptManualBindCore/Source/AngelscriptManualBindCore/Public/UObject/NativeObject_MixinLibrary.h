// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/SoftObjectPath.h"

#include "NativeObject_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "UObject"))
class ANGELSCRIPTMANUALBINDCORE_API UNativeObject_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Cast to Typed UObject, if false, return nullptr.
	 * Can be used by any UObject except nullptr.
	 */
	UFUNCTION(ScriptCallable, Meta = (DeterminesOutputType = "TypedClass"))
	static UObject* CastTo(UObject* Object, TSubclassOf<UObject> TypedClass)
	{
		if (!Object) return nullptr;
		if (Object->IsA(TypedClass))
			return Object;
		return nullptr;
	}

	/**
	 * Cast to Typed UObject, if false, will check false
	 * Can not be used by the UObject that is nullptr, because it will check false.
	 */
	UFUNCTION(ScriptCallable, Meta = (DeterminesOutputType = "TypedClass"))
	static UObject* CastToChecked(UObject* Object, TSubclassOf<UObject> TypedClass)
	{
		check(Object);
		check(Object->IsA(TypedClass));
		return Object;
	}

	/** const UObject to UObject, used it carefully!
	 * Can be used by any UObject except nullptr.
	 */
	UFUNCTION(ScriptCallable)
	static UObject* ConstCast(const UObject* Object)
	{
		if (!Object) return nullptr;
		return const_cast<UObject*>(Object);
	}

	/** const UObject to UObject, used it carefully!
	 * Can be used by any UObject except nullptr.
	 */
	UFUNCTION(ScriptCallable, Meta = (DeterminesOutputType = "TypedClass"))
	static UObject* ConstCastTyped(const UObject* Object, TSubclassOf<UObject> TypedClass)
	{
		if (!Object) return nullptr;
		return const_cast<UObject*>(Object);
	}

	/**
	 * Rename this object to a unique name, or change its outer.
	 * @warning Unless ForceNoResetLoaders is passed in, this will cause a flush of all level streaming.
	 *
	 * @param	NewName		The new name of the object, if null then NewOuter should be set
	 * @param	NewOuter	New Outer this object will be placed within, if null it will use the current outer
	 */
	UFUNCTION(ScriptCallable)
	static bool RenameObject(UObject* TargetObject, const FString& NewName = TEXT(""), UObject* NewOuter = nullptr, bool bForceNoResetLoaders = false)
	{
		if (!IsValid(TargetObject))
		{
			UE_LOG(LogTemp, Warning, TEXT("RenameObject: TargetObject is invalid!"));
			return false;
		}

		ERenameFlags Flags = REN_None;
		if (bForceNoResetLoaders)
		{
			Flags |= REN_ForceNoResetLoaders;
		}

		return TargetObject->Rename(
			NewName.IsEmpty() ? nullptr : *NewName,
			NewOuter,
			Flags
		);
	}

};

UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UNativeMixinFunctionForObj : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// If Path String ends with "_C", it is BP UClass
	UFUNCTION(Meta = (ScriptMethod))
	static FSoftClassPath TryConvToSoftClassPath(const FSoftObjectPath& Us)
	{
		// Rough but practically usable check: a soft object path whose path ends
		// with "_C" refers to a generated blueprint class.
		const FString PathStr = Us.ToString();
		if (PathStr.EndsWith(TEXT("_C")))
		{
			return FSoftClassPath(PathStr);
		}
		return FSoftClassPath(); // return invalid path
	}

	// FSoftClassPath is derived from FSoftObjectPath, can be converted to it directly
	UFUNCTION(Meta = (ScriptMethod))
	static FSoftObjectPath ToSoftObjectPath(const FSoftClassPath& Us)
	{
		return Us;
	}
};

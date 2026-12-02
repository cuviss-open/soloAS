// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "MBCObjectArrayLibrary.generated.h"

UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UMBCObjectArrayLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category = "Reflection", Meta = (DeterminesOutputType = "TypedClass"))
    static TArray<UObject*> UObjectArrayToSubClassArray(TArray<UObject*>& Objects, TSubclassOf<UObject> TypedClass)
    {
        TArray<UObject*> Result;
        UClass* TargetClass = TypedClass.Get();
        if (TargetClass != nullptr)
        {
            Result.Reserve(Objects.Num());
            for (UObject* Object : Objects)
            {
                if (Object != nullptr && Object->IsA(TargetClass))
                {
                    Result.Add(Object);
                }
            }
        }
        return Result;
    }
};

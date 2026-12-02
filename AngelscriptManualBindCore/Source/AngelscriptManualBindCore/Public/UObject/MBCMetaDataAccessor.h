// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/UnrealType.h"
#include "MBCMetaDataAccessor.generated.h"

UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UMBCMetaDataAccessor : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category = "MetaData")
    static FString GetPropertyMetaData(const UObject* Object, const FName& PropertyName, const FName& MetaKey)
    {
#if WITH_METADATA
        if (IsValid(Object) && !PropertyName.IsNone() && !MetaKey.IsNone())
        {
            if (const FProperty* Property = Object->GetClass()->FindPropertyByName(PropertyName))
            {
                return Property->GetMetaData(MetaKey);
            }
        }
#endif
        return FString();
    }
};

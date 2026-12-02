// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "Engine/DeveloperSettings.h"
#include "StructUtils/UserDefinedStruct.h"
#include "CoreExtensionsSettings.generated.h"

USTRUCT()
struct FCoreExtensionsBlueprintMapping
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, Config, Category="Blueprint")
    FString Name;
    UPROPERTY(EditAnywhere, Config, Category="Blueprint")
    TSoftClassPtr<UObject> Asset;
};

USTRUCT()
struct FCoreExtensionsStructMapping
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, Config, Category="Blueprint")
    FString Name;
    UPROPERTY(EditAnywhere, Config, Category="Blueprint")
    TSoftObjectPtr<UUserDefinedStruct> Asset;
};

UCLASS(Config=Engine, defaultconfig, meta=(DisplayName="SoloAS Core Extensions"))
class UCoreExtensionsSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

    UPROPERTY(EditAnywhere, Config, Category="Blueprint", meta=(ConfigRestartRequired=true))
    TArray<FCoreExtensionsBlueprintMapping> BlueprintClasses;
    UPROPERTY(EditAnywhere, Config, Category="Blueprint", meta=(ConfigRestartRequired=true))
    TArray<FCoreExtensionsStructMapping> BlueprintStructs;
};

namespace SoloASCoreExtensions
{
    TArray<FString> ReadBlueprintMappings(bool bStructs);
    TArray<FString> ReadBlueprintDependencies();
}

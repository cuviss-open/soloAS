// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "Engine/DeveloperSettings.h"
#include "AngelscriptAutoBindSettings.generated.h"

UCLASS(Config=EditorPerProjectUserSettings, meta=(DisplayName="AutoBind"))
class UAngelscriptAutoBindSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
    virtual FName GetSectionName() const override { return TEXT("AutoBind"); }
};

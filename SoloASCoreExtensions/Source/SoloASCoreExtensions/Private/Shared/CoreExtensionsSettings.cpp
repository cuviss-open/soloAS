// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Shared/CoreExtensionsSettings.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

namespace SoloASCoreExtensions
{
TArray<FString> ReadBlueprintMappings(bool bStructs)
{
    TArray<FString> Entries;
    const TCHAR* Key = bStructs ? TEXT("BlueprintStructBindings") : TEXT("BlueprintAliases");
    if (!GConfig->GetArray(TEXT("SoloASCoreExtensions"), Key, Entries, GEngineIni) && !bStructs)
        GConfig->GetArray(TEXT("SoloASExtensions"), Key, Entries, GEngineIni);
    const UCoreExtensionsSettings* Settings = GetDefault<UCoreExtensionsSettings>();
    auto Add = [&Entries](const FString& Name, const FString& Path)
    {
        if (Name.IsEmpty() || Path.IsEmpty()) return;
        Entries.RemoveAll([&Name](const FString& Entry)
        {
            FString Existing;
            return FParse::Value(*Entry, TEXT("Name="), Existing) && Existing == Name;
        });
        Entries.Add(FString::Printf(TEXT("(Name=%s,Path=\"%s\")"), *Name, *Path));
    };
    if (bStructs)
        for (const auto& Mapping : Settings->BlueprintStructs) Add(Mapping.Name, Mapping.Asset.ToSoftObjectPath().ToString());
    else
        for (const auto& Mapping : Settings->BlueprintClasses) Add(Mapping.Name, Mapping.Asset.ToSoftObjectPath().ToString());
    return Entries;
}

TArray<FString> ReadBlueprintDependencies()
{
    TArray<FString> Values;
    GConfig->GetArray(TEXT("/Script/AngelscriptCode.AngelscriptSettings"), TEXT("BlueprintDependencies"), Values, GEngineIni);
    for (const auto& Mapping : GetDefault<UCoreExtensionsSettings>()->BlueprintClasses)
        if (!Mapping.Name.IsEmpty() && !Mapping.Asset.IsNull()) Values.AddUnique(Mapping.Name);
    return Values;
}
}

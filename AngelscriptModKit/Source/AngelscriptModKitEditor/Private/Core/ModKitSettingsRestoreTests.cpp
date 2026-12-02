// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Core/FeatureModSettings.h"
#include "Core/ModKitSettings.h"
#include "ISettingsModule.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModKitSettingsRestoreTest,
    "AngelscriptModKit.Editor.Core.SettingsRestore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FModKitSettingsRestoreTest::RunTest(const FString&)
{
    const auto* RuntimePolicy = UModKitSettings::Get();
    const auto* EditorPolicy = UFeatureModSettings::Get();
    AddInfo(FString::Printf(TEXT("Runtime snapshot=%s editor snapshot=%s"),
        *RuntimePolicy->GetPathName(), *EditorPolicy->GetPathName()));
    TestTrue(TEXT("Runtime policy does not occupy the transient CDO name"),
        RuntimePolicy->GetFName() != GetDefault<UModKitSettings>()->GetFName());
    TestTrue(TEXT("Editor policy does not occupy the transient CDO name"),
        EditorPolicy->GetFName() != GetDefault<UFeatureModSettings>()->GetFName());
    auto& Settings = FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings"));
    Settings.ShowViewer(TEXT("Project"), TEXT("SoloAS"), TEXT("ModKitRuntime"));
    Settings.ShowViewer(TEXT("Project"), TEXT("SoloAS"), TEXT("FeatureMods"));
    TestTrue(TEXT("Runtime snapshot survives opening settings"), UModKitSettings::Get() == RuntimePolicy);
    TestTrue(TEXT("Editor snapshot survives opening settings"), UFeatureModSettings::Get() == EditorPolicy);
    return true;
}
#endif

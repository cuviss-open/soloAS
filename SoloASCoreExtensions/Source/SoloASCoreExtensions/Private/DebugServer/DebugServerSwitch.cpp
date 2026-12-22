// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "DebugServer/DebugServerSwitch.h"

#include "AngelscriptCoreExtensionPoints.h"
#include "Misc/ConfigCacheIni.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoloASDebugServerSwitch, Log, All);

namespace SoloASCoreExtensions::DebugServerSwitch
{
namespace
{
// Feature ID registered with CS.Runtime.ExtensionPoints.DebugStartPolicy.
const TCHAR* const FeatureId = TEXT("extensions.debug-server-switch");
FDelegateHandle PolicyHandle;
bool bStartupSetting = true;
bool bStartupSettingRead = false;
}

const TCHAR* SettingsSection()
{
    return TEXT("/Script/SoloASCoreExtensions.CoreExtensionsSettings");
}

const TCHAR* SettingsKey()
{
    return TEXT("bStartAngelscriptDebugServer");
}

bool ReadStartDebugServerSetting()
{
    bool bStart = true;
    if (GConfig) GConfig->GetBool(SettingsSection(), SettingsKey(), bStart, GEngineIni);
    return bStart;
}

bool StartupSetting()
{
    return bStartupSetting;
}

bool ShouldDenyDebugStart(bool bStartDebugServer)
{
    return !bStartDebugServer;
}

void Start()
{
    using namespace AngelscriptCoreExtensionPoints;
    // Leaving the setting on registers nothing, so the default start path and shutdown order are untouched.
    if (!bStartupSettingRead)
    {
        bStartupSetting = ReadStartDebugServerSetting();
        bStartupSettingRead = true;
    }
    if (PolicyHandle.IsValid() || !ShouldDenyDebugStart(bStartupSetting)) return;
    const EDebugPolicyRegistration Result = RegisterDebugStartPolicy([] { return ShouldDenyDebugStart(false); }, PolicyHandle);
    if (Result != EDebugPolicyRegistration::Registered)
    {
        UE_LOG(LogSoloASDebugServerSwitch, Fatal,
            TEXT("%s: the AngelScript debug server is disabled in the project settings, but the decision was already made "
                 "(%s). SoloASCoreExtensions must load before the Angelscript loader module."),
            FeatureId, Result == EDebugPolicyRegistration::TooLate ? TEXT("too late") : TEXT("registration refused"));
        return;
    }
    UE_LOG(LogSoloASDebugServerSwitch, Display,
        TEXT("%s: the AngelScript debug server is disabled by the project setting; restart after changing it."), FeatureId);
}

void Stop()
{
    using namespace AngelscriptCoreExtensionPoints;
    if (!PolicyHandle.IsValid()) return;
    // The deny callback holds no state. If the runtime has not detached the policy yet (Busy), it stays
    // registered until process exit, which is harmless.
    if (UnregisterDebugStartPolicy(PolicyHandle) == ERemoveResult::Removed) PolicyHandle.Reset();
}

bool IsPolicyRegistered()
{
    return PolicyHandle.IsValid();
}
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

namespace SoloASCoreExtensions::DebugServerSwitch
{
// "Start AngelScript Debug Server" in Project Settings > Plugins > SoloAS Core Extensions.
// The setting is read once at startup; changing it needs a restart.
const TCHAR* SettingsSection();
const TCHAR* SettingsKey();
bool ReadStartDebugServerSetting();
// The value Start() read when the module started (true before Start runs). Later edits in the editor
// do not change it, so it is what the runtime was actually told.
bool StartupSetting();

// The runtime starts the server only when no provider denies it; -NoASDebugServer and -NoMessaging still apply.
bool ShouldDenyDebugStart(bool bStartDebugServer);

// Registers the deny policy when the setting is off. Must run before the Angelscript loader module starts.
void Start();
void Stop();
bool IsPolicyRegistered();
}

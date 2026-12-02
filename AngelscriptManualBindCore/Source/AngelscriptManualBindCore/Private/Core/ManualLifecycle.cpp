// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreAdapter.h"
#include "UObject/Bind_FProperty.h"
namespace AngelscriptAutoBind::Manual
{
void InstallProjectManualBindings() { RegisterPostFoundationPassCallback(&RegisterBind_FPropertyDeferred); }
void UninstallProjectManualBindings() { UnregisterPostFoundationPassCallback(&RegisterBind_FPropertyDeferred); }
}

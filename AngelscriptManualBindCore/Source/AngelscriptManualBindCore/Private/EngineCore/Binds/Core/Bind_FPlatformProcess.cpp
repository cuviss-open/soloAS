// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The Runtime's own Bind_FPlatformProcess.cpp does not bind Sleep/SleepNoStats.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FPlatformProcess_Addon((int32)FAngelscriptBinds::EOrder::Late, []
{
	FAngelscriptBinds::FNamespace ns("FPlatformProcess");

	FAngelscriptBinds::BindGlobalFunction("void Sleep(float32 Seconds)", [](float Seconds) { FPlatformProcess::Sleep(Seconds); });
	FAngelscriptBinds::BindGlobalFunction("void SleepNoStats(float32 Seconds)", [](float Seconds) { FPlatformProcess::SleepNoStats(Seconds); });
});

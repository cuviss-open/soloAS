// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "CoreMinimal.h"
#include "AngelscriptCoreAdmission.h"
class asITypeInfo;
class asIScriptGeneric;
namespace AngelscriptAutoBind::Foundation
{
void RegisterNativeDelegateProviderType(asITypeInfo* Type, int32 Kind);
void StartNativeDelegateProvider();
AngelscriptCoreExtensionPoints::ERemoveResult StopNativeDelegateProvider();
void FinishNativeDelegateProviderShutdown();
void RemoveNativeLambdaHandle(asIScriptGeneric* Generic);
}

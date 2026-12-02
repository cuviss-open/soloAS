// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreAdapter.h"

namespace AngelscriptAutoBind::Direct
{
	ANGELSCRIPTMANUALBINDCORE_API FAdapterProbeResult ProbeGameplayTags(const FAdapterBindingRequest& Request);
	ANGELSCRIPTMANUALBINDCORE_API bool RegisterGameplayTags(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason);
	ANGELSCRIPTMANUALBINDCORE_API bool RecordGeneratedDirectProvenance(const FString& ScriptQualifiedName, int32 FunctionId);
	ANGELSCRIPTMANUALBINDCORE_API const TMap<FString, FString>& GetGameplayTagsProvenanceLedger();
}

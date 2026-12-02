// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreAdapter.h"

namespace AngelscriptAutoBind::Direct
{
	ANGELSCRIPTMANUALBINDCORE_API FAdapterProbeResult ProbeAssetRegistry(const FAdapterBindingRequest& Request);
	ANGELSCRIPTMANUALBINDCORE_API bool RegisterAssetRegistry(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason);
	ANGELSCRIPTMANUALBINDCORE_API const TMap<FString, FString>& GetAssetRegistryProvenanceLedger();
}

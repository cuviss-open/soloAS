// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreAdapter.h"

namespace AngelscriptAutoBind::Direct
{
	ANGELSCRIPTENHANCEDINPUTBINDINGS_API void BindEnhancedInputCurated();
	ANGELSCRIPTENHANCEDINPUTBINDINGS_API FAdapterProbeResult ProbeEnhancedInput(const FAdapterBindingRequest& Request);
	ANGELSCRIPTENHANCEDINPUTBINDINGS_API bool RegisterEnhancedInput(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason);
	ANGELSCRIPTENHANCEDINPUTBINDINGS_API const TMap<FString, FString>& GetEnhancedInputProvenanceLedger();
}

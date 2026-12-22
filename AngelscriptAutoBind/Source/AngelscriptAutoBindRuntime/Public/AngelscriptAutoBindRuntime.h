// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class asIScriptFunction;

namespace AngelscriptAutoBind
{
	// Provenance for generated native registrations in the main VM, not for script functions.
	ANGELSCRIPTAUTOBINDRUNTIME_API void RecordCppFunctionIdentity(const asIScriptFunction* Function,
		const TCHAR* Identity, bool bDynamic = false);
	ANGELSCRIPTAUTOBINDRUNTIME_API bool TryGetCppFunctionIdentity(const asIScriptFunction* Function,
		FString& OutIdentity, bool& bOutDynamic);
}
#endif

namespace AngelscriptAutoBind::Manual
{
	struct FManualHealth
	{
		bool bModuleLoaded = false;
		int32 RegisteredBatchCount = 0;
		FString Diagnostic;
	};

	ANGELSCRIPTAUTOBINDRUNTIME_API const FManualHealth& GetManualHealth();
	ANGELSCRIPTAUTOBINDRUNTIME_API void InitializeManualBootstrap();
}

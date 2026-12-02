// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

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

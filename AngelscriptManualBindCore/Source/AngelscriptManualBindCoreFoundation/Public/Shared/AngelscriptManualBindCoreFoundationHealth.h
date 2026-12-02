// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind::Foundation
{
	/** Stable ABI contract version for the Foundation bootstrap surface. */
	inline constexpr uint32 FoundationContractVersion = 1;
	inline constexpr uint32 FoundationAngelscriptVersion = 23300;
	inline constexpr uint32 FoundationObjectTypeSize = 728;
	inline constexpr uint32 FoundationObjectTypeAlignment = 8;

	/** Runtime health for the Foundation module and its locked SDK contract. */
	struct FFoundationHealth
	{
		uint32 ContractVersion = FoundationContractVersion;
		uint32 AngelscriptVersion = FoundationAngelscriptVersion;
		uint32 ObjectTypeSize = FoundationObjectTypeSize;
		uint32 ObjectTypeAlignment = FoundationObjectTypeAlignment;
		bool bBootstrapLoaded = false;
		bool bContractAccepted = false;
		/** True once Foundation has claimed the sole AS registration point. */
		bool bRegistersBindings = false;
		FString Diagnostic;
	};

	/** Returns the stable, process-lifetime bootstrap health record. */
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API const FFoundationHealth& GetFoundationHealth();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void MarkFoundationBindingsOwned();
}

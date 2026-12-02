// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreRegistry.h"

namespace AngelscriptAutoBind
{
	/** Submits generated binding shards; the Core callback performs registration. */
	ANGELSCRIPTAUTOBINDGENERATED_API void RegisterGeneratedBindings();
	/** Returns the deterministic GameplayTags shard without performing Runtime registration. */
	ANGELSCRIPTAUTOBINDGENERATED_API TArray<FAutoBindPlanEntry> GetGeneratedGameplayTagsPlanEntries(
		const FString& GeneratedCommentTag
	);
	/** Returns the deterministic AssetRegistry shard without Runtime side effects. */
	ANGELSCRIPTAUTOBINDGENERATED_API TArray<FAutoBindPlanEntry> GetGeneratedAssetRegistryPlanEntries(
		const FString& GeneratedCommentTag
	);
	/** Returns the manifest-derived EnhancedInput call-surface shard. */
	ANGELSCRIPTAUTOBINDGENERATED_API TArray<FAutoBindPlanEntry> GetGeneratedEnhancedInputPlanEntries(
		const FString& GeneratedCommentTag
	);

#if defined(ASAB_TARGET_DATA_ENABLED) && ASAB_TARGET_DATA_ENABLED && WITH_DEV_AUTOMATION_TESTS
	namespace Generated::TargetData
	{
		/** Resets the last successful AS ToShared callback address for the Generated test. */
		ANGELSCRIPTAUTOBINDGENERATED_API void ResetLastToSharedCallbackAddressForTesting();
		/** Reads the last successful AS ToShared callback address for the Generated test. */
		ANGELSCRIPTAUTOBINDGENERATED_API void* GetLastToSharedCallbackAddressForTesting();
	}
#endif
}

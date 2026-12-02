// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindGenerated.h"

#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreRegistry.h"

// AutoBindBuildTool materializes this target's shard into the ignored
// Generated source directory during the descriptor PreBuildStep. Keeping the
// dispatcher under the module's ordinary Private include root means UBT does
// not need to snapshot a prebuild-only Intermediate directory.
#include "Generated/AutoBindGeneratedShards.inl"

namespace AngelscriptAutoBind::Generated::AnimInstance
{
	bool SubmitAnimInstanceBinding(FString& OutReason);
}

#if defined(ASAB_TARGET_DATA_ENABLED) && ASAB_TARGET_DATA_ENABLED
namespace AngelscriptAutoBind::Generated::GameplayAbility
{
	bool SubmitAbilityBinding(FString& OutReason);
}
namespace AngelscriptAutoBind::Generated::TargetData
{
	bool SubmitBinding(FString& OutReason);
}
#endif

#if defined(ASAB_GAMEPLAY_EFFECT_ENABLED) && ASAB_GAMEPLAY_EFFECT_ENABLED
namespace AngelscriptAutoBind::Generated::GameplayEffect
{
	bool SubmitBinding(uint64 Epoch, FString& OutReason);
}
#endif

#if defined(ASAB_ENHANCED_PLAYER_INPUT_BRIDGE_ENABLED) && ASAB_ENHANCED_PLAYER_INPUT_BRIDGE_ENABLED
namespace AngelscriptAutoBind::Generated::EnhancedInput
{
	bool SubmitPlayerInputBinding(FString& OutReason);
}
#endif

#if defined(ASAB_ENHANCED_INPUT_USER_SETTINGS_BRIDGE_ENABLED) && ASAB_ENHANCED_INPUT_USER_SETTINGS_BRIDGE_ENABLED
namespace AngelscriptAutoBind::Generated::EnhancedInput
{
	bool SubmitUserSettingsBinding(FString& OutReason);
}
#endif

namespace AngelscriptAutoBind
{
	void RegisterGeneratedBindings()
	{
		// A disabled installation must not turn an empty/missing generated tag
		// into a plan-submission failure. Core will also short-circuit the late
		// callback before any Adapter probe.
		if (!FAutoBindRegistry::Get().IsEnabled())
		{
			if (FAutoBindPlanRegistry::Get().GetState() == EAutoBindPlanState::Collecting
				|| FAutoBindPlanRegistry::Get().GetState() == EAutoBindPlanState::Frozen)
			{
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Succeeded);
			}
			return;
		}
#if defined(ASAB_TARGET_DATA_ENABLED) && ASAB_TARGET_DATA_ENABLED
		if (FAutoBindRegistry::Get().GetModuleMode(FName(TEXT("GameplayAbilityTargetData"))) == EAutoBindModuleMode::Direct)
		{
			FString Reason;
			if (!Generated::GameplayAbility::SubmitAbilityBinding(Reason))
			{
				UE_LOG(LogTemp, Error, TEXT("AutoBind Ability descriptor submission failed: %s"), *Reason);
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Failed);
				return;
			}
		}
#endif
		if (FAutoBindRegistry::Get().GetModuleMode(FName(TEXT("Engine"))) == EAutoBindModuleMode::Direct)
		{
			FString AnimInstanceReason;
			if (!Generated::AnimInstance::SubmitAnimInstanceBinding(AnimInstanceReason))
			{
				UE_LOG(LogTemp, Error, TEXT("AngelscriptAutoBind Generated AnimInstance descriptor submission failed closed: %s"), *AnimInstanceReason);
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Failed);
				return;
			}
		}
		// Shards only submit claims. The single Adapter callback performs the
		// runtime probes and the eventual side-effecting sink execution.
		const bool bGameplayTagsSubmitted = FAutoBindPlanRegistry::Get().SubmitPlanEntries(
			GetGeneratedGameplayTagsPlanEntries(FAutoBindRegistry::Get().GetGeneratedCommentTag()));
		if (!bGameplayTagsSubmitted)
		{
			UE_LOG(LogTemp, Error, TEXT("AngelscriptAutoBind Generated GameplayTags plan submission failed closed"));
		}
		// Stable shard submission order is intentional. Entry dependencies still
		// determine executable order during Core preflight.
		const bool bAssetRegistrySubmitted = FAutoBindPlanRegistry::Get().SubmitPlanEntries(
			GetGeneratedAssetRegistryPlanEntries(FAutoBindRegistry::Get().GetGeneratedCommentTag()));
		if (!bAssetRegistrySubmitted)
		{
			UE_LOG(LogTemp, Error, TEXT("AngelscriptAutoBind Generated AssetRegistry plan submission failed closed"));
		}
		const bool bEnhancedInputSubmitted = FAutoBindPlanRegistry::Get().SubmitPlanEntries(
			GetGeneratedEnhancedInputPlanEntries(FAutoBindRegistry::Get().GetGeneratedCommentTag()));
		if (!bEnhancedInputSubmitted)
		{
			UE_LOG(LogTemp, Error, TEXT("AngelscriptAutoBind Generated EnhancedInput plan submission failed closed"));
		}

#if defined(ASAB_ENHANCED_PLAYER_INPUT_BRIDGE_ENABLED) && ASAB_ENHANCED_PLAYER_INPUT_BRIDGE_ENABLED
		if (FAutoBindRegistry::Get().GetModuleMode(FName(TEXT("EnhancedInput"))) == EAutoBindModuleMode::Direct)
		{
			FString EnhancedInputReason;
			if (!Generated::EnhancedInput::SubmitPlayerInputBinding(EnhancedInputReason))
			{
				UE_LOG(
					LogTemp,
					Error,
					TEXT("AngelscriptAutoBind Generated EnhancedInput descriptor submission failed closed: %s"),
					*EnhancedInputReason);
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Failed);
				return;
			}
		}
#endif

#if defined(ASAB_ENHANCED_INPUT_USER_SETTINGS_BRIDGE_ENABLED) && ASAB_ENHANCED_INPUT_USER_SETTINGS_BRIDGE_ENABLED
		if (FAutoBindRegistry::Get().GetModuleMode(FName(TEXT("EnhancedInput"))) == EAutoBindModuleMode::Direct)
		{
			FString EnhancedInputUserSettingsReason;
			if (!Generated::EnhancedInput::SubmitUserSettingsBinding(EnhancedInputUserSettingsReason))
			{
				UE_LOG(
					LogTemp,
					Error,
					TEXT("AngelscriptAutoBind Generated EnhancedInput UserSettings descriptor submission failed closed: %s"),
					*EnhancedInputUserSettingsReason);
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Failed);
				return;
			}
		}
#endif

#if defined(ASAB_TARGET_DATA_ENABLED) && ASAB_TARGET_DATA_ENABLED
		if (FAutoBindRegistry::Get().GetModuleMode(
			FName(TEXT("GameplayAbilityTargetData"))) == EAutoBindModuleMode::Direct)
		{
			FString TargetDataReason;
			UE_LOG(
				LogTemp,
				Display,
				TEXT("AngelscriptAutoBind Generated TargetData descriptor submission attempted"));
			if (!Generated::TargetData::SubmitBinding(TargetDataReason))
			{
				UE_LOG(
					LogTemp,
					Error,
					TEXT("AngelscriptAutoBind Generated TargetData descriptor submission failed closed: %s"),
					*TargetDataReason);
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Failed);
				return;
			}
			UE_LOG(
				LogTemp,
				Display,
				TEXT("AngelscriptAutoBind Generated TargetData descriptor submission accepted"));
		}
#endif

#if defined(ASAB_GAMEPLAY_EFFECT_ENABLED) && ASAB_GAMEPLAY_EFFECT_ENABLED
		if (FAutoBindRegistry::Get().GetModuleMode(FName(TEXT("GameplayEffectFindComponent"))) == EAutoBindModuleMode::Direct)
		{
			FString GameplayEffectReason;
			if (!Generated::GameplayEffect::SubmitBinding(
				GetNextGeneratedMethodEpoch(), GameplayEffectReason))
			{
				UE_LOG(LogTemp, Error, TEXT("AngelscriptAutoBind Generated GameplayEffect descriptor submission failed closed: %s"), *GameplayEffectReason);
				FAutoBindPlanRegistry::Get().SetState(EAutoBindPlanState::Failed);
				return;
			}
		}
#endif

	}
}

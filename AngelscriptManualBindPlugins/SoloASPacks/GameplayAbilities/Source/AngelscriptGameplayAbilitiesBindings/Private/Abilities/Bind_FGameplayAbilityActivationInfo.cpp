// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// FGameplayAbilityActivationInfo is USTRUCT(BlueprintType) and auto-registers.
// FPredictionKey is USTRUCT() without BlueprintType and without BlueprintVisible
// properties, so the Runtime reflection pass skips it; force-bind it the same
// way the origin force-bound other GAS structs, so the prediction-key-taking
// signatures here and in Bind_FScopedPredictionWindow resolve.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "GameplayPrediction.h"
#include "GameplayAbilitySpec.h"

#if WITH_METADATA
AS_FORCE_LINK const FAngelscriptBinds::FBind ForceBoundUScriptStruct_FPredictionKey((int32)FAngelscriptBinds::EOrder::Early - 1, []
{
	if (UScriptStruct* Struct = FPredictionKey::StaticStruct())
	{
		Struct->SetMetaData(TEXT("ForceAngelscriptBind"), TEXT(""));
	}
});
#endif

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FGameplayAbilityActivationInfoAddon(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 3000, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FGameplayAbilityActivationInfo");

	ThisBind.Method("const FPredictionKey& GetActivationPredictionKey() const", [](const FGameplayAbilityActivationInfo& ThisStruct) -> const FPredictionKey&
	{
		return ThisStruct.GetActivationPredictionKey();
	});

	ThisBind.Method("void SetPredicting(const FPredictionKey PredictionKey)", [](FGameplayAbilityActivationInfo& ThisStruct, const FPredictionKey PredictionKey) -> void
	{
		return ThisStruct.SetPredicting(PredictionKey);
	});

	ThisBind.Method("void ServerSetActivationPredictionKey(const FPredictionKey PredictionKey)", [](FGameplayAbilityActivationInfo& ThisStruct, const FPredictionKey PredictionKey) -> void
	{
		return ThisStruct.ServerSetActivationPredictionKey(PredictionKey);
	});
});

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Scope: B8e execution-calculation capture-list compatibility (ledger 172).
// The constructor retains the origin behavior through the shared one-shot
// property-write helper.

#include "SoloGameplayEffectExecutionCalculation.h"

#include "Shared/PropertyWriteOnce.h"

USoloGameplayEffectExecutionCalculation::USoloGameplayEffectExecutionCalculation(
	const FObjectInitializer& ObjectInitializer)
		:Super(ObjectInitializer)
{
	MakePropertyWritableOnce(UGameplayEffectCalculation::StaticClass(), FName("RelevantAttributesToCapture"));
}

void USoloGameplayEffectExecutionCalculation::AddRelevantAttributeToCapture(
	const FGameplayEffectAttributeCaptureDefinition& CaptureDefinition)
{
	RelevantAttributesToCapture.Add(CaptureDefinition);
}

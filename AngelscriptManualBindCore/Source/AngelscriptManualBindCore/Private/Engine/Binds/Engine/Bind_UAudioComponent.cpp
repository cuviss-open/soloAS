// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// keep-with-fix: the origin GetInstanceParameters lambda declared an
// "TArray<FAudioParameter>&" return but had no return statement, so AS
// callers received a dangling reference (undefined behavior). The migration
// returns the array by value; the AS-visible name GetInstanceParameters is
// unchanged (plan section 5.1).
// FAudioParameter is a USTRUCT(BlueprintType) from the engine AudioExtensions
// module and is registered by the Runtime reflection pass, so the manual
// bind can reference it directly in declaration strings.
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Components/AudioComponent.h"
#include "AudioParameter.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UAudioComponent(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1110, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UAudioComponent");
	ThisBind.Method("void ResetParameters()", [](UAudioComponent* Object) { Object->ResetParameters(); });
	ThisBind.Method("void SetTriggerParameter(FName InName)", [](UAudioComponent* Object, FName InName) { Object->SetTriggerParameter(InName); });
	ThisBind.Method("void SetBoolArrayParameter(FName InName, const TArray<bool>& InValue)", [](UAudioComponent* Object, FName InName, const TArray<bool>& InValue) { Object->SetBoolArrayParameter(InName, InValue); });
	ThisBind.Method("void SetIntArrayParameter(FName InName, const TArray<int32>& InValue)", [](UAudioComponent* Object, FName InName, const TArray<int32>& InValue) { Object->SetIntArrayParameter(InName, InValue); });
	ThisBind.Method("void SetFloatArrayParameter(FName InName, const TArray<float32>& InValue)", [](UAudioComponent* Object, FName InName, const TArray<float>& InValue) { Object->SetFloatArrayParameter(InName, InValue); });
	ThisBind.Method("void SetStringParameter(FName InName, const FString& InValue)", [](UAudioComponent* Object, FName InName, const FString& InValue) { Object->SetStringParameter(InName, InValue); });
	ThisBind.Method("void SetStringArrayParameter(FName InName, const TArray<FString>& InValue)", [](UAudioComponent* Object, FName InName, const TArray<FString>& InValue) { Object->SetStringArrayParameter(InName, InValue); });
	ThisBind.Method("void SetObjectParameter(FName InName, UObject InValue)", [](UAudioComponent* Object, FName InName, UObject* InValue) { Object->SetObjectParameter(InName, InValue); });
	ThisBind.Method("void SetObjectArrayParameter(FName InName, const TArray<UObject>& InValue)", [](UAudioComponent* Object, FName InName, const TArray<UObject*>& InValue) { Object->SetObjectArrayParameter(InName, InValue); });
	ThisBind.Method("uint64 GetInstanceOwnerID() const", [](const UAudioComponent* Object) { return Object->GetInstanceOwnerID(); });
	ThisBind.Method("USoundBase GetSound()", [](UAudioComponent* Object) { return Object->GetSound(); });
	ThisBind.Method("bool GetDisableParameterUpdatesWhilePlaying() const", [](const UAudioComponent* Object) { return Object->GetDisableParameterUpdatesWhilePlaying(); });

	ThisBind.Method("TArray<FAudioParameter> GetInstanceParameters()", [](UAudioComponent* Object) -> TArray<FAudioParameter>
	{
		return Object->GetInstanceParameters();
	});
	SCRIPT_BIND_DOCUMENTATION("Returns the Game Thread copy of the instance parameters");

	ThisBind.Method("void SetParameters_Blueprint(const TArray<FAudioParameter>& InParameters)", [](UAudioComponent* Object, const TArray<FAudioParameter>& InParameters)
	{
		Object->SetParameters_Blueprint(InParameters);
	});
	SCRIPT_BIND_DOCUMENTATION("Sets an array of parameters as a batch");
});

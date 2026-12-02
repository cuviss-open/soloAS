// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CS.AngelscriptAutoBind.Generated
// ASAB_GENERATED_OWNER=UAnimInstance
// ASAB_GENERATED_VERSION=stable-uht-bootstrap-v1
#pragma once
#include "Runtime/Launch/Resources/Version.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimTypes.h"
#include "AngelscriptAutoBindTargetRegistration.h"
#include "UAnimInstance_Bridge.generated.h"

UCLASS(Blueprintable)
class ANGELSCRIPTMANUALBINDCORE_API UAnimInstance_Bridge : public UAnimInstance
{
    GENERATED_BODY()
public:
	virtual void BeginDestroy() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	void NativeUpdateAnimation_Bridge(float DeltaSeconds);
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	void NativeUpdateAnimation_Super(float DeltaSeconds);
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool RegisterGeneratedScalarUpdateCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool StopGeneratedScalarUpdateCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool AreGeneratedScalarUpdateCallbacksDrained() const;
// SOLOAS-COMPAT-BEGIN(>=5.8) [id: CS.Compatibility.ManualBindCore.UAnimInstance_Bridge.HeaderVersionGuard1]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8)
	virtual void NativeFinalizeAnimation(bool bWasEvaluated) override;
#else
	void NativeFinalizeAnimation(bool bWasEvaluated);
#endif
// SOLOAS-COMPAT-END
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	void NativeFinalizeAnimation_Bridge(bool bWasEvaluated);
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	void NativeFinalizeAnimation_Super(bool bWasEvaluated);
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool RegisterGeneratedScalarFinalizeCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool StopGeneratedScalarFinalizeCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool AreGeneratedScalarFinalizeCallbacksDrained() const;
	virtual int32 GetLODLevel() const override;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	int32 GetLODLevel_Bridge() const;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	int32 GetLODLevel_Super() const;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool RegisterGeneratedLODCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool StopGeneratedLODCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool AreGeneratedLODCallbacksDrained() const;
	virtual APawn* TryGetPawnOwner() const override;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	APawn* TryGetPawnOwner_Bridge() const;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	APawn* TryGetPawnOwner_Super() const;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool RegisterGeneratedPawnCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool StopGeneratedPawnCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool AreGeneratedPawnCallbacksDrained() const;
	virtual bool HandleNotify(const FAnimNotifyEvent& AnimNotifyEvent) override;
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool HandleNotify_Bridge(const FAnimNotifyEvent& AnimNotifyEvent);
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool HandleNotify_Super(const FAnimNotifyEvent& AnimNotifyEvent);
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool RegisterGeneratedNotifyCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool StopGeneratedNotifyCallbacks();
	UFUNCTION(BlueprintCallable, Category = "Angelscript AutoBind")
	bool AreGeneratedNotifyCallbacksDrained() const;

#if WITH_DEV_AUTOMATION_TESTS
    int32 ScalarUpdateBridgeEntryCount = 0;
    int32 ScalarUpdateNativeFallbackCount = 0;
    int32 ScalarUpdateQualifiedSuperEntryCount = 0;
    int32 ScalarFinalizeBridgeEntryCount = 0;
    int32 ScalarFinalizeNativeFallbackCount = 0;
    int32 ScalarFinalizeQualifiedSuperEntryCount = 0;
#endif
private:
	AngelscriptAutoBind::FAutoBindTargetRegistration ScalarUpdateRegistration;
	bool bScalarUpdateAdmissionStopped = false;
	AngelscriptAutoBind::FAutoBindTargetRegistration ScalarFinalizeRegistration;
	bool bScalarFinalizeAdmissionStopped = false;
	AngelscriptAutoBind::FAutoBindTargetRegistration LODRegistration;
	bool bLODAdmissionStopped = false;
	AngelscriptAutoBind::FAutoBindTargetRegistration PawnRegistration;
	bool bPawnAdmissionStopped = false;
	AngelscriptAutoBind::FAutoBindTargetRegistration NotifyRegistration;
	bool bNotifyAdmissionStopped = false;
};

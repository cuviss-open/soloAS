// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The origin expanded MULTICAST_DELEGATE_REAL_BIND_TwoParams from its own
// delegate helper header. That expansion is written out here against the
// Manual plain-struct helpers instead; the AS-visible type name
// (FAbilityTargetDataSetDelegateReal, an alias of the original native
// multicast delegate) and every method signature match the origin REAL form.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/SoloAbilitySystemComponentMixinLibrary.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayTagBase.h"
#include "GameplayEffect.h"

#include "Shared/ManualBindHelpers.h"

using FAbilityTargetDataSetDelegateReal = FAbilityTargetDataSetDelegate;

MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FAbilityTargetDataSetDelegateReal, "C++ native multicast delegate")

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FAbilityTargetDataSetDelegateReal_Late(
	static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 10000, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FAbilityTargetDataSetDelegateReal");

	ThisBind.Constructor("void f()", [](FAbilityTargetDataSetDelegateReal* Address)
	{
		new(Address) FAbilityTargetDataSetDelegateReal();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FAbilityTargetDataSetDelegateReal");

	ThisBind.Method("void Broadcast(const FGameplayAbilityTargetDataHandle& DataHandle, FGameplayTag Tag) const",
		METHOD_NOJIT(FAbilityTargetDataSetDelegateReal, Broadcast));
	SCRIPT_BIND_DOCUMENTATION("Execute If Bound")

	ThisBind.Method("FAbilityTargetDataSetDelegateReal& opAssign(const FAbilityTargetDataSetDelegateReal& Other)",
		[](FAbilityTargetDataSetDelegateReal* Address, const FAbilityTargetDataSetDelegateReal& Other) -> FAbilityTargetDataSetDelegateReal*
	{
		*Address = Other;
		return Address;
	});
	SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(ThisBind, "FAbilityTargetDataSetDelegateReal");

	ThisBind.Method("FDelegateHandle AddUFunction(UObject InUserObject, const FName& InFunctionName)",
		[](FAbilityTargetDataSetDelegateReal& ThisStruct, UObject* InUserObject, const FName& InFunctionName)
	{
		return ThisStruct.AddUFunction(InUserObject, InFunctionName);
	});
	SCRIPT_BIND_DOCUMENTATION("Bind a UFunction and return a FDelegateHandle.")

	ThisBind.Method("void Clear()", [](FAbilityTargetDataSetDelegateReal& ThisStruct)
	{
		ThisStruct.Clear();
	});
	SCRIPT_BIND_DOCUMENTATION("Removes all functions from this delegate's invocation list.")

	ThisBind.Method("void RemoveAll(const UObject InObject) const", [](FAbilityTargetDataSetDelegateReal& ThisStruct, const UObject* InObject)
	{
		ThisStruct.RemoveAll(InObject);
	});
	SCRIPT_BIND_DOCUMENTATION("Removes all functions from this multi-cast delegate's invocation list that are bound to the specified UserObject. Note that the order of the delegates may not be preserved!")

	ThisBind.Method("void Remove(const FDelegateHandle& InDelegateHandle) const", [](FAbilityTargetDataSetDelegateReal& ThisStruct, const FDelegateHandle& InDelegateHandle)
	{
		ThisStruct.Remove(InDelegateHandle);
	});
	SCRIPT_BIND_DOCUMENTATION(" Removes a delegate instance from this multi-cast delegate's invocation list (performance is O(N)). Note that the order of the delegate instances may not be preserved")

	ThisBind.Method("bool IsBound() const", [](FAbilityTargetDataSetDelegateReal& ThisStruct)
	{
		return ThisStruct.IsBound();
	});
	SCRIPT_BIND_DOCUMENTATION("Checks to see if any functions are bound to this multi-cast delegate.")

	ThisBind.Method("bool IsBoundToObject(const UObject InObject) const", [](FAbilityTargetDataSetDelegateReal& ThisStruct, const UObject* InObject)
	{
		return ThisStruct.IsBoundToObject(InObject);
	});
	SCRIPT_BIND_DOCUMENTATION("Checks to see if any functions are bound to the given user object.")
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_UAbilitySystemComponentAddon(
	static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 3000, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(
		"UAbilitySystemComponent");

	ThisBind.Method("FDelegateHandle RegisterGameplayTagEvent(FGameplayTag Tag, const FOnGameplayEffectTagCountChanged_Dynamic& InDelegate, EGameplayTagEventType EventType = EGameplayTagEventType::NewOrRemoved)",
		[](UAbilitySystemComponent* This, FGameplayTag Tag, const FOnGameplayEffectTagCountChanged_Dynamic& InDelegate, EGameplayTagEventType::Type EventType)
		{
			if (!This || !Tag.IsValid() || !InDelegate.IsBound())
			{
				UE_LOG(LogTemp, Verbose, TEXT("Invalid parameters for BP_RegisterGameplayTagEvent"));
				return FDelegateHandle();
			}
			return This->RegisterGameplayTagEvent(Tag, EventType).AddLambda([InDelegate](const FGameplayTag& InTag, int32 NewCount)
			{
				InDelegate.ExecuteIfBound(InTag, NewCount);
			});
		});
	ThisBind.Method("bool UnregisterGameplayTagEvent(FGameplayTag Tag, FDelegateHandle DelegateHandle, EGameplayTagEventType EventType = EGameplayTagEventType::NewOrRemoved)",
		[](UAbilitySystemComponent* This, FGameplayTag Tag, FDelegateHandle DelegateHandle, EGameplayTagEventType::Type EventType)
		{
			if (!This || !Tag.IsValid() || !DelegateHandle.IsValid())
				return false;
			return This->UnregisterGameplayTagEvent(DelegateHandle, Tag, EventType);
		});
	ThisBind.Method("FDelegateHandle RegisterAndCallGameplayTagEvent(FGameplayTag Tag, const FOnGameplayEffectTagCountChanged_Dynamic& InDelegate, EGameplayTagEventType EventType = EGameplayTagEventType::NewOrRemoved)",
		[](UAbilitySystemComponent* This, FGameplayTag Tag, const FOnGameplayEffectTagCountChanged_Dynamic& InDelegate, EGameplayTagEventType::Type EventType)
		{
			if (!This || !Tag.IsValid() || !InDelegate.IsBound())
			{
				UE_LOG(LogTemp, Verbose, TEXT("Invalid parameters for BP_RegisterAndCallGameplayTagEvent"));
				return FDelegateHandle();
			}
			FOnGameplayEffectTagCountChanged::FDelegate Delegate;
			Delegate.BindLambda([InDelegate](const FGameplayTag& InTag, int32 NewCount)
			{
				InDelegate.ExecuteIfBound(InTag, NewCount);
			});
			return This->RegisterAndCallGameplayTagEvent(Tag, Delegate, EventType);
		});

	ThisBind.Property("FPredictionKey	ScopedPredictionKey",
	                  &UAbilitySystemComponent::ScopedPredictionKey);

	ThisBind.Method(
		"void ConfirmAbilityTargetData(const FGameplayAbilitySpecHandle AbilityHandle, const FPredictionKey AbilityOriginalPredictionKey, const FGameplayAbilityTargetDataHandle& TargetData, const FGameplayTag& ApplicationTag)",
		METHODPR_TRIVIAL(void, UAbilitySystemComponent, ConfirmAbilityTargetData,
		                 (FGameplayAbilitySpecHandle AbilityHandle, FPredictionKey
			                 AbilityOriginalPredictionKey, const
			                 FGameplayAbilityTargetDataHandle& TargetData, const
			                 FGameplayTag& ApplicationTag)));

	ThisBind.Method(
		"void CancelAbilityTargetData(const FGameplayAbilitySpecHandle AbilityHandle, const FPredictionKey AbilityOriginalPredictionKey)",
		METHODPR_TRIVIAL(void, UAbilitySystemComponent, CancelAbilityTargetData,
		                 (FGameplayAbilitySpecHandle AbilityHandle, FPredictionKey
			                 AbilityOriginalPredictionKey)));

	ThisBind.Method(
		"void ConsumeAllReplicatedData(const FGameplayAbilitySpecHandle AbilityHandle,const FPredictionKey AbilityOriginalPredictionKey)",
		METHODPR_TRIVIAL(void, UAbilitySystemComponent, ConsumeAllReplicatedData,
		                 (FGameplayAbilitySpecHandle AbilityHandle, FPredictionKey
			                 AbilityOriginalPredictionKey)));

	ThisBind.Method(
		"void ConsumeClientReplicatedTargetData(const FGameplayAbilitySpecHandle AbilityHandle,const FPredictionKey AbilityOriginalPredictionKey)",
		[](UAbilitySystemComponent* This, const FGameplayAbilitySpecHandle AbilityHandle,
		   const FPredictionKey AbilityOriginalPredictionKey)
		{
			This->ConsumeClientReplicatedTargetData(AbilityHandle,
			                                        AbilityOriginalPredictionKey);
		});

	ThisBind.Method(
		"void ConsumeGenericReplicatedEvent(const EAbilityGenericReplicatedEvent EventType, const FGameplayAbilitySpecHandle AbilityHandle, const FPredictionKey AbilityOriginalPredictionKey)",
		[](UAbilitySystemComponent* This,
		   const EAbilityGenericReplicatedEvent::Type EventType,
		   const FGameplayAbilitySpecHandle AbilityHandle,
		   const FPredictionKey AbilityOriginalPredictionKey)
		{
			This->ConsumeGenericReplicatedEvent(EventType, AbilityHandle,
			                                    AbilityOriginalPredictionKey);
		});

	ThisBind.Method(
		"void CallServerSetReplicatedTargetData(const FGameplayAbilitySpecHandle AbilityHandle, const FPredictionKey AbilityOriginalPredictionKey, const FGameplayAbilityTargetDataHandle& ReplicatedTargetDataHandle, const FGameplayTag ApplicationTag, const FPredictionKey CurrentPredictionKey)",
		[](UAbilitySystemComponent* This, const FGameplayAbilitySpecHandle AbilityHandle,
		   const FPredictionKey AbilityOriginalPredictionKey,
		   const FGameplayAbilityTargetDataHandle& ReplicatedTargetDataHandle,
		   const FGameplayTag ApplicationTag, const FPredictionKey CurrentPredictionKey)
		{
			This->CallServerSetReplicatedTargetData(AbilityHandle,
			                                        AbilityOriginalPredictionKey,
			                                        ReplicatedTargetDataHandle,
			                                        ApplicationTag, CurrentPredictionKey);
		});

	ThisBind.Method(
		"void CallServerTryActivateAbility(const FGameplayAbilitySpecHandle AbilityToActivate, const bool InputPressed, const FPredictionKey PredictionKey)",
		[](UAbilitySystemComponent* This,
		   const FGameplayAbilitySpecHandle AbilityToActivate, const bool InputPressed,
		   const FPredictionKey PredictionKey)
		{
			This->CallServerTryActivateAbility(AbilityToActivate, InputPressed,
			                                   PredictionKey);
		});

	ThisBind.Method(
		"void CallServerEndAbility(const FGameplayAbilitySpecHandle AbilityToEnd, const FGameplayAbilityActivationInfo ActivationInfo, const FPredictionKey PredictionKey)",
		[](UAbilitySystemComponent* This, const FGameplayAbilitySpecHandle AbilityToEnd,
		   const FGameplayAbilityActivationInfo& ActivationInfo,
		   const FPredictionKey PredictionKey)
		{
			This->CallServerEndAbility(AbilityToEnd, ActivationInfo, PredictionKey);
		});

	ThisBind.Method(
		"FAbilityTargetDataSetDelegateReal& AbilityTargetDataSetDelegate(const FGameplayAbilitySpecHandle AbilityHandle, const FPredictionKey AbilityOriginalPredictionKey)",
		[](UAbilitySystemComponent* This, const FGameplayAbilitySpecHandle AbilityHandle, const FPredictionKey AbilityOriginalPredictionKey) -> FAbilityTargetDataSetDelegateReal&
		{
			return This->AbilityTargetDataSetDelegate(AbilityHandle, AbilityOriginalPredictionKey);
		});
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_GameplayAbilitiesCuratedFields(
    static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 3000, []
{
    auto Query = FAngelscriptBinds::ExistingClass("FGameplayEffectQuery");
    int32 FunctionId = Query.Method("TArray<FActiveGameplayEffectHandle> GetIgnoreHandles() const",
        [](const FGameplayEffectQuery& Value) -> TArray<FActiveGameplayEffectHandle> { return Value.IgnoreHandles; });
    UE_LOG(LogTemp, Display, TEXT("BindReg curated field registration index=%d code=%d"), 1, FunctionId);
    checkf(FunctionId >= 0, TEXT("Curated GameplayAbilities field registration failed at index 1 with code %d"), FunctionId);
    FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
    FunctionId = Query.Method("void SetIgnoreHandles(TArray<FActiveGameplayEffectHandle> Input)",
        [](FGameplayEffectQuery& Value, TArray<FActiveGameplayEffectHandle> Input) { Value.IgnoreHandles = Input; });
    UE_LOG(LogTemp, Display, TEXT("BindReg curated field registration index=%d code=%d"), 2, FunctionId);
    checkf(FunctionId >= 0, TEXT("Curated GameplayAbilities field registration failed at index 2 with code %d"), FunctionId);
    FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
    auto Event = FAngelscriptBinds::ExistingClass("UAbilityTask_WaitGameplayEvent");
    FunctionId = Event.Method("FGameplayTag GetTag() const",
        [](const UAbilityTask_WaitGameplayEvent* Value) -> FGameplayTag { return Value->Tag; });
    UE_LOG(LogTemp, Display, TEXT("BindReg curated field registration index=%d code=%d"), 3, FunctionId);
    checkf(FunctionId >= 0, TEXT("Curated GameplayAbilities field registration failed at index 3 with code %d"), FunctionId);
    FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
    FunctionId = Event.Method("void SetTag(FGameplayTag Input)",
        [](UAbilityTask_WaitGameplayEvent* Value, FGameplayTag Input) { Value->Tag = Input; });
    UE_LOG(LogTemp, Display, TEXT("BindReg curated field registration index=%d code=%d"), 4, FunctionId);
    checkf(FunctionId >= 0, TEXT("Curated GameplayAbilities field registration failed at index 4 with code %d"), FunctionId);
    FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
    auto Tag = FAngelscriptBinds::ExistingClass("UAbilityTask_WaitGameplayTag");
    FunctionId = Tag.Method("FGameplayTag GetTag() const",
        [](const UAbilityTask_WaitGameplayTag* Value) -> FGameplayTag { return Value->Tag; });
    UE_LOG(LogTemp, Display, TEXT("BindReg curated field registration index=%d code=%d"), 5, FunctionId);
    checkf(FunctionId >= 0, TEXT("Curated GameplayAbilities field registration failed at index 5 with code %d"), FunctionId);
    FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
    FunctionId = Tag.Method("void SetTag(FGameplayTag Input)",
        [](UAbilityTask_WaitGameplayTag* Value, FGameplayTag Input) { Value->Tag = Input; });
    UE_LOG(LogTemp, Display, TEXT("BindReg curated field registration index=%d code=%d"), 6, FunctionId);
    checkf(FunctionId >= 0, TEXT("Curated GameplayAbilities field registration failed at index 6 with code %d"), FunctionId);
    FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
});

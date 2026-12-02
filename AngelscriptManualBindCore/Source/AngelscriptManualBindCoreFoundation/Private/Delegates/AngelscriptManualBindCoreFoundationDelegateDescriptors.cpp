// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationDelegateDescriptors.h"

#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		bool IsKnownRuntimeDelegateType(const ANSICHAR* ScriptName)
		{
			return FCStringAnsi::Strcmp(ScriptName, "_FScriptDelegate") == 0
				|| FCStringAnsi::Strcmp(ScriptName, "_FMulticastScriptDelegate") == 0;
		}

		const TArray<FNativeDelegateDescriptor>& BuiltInDescriptors()
		{
			static const TArray<FNativeDelegateDescriptor> Descriptors = {
				{
					TEXT("Foundation.NativeDelegate.Void0.v1"),
					TEXT("AngelscriptAutoBind::Foundation::FNativeVoidDelegateStorage"),
					TEXT("AngelscriptManualBindCoreFoundation"),
					TEXT("NativeDelegateVoid0_Native"),
					TEXT("void()"),
					TEXT("ASAB.NativeDelegateFingerprint.v1|origin=foundation|typedef=AngelscriptAutoBind::Foundation::FNativeVoidDelegateStorage|owner-module=AngelscriptManualBindCoreFoundation|script-signature=void()|version=1"),
					ENativeDelegateKind::Single,
					ENativeDelegateFeature::ValueOwned | ENativeDelegateFeature::NativeInvoke | ENativeDelegateFeature::ScriptCallback
				},
				{
					TEXT("Foundation.NativeDelegate.Void1Int.v1"),
					TEXT("AngelscriptAutoBind::Foundation::FNativeVoidIntDelegateStorage"),
					TEXT("AngelscriptManualBindCoreFoundation"),
					TEXT("NativeDelegateVoid1_Native"),
					TEXT("void(int)"),
					TEXT("ASAB.NativeDelegateFingerprint.v1|origin=foundation|typedef=AngelscriptAutoBind::Foundation::FNativeVoidIntDelegateStorage|owner-module=AngelscriptManualBindCoreFoundation|script-signature=void(int)|version=1"),
					ENativeDelegateKind::Single,
					ENativeDelegateFeature::ValueOwned | ENativeDelegateFeature::NativeInvoke | ENativeDelegateFeature::ScriptCallback
				},
				{
					TEXT("Foundation.NativeDelegate.Int1Int.v1"),
					TEXT("AngelscriptAutoBind::Foundation::FNativeIntIntDelegateStorage"),
					TEXT("AngelscriptManualBindCoreFoundation"),
					TEXT("NativeDelegateInt1_Native"),
					TEXT("int(int)"),
					TEXT("ASAB.NativeDelegateFingerprint.v1|origin=foundation|typedef=AngelscriptAutoBind::Foundation::FNativeIntIntDelegateStorage|owner-module=AngelscriptManualBindCoreFoundation|script-signature=int(int)|version=1"),
					ENativeDelegateKind::Single,
					ENativeDelegateFeature::ValueOwned | ENativeDelegateFeature::NativeInvoke | ENativeDelegateFeature::ScriptCallback
						| ENativeDelegateFeature::ReturnValue
						| ENativeDelegateFeature::ReturnResultOutAdapter
				},
				{
					TEXT("Foundation.NativeMulticastDelegate.Void0.v1"),
					TEXT("AngelscriptAutoBind::Foundation::FNativeVoidMulticastDelegateStorage"),
					TEXT("AngelscriptManualBindCoreFoundation"),
					TEXT("NativeDelegateVoid0_NativeMulticast"),
					TEXT("void()"),
					TEXT("ASAB.NativeDelegateFingerprint.v1|origin=foundation|typedef=AngelscriptAutoBind::Foundation::FNativeVoidMulticastDelegateStorage|owner-module=AngelscriptManualBindCoreFoundation|script-signature=void()|version=1"),
					ENativeDelegateKind::Multicast,
					ENativeDelegateFeature::ValueOwned | ENativeDelegateFeature::NativeInvoke | ENativeDelegateFeature::ScriptCallback
				},
				{
					TEXT("Foundation.NativeMulticastDelegate.Void1Int.v1"),
					TEXT("AngelscriptAutoBind::Foundation::FNativeVoidIntMulticastDelegateStorage"),
					TEXT("AngelscriptManualBindCoreFoundation"),
					TEXT("NativeDelegateVoid1_NativeMulticast"),
					TEXT("void(int)"),
					TEXT("ASAB.NativeDelegateFingerprint.v1|origin=foundation|typedef=AngelscriptAutoBind::Foundation::FNativeVoidIntMulticastDelegateStorage|owner-module=AngelscriptManualBindCoreFoundation|script-signature=void(int)|version=1"),
					ENativeDelegateKind::Multicast,
					ENativeDelegateFeature::ValueOwned | ENativeDelegateFeature::NativeInvoke | ENativeDelegateFeature::ScriptCallback
				}
			};
			return Descriptors;
		}
	}

	const TArray<FNativeDelegateDescriptor>& GetNativeDelegateDescriptors()
	{
		return BuiltInDescriptors();
	}

	FNativeDelegateSupportResult ClassifyNativeDelegateShape(
		ENativeDelegateUnsupportedShape Shape)
	{
		static const TCHAR* Reasons[] = {
			TEXT("native-delegate-payload-unsupported"),
			TEXT("native-delegate-reference-unsupported"),
			TEXT("native-delegate-out-parameter-unsupported"),
			TEXT("native-delegate-inout-parameter-unsupported"),
			TEXT("native-delegate-container-unsupported"),
			TEXT("native-delegate-nested-unsupported"),
			TEXT("native-delegate-function-pointer-unsupported"),
			TEXT("native-delegate-raw-pointer-unsupported"),
			TEXT("native-delegate-unverified-smart-pointer"),
			TEXT("native-delegate-sparse-event-unsupported"),
			TEXT("native-delegate-worker-thread-as-unsupported"),
			TEXT("native-delegate-multicast-return-unsupported"),
			TEXT("native-delegate-external-owner-unknown")
		};
		const uint32 Index = static_cast<uint32>(Shape);
		FNativeDelegateSupportResult Result;
		Result.Reason = Index < UE_ARRAY_COUNT(Reasons)
			? Reasons[Index]
			: TEXT("native-delegate-unsupported-shape");
		return Result;
	}

	FNativeDelegateTypePreflight PreflightNativeDelegateType(const ANSICHAR* ScriptName)
	{
		FNativeDelegateTypePreflight Result;
		if (!IsInGameThread() || ScriptName == nullptr || ScriptName[0] == '\0')
		{
			Result.Reason = TEXT("native-delegate-preflight-unavailable");
			Result.CollisionDecision = TEXT("reject-unknown-owner");
			return Result;
		}

		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		if (Engine == nullptr)
		{
			Result.Reason = TEXT("native-delegate-preflight-unavailable");
			Result.CollisionDecision = TEXT("reject-unknown-owner");
			return Result;
		}

		asITypeInfo* ExistingType = Engine->GetTypeInfoByName(ScriptName);
		if (ExistingType != nullptr)
		{
			Result.bOccupied = true;
			Result.ExistingTypeName = ANSI_TO_TCHAR(
				ExistingType->GetName() == nullptr ? "<unnamed>" : ExistingType->GetName());
			Result.Reason = TEXT("native-delegate-type-name-collision");
			if (IsKnownRuntimeDelegateType(ScriptName))
			{
				Result.Owner = TEXT("reflected-runtime-owner");
				Result.CollisionDecision = TEXT("name-collision-with-reflected");
			}
			else
			{
				Result.Owner = TEXT("existing-owner-unknown");
				Result.CollisionDecision = TEXT("reject-existing-owner-unknown");
			}
			return Result;
		}

		Result.bAllowed = true;
		Result.Owner = TEXT("AngelscriptManualBindCoreFoundation");
		Result.Reason = TEXT("native-delegate-type-name-free");
		Result.CollisionDecision = TEXT("register-foundation-owner");
		return Result;
	}
}

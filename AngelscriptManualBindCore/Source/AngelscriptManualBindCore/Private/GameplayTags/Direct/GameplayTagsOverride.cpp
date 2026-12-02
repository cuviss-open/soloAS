// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptManualBindCoreFoundationInvocation.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "AngelscriptManager.h"
#include "AngelscriptCodeModule.h"
#include "AngelscriptInclude.h"
#include "ClassGenerator/ASClass.h"
#include "ClassGenerator/AngelscriptClassState.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "UObject/UObjectGlobals.h"
namespace AngelscriptAutoBind
{
	EAdapterOverrideInvocationResult InvokeProjectGameplayTagAssetInterfaceOverride(
		const FAdapterOverrideInvocationRequest& Request,
		const UObject* Object,
		void* Output,
		FString& OutDiagnostic)
	{
		auto& OutTags = *static_cast<FGameplayTagContainer*>(Output);
		OutTags.Reset();
		OutDiagnostic.Reset();
		if (!IsInGameThread())
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: off-thread");
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}
		if (Object == nullptr || !IsValid(Object)
			|| Object->IsUnreachable()
			|| Object->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject
				| RF_BeginDestroyed | RF_FinishDestroyed))
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: invalid-object");
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}
		if (Request.ScriptModule != TEXT("GameplayTags")
			|| Request.ScriptMethodName != TEXT("GetOwnedGameplayTags_Native")
			|| Request.CanonicalSignature != TEXT("void(FGameplayTagContainer&) const")
			|| Request.NativeClassPath.IsEmpty() || Request.BridgeClassPath.IsEmpty()
			|| Request.Provenance.IsEmpty() || Request.Fingerprint.IsEmpty() || Request.Epoch == 0)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: invalid-descriptor");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (Foundation::GetRuntimeEpoch() != Request.Epoch
			|| !Foundation::IsCurrentRuntimeEpoch(Foundation::FRuntimeEpochToken{Request.Epoch}))
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: stale-epoch");
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}

		UClass* NativeClass = FindObject<UClass>(nullptr, *Request.NativeClassPath);
		UClass* BridgeClass = FindObject<UClass>(nullptr, *Request.BridgeClassPath);
		UClass* ObjectClass = Object->GetClass();
		if (NativeClass == nullptr || BridgeClass == nullptr || ObjectClass == nullptr)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: class-lookup-failed");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (!Object->IsA(NativeClass))
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: native-class-mismatch");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (!Object->IsA(BridgeClass)
			|| !ObjectClass->ImplementsInterface(UGameplayTagAssetInterface::StaticClass()))
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: bridge-or-interface-mismatch");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}

		if (!FAngelscriptManager::IsInitialized()
			|| !FAngelscriptManager::CanUseGameThreadData()
			|| !FAngelscriptManager::bIsInitialCompileFinished
			|| FAngelscriptManager::GameThreadTLD == nullptr)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: runtime-unavailable");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (FAngelscriptManager::bIsHotReloading)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: hot-reload");
			return EAdapterOverrideInvocationResult::LifecycleRejected;
		}

		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		if (Engine == nullptr || GetDirectAngelscriptClassScriptType(ObjectClass) == nullptr)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: script-class-missing");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		asITypeInfo* ScriptType = GetDirectAngelscriptClassScriptType(ObjectClass);
		asIScriptModule* OwnerModule = ScriptType->GetModule();
		if (ScriptType->GetEngine() != Engine || OwnerModule == nullptr
			|| OwnerModule->GetEngine() != Engine)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: script-identity-mismatch");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		TSharedPtr<FAngelscriptModuleDesc> ModuleDesc = FAngelscriptManager::Get().GetModule(OwnerModule);
		TSharedPtr<FAngelscriptClassDesc> ClassDesc = ModuleDesc.IsValid()
			? ModuleDesc->GetClass(ScriptType)
			: nullptr;
		if (!ClassDesc.IsValid() || ClassDesc->Class != ObjectClass)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: unpublished-script-class");
			return EAdapterOverrideInvocationResult::NotExecuted;
		}

		// AngelScript's declaration parser may normalize the spelling of an out
		// reference differently from the source declaration. Resolve this one
		// fixed typed entry point by its exact name, then validate the complete
		// ABI below; do not use a relaxed declaration or generic fallback.
		asIScriptFunction* Method = nullptr;
		uint32 SameNameMethodCount = 0;
		for (asUINT MethodIndex = 0; MethodIndex < ScriptType->GetMethodCount(); ++MethodIndex)
		{
			asIScriptFunction* Candidate = ScriptType->GetMethodByIndex(MethodIndex);
			const char* CandidateName = Candidate != nullptr ? Candidate->GetName() : nullptr;
			if (CandidateName != nullptr
				&& FString(UTF8_TO_TCHAR(CandidateName)) == Request.ScriptMethodName)
			{
				++SameNameMethodCount;
				Method = Candidate;
			}
		}
		FTCHARToUTF8 VoidDeclarationUtf8(TEXT("void"));
		FTCHARToUTF8 TagsDeclarationUtf8(TEXT("FGameplayTagContainer"));
		asDWORD ReturnFlags = asTM_NONE;
		int32 ParameterTypeId = -1;
		asDWORD ParameterFlags = asTM_NONE;
		const int32 ExpectedTagsTypeId = Engine->GetTypeIdByDecl(TagsDeclarationUtf8.Get());
		const int32 ExpectedVoidTypeId = Engine->GetTypeIdByDecl(VoidDeclarationUtf8.Get());
		if (SameNameMethodCount == 0)
		{
			OutDiagnostic = FString::Printf(
				TEXT("gameplay-tag-interface invocation rejected: exact-script-method-name-missing; candidate-count=0 expected-method-name=%s expected-return-type-id=%d expected-param-type-id=%d expected-param-flags=%u"),
				*Request.ScriptMethodName, ExpectedVoidTypeId, ExpectedTagsTypeId,
				static_cast<uint32>(asTM_OUTREF));
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		if (SameNameMethodCount > 1)
		{
			OutDiagnostic = FString::Printf(
				TEXT("gameplay-tag-interface invocation rejected: exact-script-method-name-ambiguous; candidate-count=%u expected-method-name=%s"),
				SameNameMethodCount, *Request.ScriptMethodName);
			return EAdapterOverrideInvocationResult::NotExecuted;
		}
		const bool bExactMethod = Method != nullptr
			&& Method->GetFuncType() == asFUNC_SCRIPT
			&& Method->GetEngine() == Engine
			&& Method->GetObjectType() == ScriptType
			&& Method->GetModule() != nullptr
			&& Method->GetModule() == OwnerModule
			&& Method->GetModule()->GetEngine() == Engine
			&& Method->GetParamCount() == 1
			&& Method->GetReturnTypeId(&ReturnFlags) == ExpectedVoidTypeId
			&& ReturnFlags == asTM_NONE
			&& Method->GetParam(0, &ParameterTypeId, &ParameterFlags) >= 0
			&& ParameterTypeId == ExpectedTagsTypeId
			&& ParameterFlags == asTM_OUTREF
			&& Method->GetName() != nullptr
			&& FString(UTF8_TO_TCHAR(Method->GetName())) == Request.ScriptMethodName;
		if (!bExactMethod)
		{
			const int32 ActualReturnTypeId = Method->GetReturnTypeId(&ReturnFlags);
			const int32 ActualParamCount = Method->GetParamCount();
			int32 ActualParamTypeId = -1;
			asDWORD ActualParamFlags = asTM_NONE;
			const int32 ParamResult = ActualParamCount > 0
				? Method->GetParam(0, &ActualParamTypeId, &ActualParamFlags)
				: -1;
			const char* ActualName = Method->GetName();
			const bool bFunctionIdentity = Method->GetEngine() == Engine
				&& Method->GetObjectType() == ScriptType
				&& Method->GetModule() == OwnerModule
				&& Method->GetModule() != nullptr
				&& Method->GetModule()->GetEngine() == Engine;
			const bool bFunctionNameMatch = ActualName != nullptr
				&& FString(UTF8_TO_TCHAR(ActualName)) == Request.ScriptMethodName;
			OutDiagnostic = FString::Printf(
				TEXT("gameplay-tag-interface invocation rejected: exact-script-signature-missing; method-present func-type=%d function-identity-match=%s function-name-match=%s return-type-id=%d return-flags=%u param-count=%d param-result=%d param-type-id=%d param-flags=%u expected-return-type-id=%d expected-param-type-id=%d expected-param-flags=%u"),
				static_cast<int32>(Method->GetFuncType()),
				bFunctionIdentity ? TEXT("true") : TEXT("false"), bFunctionNameMatch ? TEXT("true") : TEXT("false"),
				ActualReturnTypeId, static_cast<uint32>(ReturnFlags),
				ActualParamCount, ParamResult, ActualParamTypeId, static_cast<uint32>(ActualParamFlags),
				ExpectedVoidTypeId, ExpectedTagsTypeId,
				static_cast<uint32>(asTM_OUTREF));
			return EAdapterOverrideInvocationResult::NotExecuted;
		}

		// The only const-to-runtime conversion is isolated at this typed seam;
		// Generated never casts the interface's const receiver.
		Foundation::FGameplayTagContainerInvocationRequest InvocationRequest;
		InvocationRequest.Object = const_cast<UObject*>(Object);
		InvocationRequest.Function = Method;
		InvocationRequest.OutTags = &OutTags;
		const Foundation::FGameplayTagContainerInvocationResult InvocationResult =
			Foundation::InvokeGameplayTagContainerOutFunction(InvocationRequest);
		if (InvocationResult.Status == Foundation::EScriptInvocationStatus::Executed)
		{
			return EAdapterOverrideInvocationResult::Executed;
		}
		// The Foundation call receives the caller's storage as the AS out-ref
		// target, so a script may have written a partial value before it fails.
		// Never expose that partial value through a non-Executed result.
		OutTags.Reset();
		OutDiagnostic = InvocationResult.Status == Foundation::EScriptInvocationStatus::Failed
			? TEXT("gameplay-tag-interface invocation failed: script-execution-failed")
			: TEXT("gameplay-tag-interface invocation rejected: invocation-not-executed");
		return InvocationResult.Status == Foundation::EScriptInvocationStatus::Failed
			? EAdapterOverrideInvocationResult::Failed
			: EAdapterOverrideInvocationResult::NotExecuted;
	}

}

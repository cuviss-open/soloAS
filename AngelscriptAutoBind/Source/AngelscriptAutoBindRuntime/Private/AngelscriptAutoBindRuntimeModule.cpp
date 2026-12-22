// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindRuntime.h"
#include "AngelscriptManualBindCoreAdapter.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"
#include "Misc/ScopeLock.h"

namespace AngelscriptAutoBind
{
	namespace
	{
		struct FCppFunctionIdentity
		{
			FString Key;
			bool bDynamic;
		};
		// Generated native bindings persist in the main VM across script reloads.
		// Do not attach to temporary VMs or use the function's single dispatch user-data slot.
		TMap<const asIScriptFunction*, FCppFunctionIdentity> Identities;
		FCriticalSection IdentityLock;

		bool IsMainVmNativeFunction(const asIScriptFunction* Function)
		{
			return Function && Function->GetFuncType() == asFUNC_SYSTEM
				&& Function->GetEngine() == FAngelscriptManager::Get().GetScriptEngine();
		}
	}

	void RecordCppFunctionIdentity(const asIScriptFunction* Function, const TCHAR* Identity, bool bDynamic)
	{
		if (!IsMainVmNativeFunction(Function) || !Identity || !*Identity) return;
		FScopeLock Lock(&IdentityLock);
		Identities.Add(Function, FCppFunctionIdentity{FString(Identity), bDynamic});
	}

	bool TryGetCppFunctionIdentity(const asIScriptFunction* Function, FString& OutIdentity, bool& bOutDynamic)
	{
		if (!IsMainVmNativeFunction(Function)) return false;
		FScopeLock Lock(&IdentityLock);
		const auto* Identity = Identities.Find(Function);
		if (!Identity) return false;
		OutIdentity = Identity->Key;
		bOutDynamic = Identity->bDynamic;
		return true;
	}
}
#endif

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindManual, Log, All);

namespace AngelscriptAutoBind::Manual
{
	namespace
	{
		FManualHealth GManualHealth = []
		{
			FManualHealth Value;
			Value.Diagnostic = TEXT("Manual binding module is not loaded");
			return Value;
		}();
	}

	const FManualHealth& GetManualHealth()
	{
		return GManualHealth;
	}

	void InitializeManualBootstrap()
	{
		GManualHealth.bModuleLoaded = true;
		GManualHealth.RegisteredBatchCount = 3;
		GManualHealth.Diagnostic = TEXT("Manual binding module loaded; batches B1 core/misc, B2a FProperty reflection and B2b SoloReflect type hub migrated");
	}
}

class FAngelscriptAutoBindRuntimeModule final : public FDefaultModuleImpl
{
	virtual bool SupportsDynamicReloading() override { return false; }

	virtual void StartupModule() override
	{
		AngelscriptAutoBind::Manual::InitializeManualBootstrap();

		UE_LOG(LogAngelscriptAutoBindManual, Verbose,
			TEXT("Manual binding module loaded; migrations land batch by batch"));
	}

};

IMPLEMENT_MODULE(FAngelscriptAutoBindRuntimeModule, AngelscriptAutoBindRuntime);

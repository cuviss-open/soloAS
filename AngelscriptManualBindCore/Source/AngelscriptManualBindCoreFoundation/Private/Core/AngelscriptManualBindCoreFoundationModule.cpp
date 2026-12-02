// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationHealth.h"
#include "AngelscriptManualBindCoreFoundationCarrier.h"
#include "AngelscriptManualBindCoreFoundationCarrierPrivate.h"
#include "AngelscriptManualBindCoreFoundationAnyObjectPrivate.h"
#include "AngelscriptManualBindCoreFoundationOperationsPrivate.h"
#include "AngelscriptManualBindCoreFoundationSDK.h"
#include "Modules/ModuleManager.h"
#include "Shared/Templates/AngelscriptNativeStruct.h"
#include "AngelscriptManualBindCoreNativeDelegateProvider.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindFoundation, Log, All);

namespace AngelscriptAutoBind::Foundation
{
	namespace
	{
		FFoundationHealth GFoundationHealth = []
		{
			FFoundationHealth Value;
			Value.Diagnostic = TEXT("Foundation bootstrap is not loaded");
			return Value;
		}();
	}

	const FFoundationHealth& GetFoundationHealth()
	{
		return GFoundationHealth;
	}

	void InitializeFoundationBootstrap()
	{
		FFoundationHealth& Health = GFoundationHealth;
		Health.bBootstrapLoaded = true;
		Health.bContractAccepted = true;
		Health.bRegistersBindings = true;
		Health.Diagnostic = TEXT("Foundation bootstrap contract accepted; Foundation owns AS bindings");
	}

	void MarkFoundationBindingsOwned()
	{
		GFoundationHealth.bRegistersBindings = true;
		GFoundationHealth.Diagnostic = TEXT("Foundation bootstrap contract accepted; Foundation owns AS bindings");
	}
}

class FAngelscriptManualBindCoreFoundationModule final : public FDefaultModuleImpl
{
	virtual bool SupportsDynamicReloading() override { return false; }

	virtual void StartupModule() override
	{
		// AS binding may run on a worker thread. Publish native reflection first.
		AngelscriptAutoBind::Foundation::GetNativeStruct<FObjectKey>(TEXT("FObjectKey"));
		AngelscriptAutoBind::Foundation::GetNativeStruct<FDelegateHandle>(TEXT("FDelegateHandle"));
		AngelscriptAutoBind::Foundation::InitializeNativeStructValidation();
		AngelscriptAutoBind::Foundation::InitializeTypeOperations();
		AngelscriptAutoBind::Foundation::InitializeCarrierRuntime();
		AngelscriptAutoBind::Foundation::InitializeAnyObjectRuntime();
		AngelscriptAutoBind::Foundation::InitializeFoundationBootstrap();
		UE_LOG(LogAngelscriptAutoBindFoundation, Verbose,
			TEXT("Foundation bootstrap loaded with locked Angelscript SDK contract"));
	}

	virtual void ShutdownModule() override
	{
		using namespace AngelscriptAutoBind::Foundation;
		ShutdownNativeStructValidation();
		FinishNativeDelegateProviderShutdown();
		SealCarrierRuntime();
		if (!ShutdownCarrierRuntime())
		{
			UE_LOG(LogAngelscriptAutoBindFoundation, Fatal,
				TEXT("Foundation carrier runtime shutdown blocked: live pairs, release producers, or pending game-thread releases remain"));
			return;
		}
		SealTypeOperations();
		if (!ShutdownAnyObjectRuntime())
		{
			UE_LOG(LogAngelscriptAutoBindFoundation, Fatal,
				TEXT("Foundation object runtime shutdown blocked: live object states, release producers, pending owners, or quarantine remain"));
			return;
		}
		const int32 LiveOwners = GetLiveOperationOwnerCount();
		if (LiveOwners != 0)
		{
			UE_LOG(LogAngelscriptAutoBindFoundation, Error,
				TEXT("Foundation shutdown observed %d live operation owner(s): %s"),
				LiveOwners, *GetLiveOperationOwnerBreakdown());
			checkf(LiveOwners == 0,
				TEXT("Foundation dynamic module reload is unsupported while operation owners are live"));
		}
	}
};

IMPLEMENT_MODULE(FAngelscriptManualBindCoreFoundationModule, AngelscriptManualBindCoreFoundation);

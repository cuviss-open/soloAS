// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationHealth.h"
#include "AngelscriptManualBindCoreAdapter.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindAdapterModule, Log, All);

class FAngelscriptManualBindCoreAdapterModule final : public FDefaultModuleImpl
{
	bool SupportsDynamicReloading() override { return false; }

	virtual void StartupModule() override
	{
		const AngelscriptAutoBind::Foundation::FFoundationHealth& Health =
			AngelscriptAutoBind::Foundation::GetFoundationHealth();
		if (!Health.bBootstrapLoaded || !Health.bContractAccepted || !Health.bRegistersBindings)
		{
			UE_LOG(LogAngelscriptAutoBindAdapterModule, Error,
				TEXT("Foundation contract rejected; Adapter bind lane remains closed: %s"),
				*Health.Diagnostic);
			return;
		}


		UE_LOG(LogAngelscriptAutoBindAdapterModule, Verbose,
			TEXT("Foundation contract accepted (SDK %u, object layout %u bytes)"),
			Health.AngelscriptVersion, Health.ObjectTypeSize);
	}

	virtual void ShutdownModule() override
	{
		AngelscriptAutoBind::UninstallAutoBindExecutionCallback();
	}
};

IMPLEMENT_MODULE(FAngelscriptManualBindCoreAdapterModule, AngelscriptManualBindCoreAdapter);

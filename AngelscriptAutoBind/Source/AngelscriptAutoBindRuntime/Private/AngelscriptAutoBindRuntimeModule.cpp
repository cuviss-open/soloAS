// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindRuntime.h"
#include "AngelscriptManualBindCoreAdapter.h"
#include "Modules/ModuleManager.h"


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

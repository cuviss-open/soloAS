// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreRegistry.h"
#include "AngelscriptManualBindCoreAdapter.h"
#include "AngelscriptAutoBindDynamicTagPolicySession.h"
#include "Engine/World.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	TUniquePtr<AngelscriptAutoBind::FAutoBindDynamicTagPolicySession> DynamicTagPolicySession;
}

class FAngelscriptManualBindCoreRegistryModule final : public FDefaultModuleImpl
{
public:
	bool SupportsDynamicReloading() override { return false; }

	virtual void StartupModule() override
	{
		WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddRaw(
			this, &FAngelscriptManualBindCoreRegistryModule::HandleWorldCleanup);
#if WITH_EDITOR
		ObjectsReinstancedHandle = FCoreUObjectDelegates::OnObjectsReinstanced.AddRaw(
			this, &FAngelscriptManualBindCoreRegistryModule::HandleObjectsReinstanced);
#endif
		AngelscriptAutoBind::FAutoBindRegistry::Get().LoadConfig();
		DynamicTagPolicySession = MakeUnique<AngelscriptAutoBind::FAutoBindDynamicTagPolicySession>();
		if (!DynamicTagPolicySession->InstallPolicy())
		{
			DynamicTagPolicySession.Reset();
		}
		AngelscriptAutoBind::InstallAutoBindExecutionCallback(
			[](uint64 Epoch)
			{
				const bool bSucceeded = AngelscriptAutoBind::ExecuteRegisteredAutoBindPlan(Epoch);
				if (!bSucceeded)
				{
					const auto& Plan = AngelscriptAutoBind::FAutoBindPlanRegistry::Get();
					const auto& PlanDiagnostics = Plan.GetDiagnostics();
					const auto& OverrideDiagnostics = AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().GetDiagnostics();
					UE_LOG(LogTemp, Error, TEXT("MBC registry epoch=%llu rejected: plan-state=%d plan=%s overrides=%s"),
						Epoch, static_cast<int32>(Plan.GetState()),
						PlanDiagnostics.IsEmpty() ? TEXT("none") : *PlanDiagnostics.Last(),
						OverrideDiagnostics.IsEmpty() ? TEXT("none") : *OverrideDiagnostics.Last());
				}
				return bSucceeded;
			});
	}

	virtual void ShutdownModule() override
	{
		// The Adapter owns the Runtime PreCompile handle and callable. Clear it
		// before Core state or the dependent module can be unloaded.
		AngelscriptAutoBind::UninstallAutoBindExecutionCallback();
		if (WorldCleanupHandle.IsValid())
		{
			FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
			WorldCleanupHandle.Reset();
		}
#if WITH_EDITOR
		if (ObjectsReinstancedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnObjectsReinstanced.Remove(ObjectsReinstancedHandle);
			ObjectsReinstancedHandle.Reset();
		}
#endif
		// Shut down and clear the Core-owned override registry before any dependent
		// policy/config state is torn down. Do not use ResetForTesting here:
		// shutdown must remain terminal for the lifetime of this module image.
		AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().BeginShutdown();
		AngelscriptAutoBind::ConfigureFoundationBindingEnabled(false);
		if (DynamicTagPolicySession.IsValid())
		{
			DynamicTagPolicySession->ShutdownPolicy();
			DynamicTagPolicySession.Reset();
		}
	}

private:
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
	{
		(void)bSessionEnded;
		(void)bCleanupResources;
		AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().MarkWorldCleaned(World);
	}

#if WITH_EDITOR
	void HandleObjectsReinstanced(const TMap<UObject*, UObject*>& Objects)
	{
		AngelscriptAutoBind::FAutoBindOverrideRegistry::Get().MarkObjectsReinstanced(Objects);
	}
#endif

	FDelegateHandle WorldCleanupHandle;
	FDelegateHandle ObjectsReinstancedHandle;
};

IMPLEMENT_MODULE(FAngelscriptManualBindCoreRegistryModule, AngelscriptManualBindCoreRegistry);

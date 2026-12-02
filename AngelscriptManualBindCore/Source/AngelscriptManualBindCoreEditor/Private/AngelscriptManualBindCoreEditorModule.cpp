// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
#include "BlueprintCompilationManager.h"
#include "Engine/Blueprint.h"
#include "ManualBindNativeStructCompilerExtension.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "Misc/CoreDelegates.h"

class FAngelscriptManualBindCoreEditorModule final : public IModuleInterface
{
    TStrongObjectPtr<UManualBindNativeStructCompilerExtension> Extension;
    FDelegateHandle StartupValidation;
    static void ValidateLoadedBlueprints()
    {
        bool Queued = false;
        for (TObjectIterator<UBlueprint> It; It; ++It)
            if (It->NewVariables.ContainsByPredicate(&UManualBindNativeStructCompilerExtension::RequiresTransientFlag))
            {
                FBlueprintCompilationManager::QueueForCompilation(*It);
                Queued = true;
            }
        if (Queued) FBlueprintCompilationManager::FlushCompilationQueueAndReinstance();
    }
public:
    bool SupportsDynamicReloading() override { return false; }
    void StartupModule() override
    {
        Extension.Reset(NewObject<UManualBindNativeStructCompilerExtension>());
        FBlueprintCompilationManager::RegisterCompilerExtension(UBlueprint::StaticClass(), Extension.Get());
        // Startup may have compiled assets before any plugin extension existed.
        // Revalidate those once the engine is ready, before normal editor use.
        StartupValidation = FCoreDelegates::OnPostEngineInit.AddStatic(&ValidateLoadedBlueprints);
    }
    void ShutdownModule() override
    {
        FCoreDelegates::OnPostEngineInit.Remove(StartupValidation);
        Extension.Reset();
    }
};
IMPLEMENT_MODULE(FAngelscriptManualBindCoreEditorModule, AngelscriptManualBindCoreEditor)

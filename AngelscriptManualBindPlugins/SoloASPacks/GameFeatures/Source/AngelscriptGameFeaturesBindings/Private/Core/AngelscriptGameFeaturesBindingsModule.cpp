// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
class FAngelscriptGameFeaturesBindingsModule final : public IModuleInterface
{
public:
    bool SupportsDynamicReloading() override { return false; }
    void StartupModule() override
    {
        FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptManualBindCore");
    }
};
IMPLEMENT_MODULE(FAngelscriptGameFeaturesBindingsModule, AngelscriptGameFeaturesBindings)

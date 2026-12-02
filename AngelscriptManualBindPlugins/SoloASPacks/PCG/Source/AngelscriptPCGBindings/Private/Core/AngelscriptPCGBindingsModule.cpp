// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Modules/ModuleManager.h"
class FAngelscriptPCGBindingsModule final : public IModuleInterface
{
public:
    bool SupportsDynamicReloading() override { return false; }
    void StartupModule() override
    {
        FModuleManager::LoadModuleChecked<IModuleInterface>("AngelscriptManualBindCore");
    }
};
IMPLEMENT_MODULE(FAngelscriptPCGBindingsModule, AngelscriptPCGBindings)

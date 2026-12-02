// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindGenerated.h"
#include "Modules/ModuleManager.h"

class FAngelscriptAutoBindGeneratedModule final : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		AngelscriptAutoBind::RegisterGeneratedBindings();
	}
};

IMPLEMENT_MODULE(FAngelscriptAutoBindGeneratedModule, AngelscriptAutoBindGenerated);

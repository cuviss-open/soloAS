// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Reject abstract UGameplayTask construction and invalid owners.
#pragma once

#include "GameplayTask.h"
#include "AngelscriptManager.h"

#include "CoreMinimal.h"


#include "GameplayTask_MixinLibrary.generated.h"

class UObject;
UCLASS(Meta = (ScriptMixin = "UGameplayTask"))
class ANGELSCRIPTMANUALBINDCORE_API UGameplayTask_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	// Helper function for instantiating and initializing a new task 
	UFUNCTION(ScriptCallable, meta = (CPP_Default_InstanceName = "None"))
	static UGameplayTask* NewTask(const UGameplayTask* Object, UObject* WorldContextObject, FName InstanceName)
	{
		(void)Object;
		(void)InstanceName;
		if (!IsValid(WorldContextObject))
		{
			FAngelscriptManager::Throw("UGameplayTask.NewTask requires a valid owner; use a concrete task factory.");
			return nullptr;
		}
		FAngelscriptManager::Throw("UGameplayTask.NewTask cannot instantiate abstract UGameplayTask; use a concrete task factory.");
		return nullptr;
	}

};

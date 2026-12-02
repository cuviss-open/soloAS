// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CS.AngelscriptAutoBind.Generated
// ASAB_ENGINE_TEMPLATE_OWNER=AngelscriptAutoBindBuildTool
// ASAB_ENGINE_TEMPLATE_VERSION=engine-template-v1
// GeneratedCommentTag=CS.AngelscriptAutoBind.Generated
#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ReplaySubsystem.h"
#include "UAngelscriptAutoBindEngineTemplateLibrary.generated.h"

/** Generated fixed wrapper for the public Engine template specialization. */
UCLASS()
class ANGELSCRIPTMANUALBINDCORE_API UAngelscriptAutoBindEngineTemplateLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Returns the live replay subsystem for the hidden WorldContext, or nullptr at a lifecycle boundary. */
	UFUNCTION(BlueprintCallable, Category="Angelscript Auto Bind|Engine", meta=(WorldContext="WorldContextObject"))
	static UReplaySubsystem* GetReplaySubsystem(const UObject* WorldContextObject);

	/** Native fixed specialization used by generated callers that already own a GameInstance. */
	static UReplaySubsystem* GetReplaySubsystemFromGameInstance(const UGameInstance* GameInstance);
};

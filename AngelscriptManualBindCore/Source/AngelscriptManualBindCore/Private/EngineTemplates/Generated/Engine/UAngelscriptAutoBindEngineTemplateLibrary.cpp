// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CS.AngelscriptAutoBind.Generated
// ASAB_ENGINE_TEMPLATE_OWNER=AngelscriptAutoBindBuildTool
// ASAB_ENGINE_TEMPLATE_VERSION=engine-template-v1
#include "EngineTemplates/UAngelscriptAutoBindEngineTemplateLibrary.h"
#include "Compat/SoloASRuntimeCompat.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

UReplaySubsystem* UAngelscriptAutoBindEngineTemplateLibrary::GetReplaySubsystem(const UObject* WorldContextObject)
{
	if (!IsInGameThread() || WorldContextObject == nullptr || !IsValid(WorldContextObject)
		|| WorldContextObject->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)
		|| WorldContextObject->IsUnreachable()
		|| WorldContextObject->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
	{
		return nullptr;
	}

	UWorld* World = WorldContextObject->GetWorld();
	if (World == nullptr || !IsValid(World)
		|| World->IsBeingCleanedUp() || SoloASBridge::Compat::IsWorldRetired(*World) || World->bIsTearingDown
		|| World->IsUnreachable() || World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
	{
		return nullptr;
	}

	UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldContextObject);
	return GetReplaySubsystemFromGameInstance(GameInstance);
}

UReplaySubsystem* UAngelscriptAutoBindEngineTemplateLibrary::GetReplaySubsystemFromGameInstance(const UGameInstance* GameInstance)
{
	if (!IsInGameThread() || GameInstance == nullptr || !IsValid(GameInstance)
		|| GameInstance->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)
		|| GameInstance->IsUnreachable()
		|| GameInstance->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
	{
		return nullptr;
	}

	UWorld* World = GameInstance->GetWorld();
	if (World == nullptr || !IsValid(World)
		|| World->IsBeingCleanedUp() || SoloASBridge::Compat::IsWorldRetired(*World) || World->bIsTearingDown
		|| World->IsUnreachable() || World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
	{
		return nullptr;
	}

	if (World->GetGameInstance() != GameInstance)
	{
		return nullptr;
	}

	UReplaySubsystem* Subsystem = UGameInstance::GetSubsystem<UReplaySubsystem>(GameInstance);
	if (Subsystem == nullptr || !IsValid(Subsystem)
		|| !Subsystem->IsA(UReplaySubsystem::StaticClass())
		|| Subsystem->GetOuter() != GameInstance)
	{
		return nullptr;
	}
	return Subsystem;
}

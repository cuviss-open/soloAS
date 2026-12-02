// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// AActor::GetNetMode / AActor::IsNetMode are plain C++ engine methods, so the
// manual bind is the only exposure path; neither duplicates a Runtime entry.
// SpawnActor_Addon keeps the origin AS declaration string verbatim, including
// its default values; the C++ signature intentionally has no default
// arguments. Origin relied on PCH for engine headers; explicit includes added.
#include "AngelscriptBinds.h"
#include "AngelscriptCodeModule.h"
#include "AngelscriptManager.h"

#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_AActor_Addon(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1110, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("AActor");

	ThisBind.Method("ENetMode GetNetMode() const", METHOD_TRIVIAL(AActor, GetNetMode));

	ThisBind.Method("bool IsNetMode(ENetMode Mode) const", METHODPR_TRIVIAL(bool, AActor, IsNetMode, (ENetMode Mode) const));
});

namespace FAngelscriptActorAddonBinds
{
	static AActor* SpawnActor_Addon(const TSubclassOf<AActor>& Class, const FVector& Location, const FRotator& Rotation, const FVector& Scale, const FName& Name, bool bDeferredSpawn, ULevel* Level, const ESpawnActorCollisionHandlingMethod& SpawnCollisionHandlingOverride, const ESpawnActorScaleMethod& TransformScaleMethod, AActor* Owner)
	{
		UObject* WorldContext = FAngelscriptManager::CurrentWorldContext;
		UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
		if (World == nullptr)
		{
			FAngelscriptManager::Throw("Invalid World Context");
			return nullptr;
		}

		if (Class == nullptr)
		{
			FAngelscriptManager::Throw("Class was nullptr.");
			return nullptr;
		}

		FActorSpawnParameters Params;
		Params.Name = Name;
		Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
		Params.bDeferConstruction = bDeferredSpawn;

		// add
		Params.SpawnCollisionHandlingOverride = SpawnCollisionHandlingOverride;
		Params.TransformScaleMethod = TransformScaleMethod;
		Params.Owner = Owner;

		if (Level != nullptr)
			Params.OverrideLevel = Level;
		else if (World->IsGameWorld() && FAngelscriptCodeModule::GetDynamicSpawnLevel().IsBound())
			Params.OverrideLevel = FAngelscriptCodeModule::GetDynamicSpawnLevel().Execute();
		else if (auto* Comp = Cast<UActorComponent>(WorldContext))
			Params.OverrideLevel = Comp->GetOwner() ? Comp->GetOwner()->GetLevel() : nullptr;
		else if (auto* Actor = Cast<AActor>(WorldContext))
			Params.OverrideLevel = Actor->GetLevel();

		// add
		FTransform SpawnTransform;
		SpawnTransform.SetLocation(Location);
		SpawnTransform.SetRotation(FQuat(Rotation));
		SpawnTransform.SetScale3D(Scale);

		return World->SpawnActor(Class, &SpawnTransform, Params);
	}
};

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_SpawnActor_Addon((int32)FAngelscriptBinds::EOrder::Late + 150, []
{
	FAngelscriptBinds::BindGlobalFunction(
	  "AActor SpawnActor_Addon(const TSubclassOf<AActor>& Class, const FVector& Location = FVector::ZeroVector, const FRotator& Rotation = FRotator::ZeroRotator, const FVector& Scale = FVector::OneVector, const FName& Name = NAME_None, bool bDeferredSpawn = false, ULevel Level = nullptr, const ESpawnActorCollisionHandlingMethod& SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::Undefined, const ESpawnActorScaleMethod& TransformScaleMethod = ESpawnActorScaleMethod::MultiplyWithRoot, AActor Owner = nullptr)",
		FUNC(FAngelscriptActorAddonBinds::SpawnActor_Addon));
	FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(0);
});

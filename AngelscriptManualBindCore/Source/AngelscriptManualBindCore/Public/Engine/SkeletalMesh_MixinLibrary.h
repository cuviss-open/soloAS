// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Origin bug fixed: SetNumSourceModels ignored its argument and hardcoded 0;
// the migrated version forwards InNumSourceModels (see report.zh.md).
#pragma once

#include "Runtime/Launch/Resources/Version.h"
#include "CoreMinimal.h"
#include "AngelscriptManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"

#include "SkeletalMesh_MixinLibrary.generated.h"

UCLASS(Meta = (ScriptMixin = "USkeletalMesh"))
class ANGELSCRIPTMANUALBINDCORE_API USkeletalMesh_MixinLibrary : public UObject
{
	GENERATED_BODY()

public:
	/*
	 * Add New LOD info entry with entry
	 *
	 * This is used by import code, where they want to override this
	 *
	 * @param NewLODInfo : new LOD info to be added
	 */
	UFUNCTION(ScriptCallable)
	static void AddLODInfoWithNewLODInfo(USkeletalMesh* Object, const FSkeletalMeshLODInfo& NewLODInfo)
	{
		Object->AddLODInfo(NewLODInfo);
	}

	/*
	 * Remove LOD info of given index
	 */
	UFUNCTION(ScriptCallable)
	static void RemoveSourceModel(USkeletalMesh* Object, const int32 Index)
	{
// SOLOAS-COMPAT-BEGIN(<5.7) Older engines keep source-model mutators private [test: Editor build]
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 7
		FAngelscriptManager::Throw("RemoveSourceModel requires Unreal Engine 5.7 or later.");
#else
		Object->RemoveSourceModel(Index);
#endif
// SOLOAS-COMPAT-END
	}

	/** Set the number of source models. If adding more LODs than currently exist, empty LODs will be created
	 *  to fill in the gap. If the new size is smaller than the existing LODs, the source geometry for LODs
	 *  at and higher than the number given will be thrown away.
	 *
	 *  Origin bug: the original project implementation called Object->SetNumSourceModels(0), discarding the
	 *  InNumSourceModels argument and always clearing all source models. Fixed here to forward
	 *  the argument.
	 */
	UFUNCTION(ScriptCallable)
	static void SetNumSourceModels(USkeletalMesh* Object, const int32 InNumSourceModels)
	{
// SOLOAS-COMPAT-BEGIN(<5.7) Older engines keep source-model mutators private [test: Editor build]
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 7
		FAngelscriptManager::Throw("SetNumSourceModels requires Unreal Engine 5.7 or later.");
#else
		Object->SetNumSourceModels(InNumSourceModels);
#endif
// SOLOAS-COMPAT-END
	}

	/*
	 * Get LODInfo of the given index non-const. USkinnedAsset interface.
	 */
	UFUNCTION(ScriptCallable)
	static FSkeletalMeshLODInfo& GetLODInfo(USkeletalMesh* Object, const int32 Index)
	{
		if (const auto& Info = Object->GetLODInfo(Index))
		{
			return *Info;
		}
		static FSkeletalMeshLODInfo EmptySkeletalMeshLODInfo{};
		return EmptySkeletalMeshLODInfo;
	}

	/*
	 * Get LODInfo of the given index const. USkinnedAsset interface.
	 */
	UFUNCTION(ScriptCallable)
	static const FSkeletalMeshLODInfo& GetLODInfoConst(const USkeletalMesh* Object, const int32 Index)
	{
		if (const auto& Info = Object->GetLODInfo(Index))
		{
			return *Info;
		}
		static FSkeletalMeshLODInfo EmptySkeletalMeshLODInfo{};
		return EmptySkeletalMeshLODInfo;
	}
};

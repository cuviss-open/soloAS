// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.

#include "AngelscriptBinds.h"
#include "Engine/SkeletalMesh.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_USkeletalMesh_LOD(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds Bind = FAngelscriptBinds::ExistingClass("USkeletalMesh");
	Bind.Method("FSkeletalMeshLODInfo& AddLODInfo()", [](USkeletalMesh* Mesh) -> FSkeletalMeshLODInfo& { return Mesh->AddLODInfo(); });
	Bind.Method("int32 GetLODNum() const", [](const USkeletalMesh* Mesh) { return Mesh->GetLODNum(); });
});

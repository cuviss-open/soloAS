// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once
#include "CoreMinimal.h"

namespace SoloASCoreExtensions::ScriptVirtuals
{
enum class EResult : uint8 { Missing, Succeeded, Failed };
struct FMethod
{
    const TCHAR* QualifiedName;
    const ANSICHAR* Declaration;
    const TCHAR* FallbackSource;
};
// Generated modules register only compiled native adapters, before script startup.
SOLOASCOREEXTENSIONS_API void RegisterAdapter(const TCHAR* Id, UClass* Native, UClass* Shim,
    TConstArrayView<const UClass*> Interfaces, TConstArrayView<FMethod> Methods, const TCHAR* Configuration);
// Called before script-interface lowering; keeps native adapter interfaces out of
// the independent script-interface forwarding mechanism.
SOLOASCOREEXTENSIONS_API bool IsNativeVirtualInterface(const FString& Name);
SOLOASCOREEXTENSIONS_API void UnregisterAdapter(UClass* Shim);
// Object arguments contain the UObject pointer itself; value arguments point to the value.
// References use SetArgAddress; by-value object/value parameters use SetArgObject.
struct FArgument { void* Value; bool bReference = false; };
SOLOASCOREEXTENSIONS_API EResult TryInvoke(UObject* Object, const TCHAR* QualifiedName,
    const ANSICHAR* Declaration, TConstArrayView<FArgument> Arguments = {}, void* ReturnValue = nullptr);
void Start();
void Stop();
}

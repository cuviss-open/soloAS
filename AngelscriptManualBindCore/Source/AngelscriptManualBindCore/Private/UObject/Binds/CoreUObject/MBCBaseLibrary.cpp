// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "UObject/MBCBaseLibrary.h"

UObject* UMBCBaseLibrary::BP_StaticLoadObject(UClass* Class, UObject* InOuter,
                                              const FString& Name)
{
	if (!Class || Name.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("LoadObjectByPath: Invalid input."));
		return nullptr;
	}

	return StaticLoadObject(Class, InOuter, *Name);
}

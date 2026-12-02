// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "CoreMinimal.h"

namespace SoloASDeveloperTools
{
bool WriteVSCodeWorkspace(const FString& File, FString& Error);
void OpenVSCodeWorkspace();
}

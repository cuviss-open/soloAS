// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class UToolMenu;

namespace SoloASDeveloperTools
{
void PopulateMcpMenu(UToolMenu* Menu);
bool BuildMcpConfiguration(const FString& Host, const FString& Engine, const FString& Project, int32 Port, FString& Out);
// Engine root (the directory that contains Engine/), absolute, without a trailing slash: the value --engine expects.
FString CurrentMcpEngineArgument();
// The configuration the "Copy MCP configuration" command puts on the clipboard for the running editor and project.
bool BuildCurrentMcpConfiguration(const FString& Host, FString& Out);
}

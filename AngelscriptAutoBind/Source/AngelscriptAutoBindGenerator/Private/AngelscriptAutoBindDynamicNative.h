// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace AngelscriptAutoBind::DynamicNative
{
enum class EValueKind : uint8
{
	Void, Bool, Int8, UInt8, Int16, UInt16, Int32, UInt32, Int64, UInt64, Float, Double, Object, Value
};

struct FSignature
{
	EValueKind Return = EValueKind::Void;
	TArray<EValueKind> Parameters;
	FString ReturnClass;
	TArray<FString> ParameterClasses;
	bool bMethod = false;
	bool bDataMember = false;
};

/** Consumes collector facts, never C++ spelling heuristics for object/aggregate ABI. */
bool QualifySignature(const FJsonObject& Symbol, const TSet<FString>& ObjectClasses,
	FSignature& Out, FString& Reason);

void Install();
TArray<FString> CoverageSummary();
}

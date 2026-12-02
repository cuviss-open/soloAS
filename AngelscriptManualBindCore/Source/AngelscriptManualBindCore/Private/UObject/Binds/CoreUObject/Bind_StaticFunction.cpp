// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// CombineDataValidationResults is declared in UObject/UObjectGlobals.h;
// EDataValidationResult is a UENUM(BlueprintType) auto-bound by the Runtime.

#include "AngelscriptBinds.h"

#include "UObject/UObjectGlobals.h"

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_CombineDataValidationResults((int32)FAngelscriptBinds::EOrder::Normal, []
{
	FAngelscriptBinds::BindGlobalFunction(
		"EDataValidationResult CombineDataValidationResults(EDataValidationResult Result1, EDataValidationResult Result2)",
		FUNC(CombineDataValidationResults));
	FAngelscriptBinds::SetPreviousBindArgumentDeterminesOutputType(0);
});

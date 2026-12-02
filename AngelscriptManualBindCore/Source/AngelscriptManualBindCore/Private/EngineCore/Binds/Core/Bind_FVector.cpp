// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The Runtime binds FVector opMul(float64) but has no opMul_r; this adds the
// reverse operator so `float64 * FVector` works in script.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "CoreMinimal.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FVector_Addon(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1000, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FVector");

	ThisBind.Method("FVector opMul_r(const float64 Scale)", [](const FVector& V, const double Scale) -> FVector
	{
		return V * Scale;
	});
});

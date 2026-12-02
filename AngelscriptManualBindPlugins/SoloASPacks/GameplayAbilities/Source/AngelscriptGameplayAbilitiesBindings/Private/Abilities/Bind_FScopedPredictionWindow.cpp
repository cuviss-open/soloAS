// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// RAII plain C++ struct: no default construction and no copy at the
// FAngelscriptType level; the destructor (which restores the prediction key)
// runs when the script-side value goes out of scope.
//
// Deviation from origin: the origin lambdas carried C++ default arguments
// (`const bool InSetReplicatedPredictionKey = true`). Default arguments do not
// change the bound function-pointer type, so the binding thunk would read the
// full formal parameter list; they are removed from the C++ signatures here.
// The defaults stay in the AS-visible declaration strings only.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "GameplayPrediction.h"

#include "Shared/ManualBindHelpers.h"

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FScopedPredictionWindow)

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FScopedPredictionWindow(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 8, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FScopedPredictionWindow");

	ThisBind.Constructor("void f(UAbilitySystemComponent& AbilitySystemComponent, const FPredictionKey InPredictionKey, const bool InSetReplicatedPredictionKey = true)", [](FScopedPredictionWindow* Address, UAbilitySystemComponent* AbilitySystemComponent, const FPredictionKey InPredictionKey, const bool InSetReplicatedPredictionKey)
	{
		new(Address) FScopedPredictionWindow(AbilitySystemComponent, InPredictionKey, InSetReplicatedPredictionKey);
	});
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FScopedPredictionWindow");

	ThisBind.Constructor("void f(UAbilitySystemComponent& AbilitySystemComponent, const bool CanGenerateNewKey=true)", [](FScopedPredictionWindow* Address, UAbilitySystemComponent* AbilitySystemComponent, const bool CanGenerateNewKey)
	{
		new(Address) FScopedPredictionWindow(AbilitySystemComponent, CanGenerateNewKey);
	});
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FScopedPredictionWindow");
});

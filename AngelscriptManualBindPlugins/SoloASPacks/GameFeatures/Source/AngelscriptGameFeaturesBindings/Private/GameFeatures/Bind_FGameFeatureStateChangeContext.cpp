// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Binds the six plain C++ state-change context structs from
// GameFeaturesSubsystem.h (base FGameFeatureStateChangeContext plus the five
// derived contexts). The native contexts are borrowed and cannot be copied.
//
// Deliberate deviations from the origin file, per the batch plan:
//  - The type declarations go through MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT
//    (Binds/ManualBindHelpers.h), the Manual-side equivalent of the origin
//    no-construct/no-copy plain-struct declaration macro.
//  - Methods bind through lambdas instead of METHODPR_TRIVIAL: for the five
//    derived contexts ShouldApplyUsingOtherContext is inherited with the
//    base-class signature, and the origin's member-pointer cast relied on
//    reinterpret semantics. The lambdas call the real inherited methods and
//    keep every AS-visible declaration string verbatim.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include "Engine/Engine.h"
#include "GameFeaturesSubsystem.h"

#include "Shared/ManualBindHelpers.h"

// Base-context methods at Late + 100, mirroring the origin's per-type macro.
// "OpEquals" (capital O) is the origin spelling: a plain method, not an
// operator mapping; kept verbatim.
#define MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(TypeToBind) \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, [] \
	{ \
		FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(#TypeToBind); \
\
		ThisBind.Method("void SetRequiredWorldContextHandle(FName Handle)", [](TypeToBind& Address, FName Handle) \
		{ \
			Address.SetRequiredWorldContextHandle(Handle); \
		}); \
		SCRIPT_BIND_DOCUMENTATION( \
			"Sets a specific world context handle to limit changes to\n"); \
\
		ThisBind.Method("bool ShouldApplyToWorldContext(const FWorldContext& WorldContext) const", [](const TypeToBind& Address, const FWorldContext& WorldContext) \
		{ \
			return Address.ShouldApplyToWorldContext(WorldContext); \
		}); \
		SCRIPT_BIND_DOCUMENTATION( \
			"Sees if the specific world context matches the application rules\n"); \
\
		ThisBind.Method("bool ShouldApplyUsingOtherContext(const " #TypeToBind "& OtherContext) const", [](const TypeToBind& Address, const TypeToBind& OtherContext) \
		{ \
			return Address.ShouldApplyUsingOtherContext(OtherContext); \
		}); \
		SCRIPT_BIND_DOCUMENTATION( \
			"True if events bound using this context should apply when using other context\n"); \
\
		ThisBind.Method("const FGameFeatureStateChangeContext& ToTopContext() const", [](const TypeToBind& Address) -> const FGameFeatureStateChangeContext& \
		{ \
			return Address; \
		}); \
		ThisBind.Method("bool opEquals(const " #TypeToBind "& OtherContext) const", [](const TypeToBind& Address, const TypeToBind& OtherContext) \
		{ \
			return &Address == &OtherContext; \
		}); \
		ThisBind.Method("bool IsValid() const", [](const TypeToBind&) { return true; }); \
\
		ThisBind.Method("bool OpEquals(const " #TypeToBind "& OtherContext) const", [](const TypeToBind& Address, const TypeToBind& OtherContext) \
		{ \
			return Address == OtherContext; \
		}); \
		SCRIPT_BIND_DOCUMENTATION( \
			"Check if this has the exact same state change application rules\n"); \
	});

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FGameFeatureStateChangeContext)
MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(FGameFeatureStateChangeContext)

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FGameFeatureActivatingContext)
MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(FGameFeatureActivatingContext)

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FGameFeatureDeactivatingContext)
MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(FGameFeatureDeactivatingContext)

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FGameFeaturePauseStateChangeContext)
MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(FGameFeaturePauseStateChangeContext)

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FGameFeaturePostMountingContext)
MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(FGameFeaturePostMountingContext)

MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(FGameFeaturePreMountingContext)
MANUAL_BIND_GAMEFEATURE_CONTEXT_METHODS(FGameFeaturePreMountingContext)

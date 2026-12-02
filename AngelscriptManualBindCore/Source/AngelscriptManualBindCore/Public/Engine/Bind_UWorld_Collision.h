// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Value wrappers around the engine async-trace handle/datum structs, plus the
// two dynamic delegates consumed by the UWorld async collision query family.
//
// keep-as-is: the wrappers stay reflected USTRUCTs and are NOT migrated to the
// manual plain-struct helper. The dynamic delegate signatures below are
// reflected through UHT, which requires every delegate parameter type to
// provide a static struct; a plain-struct wrapper has no reflected type, so
// the delegate signature function could not be generated. The reflection pass
// auto-binds the wrappers to AS, and Bind_UWorld_Collision.cpp only adds the
// handle/datum member properties, matching the origin registration shape.
#pragma once

#include "CoreMinimal.h"
#include "Engine/OverlapResult.h"
#include "CollisionQueryParams.h"
#include "WorldCollision.h"

#include "Bind_UWorld_Collision.generated.h"

USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCORE_API FTraceHandleWrapper
{
	GENERATED_BODY()

	FTraceHandleWrapper() {}
	FTraceHandleWrapper(const FTraceHandle& InTraceHandle)
		: TraceHandle(InTraceHandle) {}
	FTraceHandleWrapper(FTraceHandle& InTraceHandle)
		: TraceHandle(InTraceHandle) {}

	FTraceHandle TraceHandle;
};

USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCORE_API FTraceDatumWrapper
{
	GENERATED_BODY()

	FTraceDatumWrapper() {}
	FTraceDatumWrapper(const FTraceDatum& InTraceDatum)
		: TraceDatum(InTraceDatum) {}
	FTraceDatumWrapper(FTraceDatum& InTraceDatum)
		: TraceDatum(InTraceDatum) {}

	FTraceDatum TraceDatum;
};

USTRUCT(BlueprintType)
struct ANGELSCRIPTMANUALBINDCORE_API FOverlapDatumWrapper
{
	GENERATED_BODY()

	FOverlapDatumWrapper() {}
	FOverlapDatumWrapper(const FOverlapDatum& InOverlapDatum)
		: OverlapDatum(InOverlapDatum) {}
	FOverlapDatumWrapper(FOverlapDatum& InOverlapDatum)
		: OverlapDatum(InOverlapDatum) {}

	FOverlapDatum OverlapDatum;
};

/**
 * Trace/sweep completion delegate for the async query family. Declared in the
 * origin dynamic-delegate form so the AS-visible name stays verbatim; no
 * mirror variant is added.
 */
DECLARE_DYNAMIC_DELEGATE_TwoParams(FTraceDelegate_Dynamic, const FTraceHandleWrapper&, TraceHandle, const FTraceDatumWrapper&, TraceDatum);

/** Overlap completion delegate for the async query family. */
DECLARE_DYNAMIC_DELEGATE_TwoParams(FOverlapDelegate_Dynamic, const FTraceHandleWrapper&, TraceHandle, const FOverlapDatumWrapper&, TraceDatum);

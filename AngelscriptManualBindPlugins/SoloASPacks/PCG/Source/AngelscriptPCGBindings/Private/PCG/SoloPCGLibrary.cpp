// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Batch B7k scope: definition of the single GetTargetActor entry; the body is
// a verbatim pass-through onto FPCGContext::GetTargetActor, same as the
// origin inline body.

#include "SoloPCGLibrary.h"

AActor* USoloPCGLibrary::GetTargetActor(FPCGContext& Context, UPCGSpatialData* InSpatialData)
{
	return Context.GetTargetActor(InSpatialData);
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Deviation from origin: the origin returned its own TRawPtr<FProperty> raw-pointer
// wrapper; here every AS TRawPtr<T> view is a Foundation FScriptBorrowedPointer
// minted from a process-local pointer lease (see the cpp).
#pragma once

#include "CoreMinimal.h"
#include "UObject/UnrealType.h"

#include "AngelscriptManualBindCoreFoundationPointers.h"

namespace AngelscriptAutoBind::Manual
{
	/**
	 * Deferred half of the Bind_FProperty migration. Every AS declaration that
	 * mentions TRawPtr<...> can only resolve after the Foundation pointer pass
	 * has run, which happens inside the Adapter's PreCompile callback; the
	 * Manual module invokes this from the Adapter's post-Foundation-pass
	 * callback list so the template instantiations exist. Runs at most
	 * once per script engine instance. Game thread only.
	 */
	void RegisterBind_FPropertyDeferred();
}

/** Field iterator value type backing the AS TFieldIterator<FProperty> template instance. */
struct ANGELSCRIPTMANUALBINDCORE_API FFieldIterator : TFieldIterator<FProperty>
{
	using TFieldIterator<FProperty>::TFieldIterator;

	FORCEINLINE bool CanProceed() const
	{
		return operator bool();
	}

	static void Construct(FFieldIterator& Iterator, const UStruct* InStruct);

	static void ConstructWithFlag(FFieldIterator& Iterator, const UStruct* InStruct, const EFieldIterationFlags Flags);

	// Proceed, and return a view of the pre-increment property, == take *It then ++It.
	AngelscriptAutoBind::Foundation::FScriptBorrowedPointer Proceed();

	// ++It
	static FFieldIterator& opPreInc(FFieldIterator& Iterator);

	// *It
	static AngelscriptAutoBind::Foundation::FScriptBorrowedPointer Deref(FFieldIterator& Iterator);
};

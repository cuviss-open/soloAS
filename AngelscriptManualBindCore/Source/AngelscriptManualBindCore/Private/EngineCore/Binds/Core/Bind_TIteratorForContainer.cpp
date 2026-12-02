// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// The Runtime declares TArrayIterator<T>/TArrayConstIterator<T> with
// opAssign/CanProceed/Proceed but no opPreInc/Deref; this adds them.

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptManager.h"

#include "AngelscriptBinds/Bind_TArray_Structs.h"

namespace TArrayIterator
{
	// ++It
	FArrayIterator& opPreInc(FArrayIterator& Iterator)
	{
		uint32 Num = (uint32)Iterator.Array->Num();
		if (Iterator.Index >= Num)
		{
			FAngelscriptManager::Throw("Iterator out of bounds.");
			return Iterator;
		}

		Iterator.Index += 1;
		Iterator.bCanProceed = Iterator.Index < Num;

		return Iterator;
	}

	void* Deref(FArrayIterator& Iterator)
	{
		return (void*)((SIZE_T)Iterator.Array->GetData() + ((SIZE_T)Iterator.Stride * Iterator.Index));
	}
}

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_TArrayIterator_AddOn((int32)FAngelscriptBinds::EOrder::Late + 10, []
{
	auto TArrayIterator_ = FAngelscriptBinds::ExistingClass("TArrayIterator<T>");

	TArrayIterator_.Method("TArrayIterator<T>& opPreInc()", &TArrayIterator::opPreInc);

	TArrayIterator_.Method("T& Deref()", &TArrayIterator::Deref);

	auto TArrayConstIterator_ = FAngelscriptBinds::ExistingClass("TArrayConstIterator<T>");

	TArrayConstIterator_.Method("TArrayConstIterator<T>& opPreInc()", &TArrayIterator::opPreInc);

	TArrayConstIterator_.Method("const T& Deref()", &TArrayIterator::Deref);
});

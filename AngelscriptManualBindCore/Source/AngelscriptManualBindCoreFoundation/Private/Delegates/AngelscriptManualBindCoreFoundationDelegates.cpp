// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreFoundationDelegates.h"

#include "AngelscriptManager.h"
#include "UObject/UnrealType.h"
#include <atomic>

namespace AngelscriptAutoBind::Foundation
{
	uint64 AllocateNativeDelegateIdentity()
	{
		static std::atomic<uint64> Next{uint64(1) << 63};
		return Next.fetch_add(1, std::memory_order_relaxed);
	}

	void ReportNativeDelegateWarning(const TCHAR* Message)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s"), Message);
	}

	bool ValidateNativeDelegateFunction(UObject* Object, FName Name, int32 IntegerArguments, bool bIntegerReturn)
	{
		if (!IsInGameThread() || !IsValid(Object)) return false;
		UFunction* Function = Object->FindFunction(Name);
		int32 Arguments = 0;
		bool bReturn = false;
		bool bMatches = Function != nullptr;
		if (Function)
		{
			for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
			{
				FProperty* Property = *It;
				bMatches &= Property->IsA<FIntProperty>() && Property->ArrayDim == 1
					&& !Property->HasAnyPropertyFlags(CPF_ReferenceParm)
					&& (Property->HasAnyPropertyFlags(CPF_ReturnParm) || !Property->HasAnyPropertyFlags(CPF_OutParm));
				if (Property->HasAnyPropertyFlags(CPF_ReturnParm)) bReturn = true;
				else ++Arguments;
			}
		}
		if (!bMatches || Arguments != IntegerArguments || bReturn != bIntegerReturn)
		{
			ReportNativeDelegateWarning(TEXT("Native delegate rejected a UFunction signature mismatch"));
			return false;
		}
		return true;
	}

	void ReportNativeDelegateError(const ANSICHAR* Message)
	{
		FAngelscriptManager::Throw(Message);
	}
}

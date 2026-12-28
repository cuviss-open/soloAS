#pragma once
#include "CoreMinimal.h"
#include "AngelscriptManager.h"

struct FScriptStatID
{
	TStatId StatID;

#if STATS
	FScriptStatID(const FName& Name);
#elif ENABLE_STATNAMEDEVENTS
	FScriptStatID(const FName& Name)
	{
		FString NameStr = Name.ToString();

		const auto& ConversionData = StringCast<PROFILER_CHAR>(*NameStr);
		const int32 NumStorageChars = (ConversionData.Length() + 1);	//length doesn't include null terminator

		auto* StoragePtr = new PROFILER_CHAR[NumStorageChars];
		FMemory::Memcpy(StoragePtr, ConversionData.Get(), NumStorageChars * sizeof(PROFILER_CHAR));
		
		StatID = TStatId(StoragePtr);
	}
#else
	FScriptStatID(const FName& Name)
	{}
#endif
};

struct FScriptScopeCycleCounter
{
	FScopeCycleCounter Counter;

	FScriptScopeCycleCounter(const FScriptStatID& StatID)
		: Counter(StatID.StatID)
	{
	}

	FScriptScopeCycleCounter(const UObject* Object)
		: Counter(Object != nullptr ? Object->GetStatID() : TStatId())
	{
	}
};

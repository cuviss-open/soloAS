#include "AngelscriptBinds/Bind_Stats.h"
#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
#include "Helper_CppType.h"
#include "AngelscriptInclude.h"

DECLARE_STATS_GROUP(TEXT("Angelscript"), STATGROUP_Angelscript, STATCAT_Advanced);

#if STATS
FScriptStatID::FScriptStatID(const FName& Name)
{
	FString NameStr = Name.ToString();
	StatID = FDynamicStats::CreateStatId<FStatGroup_STATGROUP_Angelscript>( NameStr );
}
#endif

struct FScriptStatIDType : FAngelscriptType
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("FStatID");
	}

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = TEXT("FScriptStatID");
		OutCppForm.CppHeader = TEXT("#include \"AngelscriptBinds/Bind_Stats.h\"");
		return true;
	}

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override
	{
		return sizeof(FScriptStatID);
	}

	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const
	{
		return alignof(FScriptStatID);
	}
};

struct FScriptScopeCycleCounterType : FAngelscriptType
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("FScopeCycleCounter");
	}

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = TEXT("FScriptScopeCycleCounter");
		OutCppForm.CppHeader = TEXT("#include \"AngelscriptBinds/Bind_Stats.h\"");
		return true;
	}

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override
	{
		return sizeof(FScriptScopeCycleCounter);
	}

	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const
	{
		return alignof(FScriptScopeCycleCounter);
	}
};

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_Stats([]
{
	FBindFlags StatFlags;
	auto FStatID_ = FAngelscriptBinds::ValueClass<FScriptStatID>("FStatID", StatFlags);
	FStatID_.DisallowAsLocalVariable();

	FAngelscriptType::Register(FStatID_, new FScriptStatIDType());

	FStatID_.Constructor("void f(const FName& Name)",
	[](FScriptStatID* Counter, const FName& Name)
	{
		new(Counter) FScriptStatID(Name);
	});
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(FStatID_, "FScriptStatID");
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);

	FStatID_.Destructor("void f()",
	[](FScriptStatID* Counter)
	{
		Counter->~FScriptStatID();
	});
	SCRIPT_TRIVIAL_NATIVE_DESTRUCTOR(FStatID_, "FScriptStatID");

	FBindFlags CounterFlags;
	auto FScopeCycleCounter_ = FAngelscriptBinds::ValueClass<FScriptScopeCycleCounter>("FScopeCycleCounter", CounterFlags);
	FAngelscriptType::Register(FScopeCycleCounter_, new FScriptScopeCycleCounterType());

	FScopeCycleCounter_.Constructor("void f(const FStatID& Stat)",
	[](FScriptScopeCycleCounter* Counter, const FScriptStatID& Stat)
	{
		new(Counter) FScriptScopeCycleCounter(Stat);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(FScopeCycleCounter_, "FScriptScopeCycleCounter");
#if !STATS && !ENABLE_STATNAMEDEVENTS
	FAngelscriptBinds::CompileOutPreviousBind();
#endif

	FScopeCycleCounter_.Constructor("void f(const UObject Object)",
	[](FScriptScopeCycleCounter* Counter, const UObject* Object)
	{
		new(Counter) FScriptScopeCycleCounter(Object);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(FScopeCycleCounter_, "FScriptScopeCycleCounter");
#if !STATS && !ENABLE_STATNAMEDEVENTS
	FAngelscriptBinds::CompileOutPreviousBind();
#endif

	FScopeCycleCounter_.Destructor("void f()",
	[](FScriptScopeCycleCounter* Counter)
	{
		Counter->~FScriptScopeCycleCounter();
	});
	SCRIPT_TRIVIAL_NATIVE_DESTRUCTOR(FScopeCycleCounter_, "FScriptScopeCycleCounter");
#if !STATS && !ENABLE_STATNAMEDEVENTS
	FAngelscriptBinds::CompileOutPreviousBind();
#endif
});

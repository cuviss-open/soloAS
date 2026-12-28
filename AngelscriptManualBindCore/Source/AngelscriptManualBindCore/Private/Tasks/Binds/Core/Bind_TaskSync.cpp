// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// B3 synchronization: FCancellationToken and the FAtomic* family.
#include "Bind_TaskSystem.h"

#include "Shared/ManualBindHelpers.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

#include <atomic>

// === Local plain-struct helper: constructible but not copyable ==============
template<typename NativeType>
struct TManualCppType_WithoutCopy : public FAngelscriptType
{
	bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return false; }
	bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override {}

	bool CanCompare(const FAngelscriptTypeUsage& Usage) const override
	{
		return TModels<CEqualityComparable, NativeType>::Value;
	}
	bool IsValueEqual(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		if constexpr (TModels<CEqualityComparable, NativeType>::Value)
		{
			return *(NativeType*)DestinationPtr == *(NativeType*)SourcePtr;
		}
		return false;
	}

	bool CanConstruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedConstruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		new(DestinationPtr) NativeType();
	}

	bool CanDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void DestructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		((NativeType*)DestinationPtr)->~NativeType();
	}

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override { return sizeof(NativeType); }
	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const override { return alignof(NativeType); }

	bool CanHashValue(const FAngelscriptTypeUsage& Usage) const override
	{
		return TModels<CGetTypeHashable, NativeType>::Value;
	}
	uint32 GetHash(const FAngelscriptTypeUsage& Usage, const void* Address) const override
	{
		if constexpr (TModels<CGetTypeHashable, NativeType>::Value)
		{
			return GetTypeHash(*(NativeType*)Address);
		}
		return 0;
	}
};

#define B3_DECLARE_PLAIN_TYPE(TypeToBind, TypeTemplate) \
	struct FManualAngelscriptType_##TypeToBind : TypeTemplate<TypeToBind> \
	{ \
		virtual FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT(#TypeToBind); } \
		virtual bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override \
		{ \
			OutCppForm.CppType = GetAngelscriptTypeName(Usage); \
			return true; \
		} \
	};

#define B3_BIND_PLAIN_STRUCT_WITHOUT_COPY(TypeToBind, Documentation) \
	B3_DECLARE_PLAIN_TYPE(TypeToBind, TManualCppType_WithoutCopy) \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind##_Declaration(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, [] \
	{ \
		FBindFlags Flags; \
		Flags.bPOD = false; \
		FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<TypeToBind>(#TypeToBind, Flags); \
		FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_##TypeToBind()); \
		FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT(Documentation)); \
	});

// === FCancellationToken =====================================================
struct FManualAngelscriptType_FCancellationToken : TManualCppType_WithoutCopy<FCancellationToken>
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override { return TEXT("FCancellationToken"); }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		OutCppForm.CppType = GetAngelscriptTypeName(Usage);
		OutCppForm.CppHeader = TEXT("#include \"Tasks/Bind_TaskSystem.h\"");
		return true;
	}
};
AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FCancellationToken_Declaration(
	static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, []
{
	FBindFlags Flags;
	Flags.bPOD = false;
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<FCancellationToken>("FCancellationToken", Flags);
	FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_FCancellationToken());
	FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT("support for canceling tasks mid-execution\n"
	"no way to cancel a task to skip its execution completely\n"
	"canceling a task doesn't affect its subsequents (unless they use the same cancellation token instance)"));
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FCancellationToken(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FCancellationToken");

	ThisBind.Constructor("void f()", [](FCancellationToken* This)
	{
		new(This) FCancellationToken();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FCancellationToken");

	ThisBind.Method("void Cancel()", METHOD_TRIVIAL(FCancellationToken, Cancel));
	ThisBind.Method("bool IsCanceled() const", METHOD_TRIVIAL(FCancellationToken, IsCanceled));
});

// === std::atomic<T> aliases and common binds ================================
using FAtomicBool = std::atomic<bool>;
using FAtomicInt = std::atomic<int32>;
using FAtomicFloat32 = std::atomic<float>;
using FAtomicFloat64 = std::atomic<double>;

template<typename T>
static FString GetAtomicTypeName();
template<> FString GetAtomicTypeName<bool>() { return TEXT("bool"); }
template<> FString GetAtomicTypeName<int32>() { return TEXT("int"); }
template<> FString GetAtomicTypeName<float>() { return TEXT("float32"); }
template<> FString GetAtomicTypeName<double>() { return TEXT("float64"); }

template<typename T>
static void Bind_FAtomicType_Common(FAngelscriptBinds& ThisBind)
{
	using AtomicType = std::atomic<T>;
	const FString TypeName = GetAtomicTypeName<T>();

	ThisBind.Constructor("void f()", [](AtomicType* This)
	{
		new(This) AtomicType();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);

	// keep-with-fix: the origin hard-coded FAtomicInt here, which wrote an
	// atomic<int> into the storage of bool/float/double.
	ThisBind.Constructor(FString::Printf(TEXT("void f(const %s InValue)"), *TypeName), [](AtomicType* This, const T InValue)
	{
		new(This) AtomicType(InValue);
	});

	ThisBind.Method(FString::Printf(TEXT("%s load() const"), *TypeName), [](const AtomicType& This)
	{
		return This.load();
	});
	SCRIPT_BIND_DOCUMENTATION("load with sequential consistency");

	ThisBind.Method(FString::Printf(TEXT("void store(const %s InValue)"), *TypeName), [](AtomicType& This, const T InValue)
	{
		This.store(InValue);
	});
	SCRIPT_BIND_DOCUMENTATION("store with sequential consistency");

	ThisBind.Method(FString::Printf(TEXT("%s exchange(const %s InValue)"), *TypeName, *TypeName), [](AtomicType& This, const T InValue)
	{
		return This.exchange(InValue);
	});
	SCRIPT_BIND_DOCUMENTATION("exchange, return old value");

	ThisBind.Method(FString::Printf(TEXT("bool compare_exchange_weak(%s& Expected, const %s Desired)"), *TypeName, *TypeName), [](AtomicType& This, T& Expected, const T Desired)
	{
		return This.compare_exchange_weak(Expected, Desired);
	});
	SCRIPT_BIND_DOCUMENTATION("CAS");

	ThisBind.Method(FString::Printf(TEXT("bool compare_exchange_strong(%s& Expected, const %s Desired)"), *TypeName, *TypeName), [](AtomicType& This, T& Expected, const T Desired)
	{
		return This.compare_exchange_strong(Expected, Desired);
	});
	SCRIPT_BIND_DOCUMENTATION("CAS");

	if constexpr (!std::is_same_v<T, bool>)
	{
		ThisBind.Method(FString::Printf(TEXT("%s fetch_add(const %s InValue)"), *TypeName, *TypeName), [](AtomicType& This, const T InValue)
		{
			return This.fetch_add(InValue);
		});
		SCRIPT_BIND_DOCUMENTATION("fetch_add, return old value");

		ThisBind.Method(FString::Printf(TEXT("%s fetch_sub(const %s InValue)"), *TypeName, *TypeName), [](AtomicType& This, const T InValue)
		{
			return This.fetch_sub(InValue);
		});
		SCRIPT_BIND_DOCUMENTATION("fetch_sub, return old value");
	}
}

B3_BIND_PLAIN_STRUCT_WITHOUT_COPY(FAtomicBool, "std::atomic<bool>")
B3_BIND_PLAIN_STRUCT_WITHOUT_COPY(FAtomicInt, "std::atomic<int>")
B3_BIND_PLAIN_STRUCT_WITHOUT_COPY(FAtomicFloat32, "std::atomic<float>")
B3_BIND_PLAIN_STRUCT_WITHOUT_COPY(FAtomicFloat64, "std::atomic<double>")

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FAtomicInt_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FAtomicInt");
	Bind_FAtomicType_Common<int32>(ThisBind);

	ThisBind.Method("int opPostInc()", [](FAtomicInt& This){ return This++; });
	SCRIPT_BIND_DOCUMENTATION("i++, return old value");

	ThisBind.Method("int opPostDec()", [](FAtomicInt& This){ return This--; });
	SCRIPT_BIND_DOCUMENTATION("i--, return old value");

	ThisBind.Method("int opPreInc()", [](FAtomicInt& This){ return ++This; });
	SCRIPT_BIND_DOCUMENTATION("++i, return new value");

	ThisBind.Method("int opPreDec()", [](FAtomicInt& This){ return --This; });
	SCRIPT_BIND_DOCUMENTATION("--i, return new value");
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FAtomicFloat32_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FAtomicFloat32");
	Bind_FAtomicType_Common<float>(ThisBind);
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FAtomicFloat64_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FAtomicFloat64");
	Bind_FAtomicType_Common<double>(ThisBind);
});

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_FAtomicBool_Method(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1, []
{
	auto ThisBind = FAngelscriptBinds::ExistingClass("FAtomicBool");
	Bind_FAtomicType_Common<bool>(ThisBind);
});

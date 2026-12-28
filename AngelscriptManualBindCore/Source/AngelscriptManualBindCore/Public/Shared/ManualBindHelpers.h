// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// Local replacement for the original project Bind_Helper.h plain-struct helpers,
// rebuilt against the Runtime PUBLIC FAngelscriptType surface only.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptBinds.h"
#include "AngelscriptType.h"
#include "AngelscriptDocs.h"
#include "Shared/Templates/AngelscriptNativeStruct.h"

#include "Concepts/GetTypeHashable.h"
#include "Concepts/EqualityComparable.h"

// Full value semantics, equivalent to the Runtime-private plain-struct helper
// used by the original project legacy registration macrongelscriptType macro.
template<typename NativeType>
struct TManualCppType : public FAngelscriptType
{
	bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		*(NativeType*)DestinationPtr = *(NativeType*)SourcePtr;
	}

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
		else
		{
			return false;
		}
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

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override
	{
		return sizeof(NativeType);
	}

	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const override
	{
		return alignof(NativeType);
	}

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
		else
		{
			return 0;
		}
	}

	bool HasIntrusiveUnsetOptionalState(const FAngelscriptTypeUsage& Usage) const override
	{
		return ::HasIntrusiveUnsetOptionalState<NativeType>();
	}

	void InitializeIntrusiveUnsetOptionalValue(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		if constexpr (::HasIntrusiveUnsetOptionalState<NativeType>())
		{
			new(OptionalPtr) TOptional<NativeType>();
		}
		else
		{
			check(false);
		}
	}

	bool IsIntrusiveOptionalValueSet(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		if constexpr (::HasIntrusiveUnsetOptionalState<NativeType>())
		{
			return ((TOptional<NativeType>*)OptionalPtr)->IsSet();
		}
		check(false);
		return false;
	}

	void ClearIntrusiveOptionalValue(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		if constexpr (::HasIntrusiveUnsetOptionalState<NativeType>())
		{
			((TOptional<NativeType>*)OptionalPtr)->Reset();
		}
		else
		{
			check(false);
		}
	}
};

// No default construction and no copy at the FAngelscriptType level;
// equivalent to the original project no-construct/no-copy plain-struct helper
// used by legacy registration macrongelscriptType_WithoutConstruct.
template<typename NativeType>
struct TManualCppType_WithoutConstruct_WithoutCopy : public FAngelscriptType
{
	bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return false; }
	bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		// nothing to do
	}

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
		else
		{
			return false;
		}
	}

	bool CanConstruct(const FAngelscriptTypeUsage& Usage) const override { return false; }
	bool NeedConstruct(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		// nothing to do
	}

	bool CanDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	bool NeedDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; }
	void DestructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		((NativeType*)DestinationPtr)->~NativeType();
	}

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override
	{
		return sizeof(NativeType);
	}

	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const override
	{
		return alignof(NativeType);
	}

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
		else
		{
			return 0;
		}
	}

	bool HasIntrusiveUnsetOptionalState(const FAngelscriptTypeUsage& Usage) const override
	{
		return ::HasIntrusiveUnsetOptionalState<NativeType>();
	}

	void InitializeIntrusiveUnsetOptionalValue(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		if constexpr (::HasIntrusiveUnsetOptionalState<NativeType>())
		{
			new(OptionalPtr) TOptional<NativeType>();
		}
		else
		{
			check(false);
		}
	}

	bool IsIntrusiveOptionalValueSet(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		if constexpr (::HasIntrusiveUnsetOptionalState<NativeType>())
		{
			return ((TOptional<NativeType>*)OptionalPtr)->IsSet();
		}
		check(false);
		return false;
	}

	void ClearIntrusiveOptionalValue(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		if constexpr (::HasIntrusiveUnsetOptionalState<NativeType>())
		{
			((TOptional<NativeType>*)OptionalPtr)->Reset();
		}
		else
		{
			check(false);
		}
	}
};

#define MANUAL_DETAIL_DECLARE_PLAIN_TYPE(TypeToBind, TypeTemplate) \
	struct FManualAngelscriptType_##TypeToBind : AngelscriptAutoBind::Foundation::TNativeStructType<TypeToBind, TypeTemplate<TypeToBind>> \
	{ \
		virtual FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override \
		{ \
			return TEXT(#TypeToBind); \
		} \
		virtual bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override \
		{ \
			OutCppForm.CppType = GetAngelscriptTypeName(Usage); \
			return true; \
		} \
	};

// Declares the plain struct as an AS value class at EOrder::Early + 1 and
// registers its unique FAngelscriptType, mirroring the original project declaration macros.
#define MANUAL_DETAIL_BIND_PLAIN_STRUCT(TypeToBind, TypeTemplate, Documentation) \
	MANUAL_DETAIL_DECLARE_PLAIN_TYPE(TypeToBind, TypeTemplate) \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind##_Declaration(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, [] \
	{ \
		FBindFlags Flags; \
		Flags.bPOD = false; \
		FAngelscriptBinds ThisBind = FAngelscriptBinds::ValueClass<TypeToBind>(#TypeToBind, Flags); \
		AngelscriptAutoBind::Foundation::GetNativeStruct<TypeToBind>(TEXT(#TypeToBind)); \
		FAngelscriptType::Register(ThisBind, new FManualAngelscriptType_##TypeToBind()); \
		FAngelscriptDocs::AddUnrealDocumentationForType(ThisBind.GetTypeId(), TEXT(Documentation)); \
	});

#define MANUAL_BIND_PLAIN_STRUCT(TypeToBind) \
	MANUAL_DETAIL_BIND_PLAIN_STRUCT(TypeToBind, TManualCppType, "")

#define MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(TypeToBind, Documentation) \
	MANUAL_DETAIL_BIND_PLAIN_STRUCT(TypeToBind, TManualCppType, Documentation)

#define MANUAL_BIND_PLAIN_STRUCT_WITHOUT_CONSTRUCT(TypeToBind) \
	MANUAL_DETAIL_BIND_PLAIN_STRUCT(TypeToBind, TManualCppType_WithoutConstruct_WithoutCopy, "")

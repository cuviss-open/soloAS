// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptManualBindCoreFoundationTypes.h"

namespace AngelscriptAutoBind::Foundation
{
	template<typename T>
	struct TPrimitiveTypeTraits
	{
		static constexpr EPrimitiveType Value = EPrimitiveType::Unknown;
	};

#define AA_DECLARE_PRIMITIVE_TRAIT(CppType, Primitive) \
	template<> struct TPrimitiveTypeTraits<CppType> \
	{ static constexpr EPrimitiveType Value = EPrimitiveType::Primitive; };

	AA_DECLARE_PRIMITIVE_TRAIT(void, Void)
	AA_DECLARE_PRIMITIVE_TRAIT(bool, Bool)
	AA_DECLARE_PRIMITIVE_TRAIT(int8, Int8)
	AA_DECLARE_PRIMITIVE_TRAIT(int16, Int16)
	AA_DECLARE_PRIMITIVE_TRAIT(int32, Int32)
	AA_DECLARE_PRIMITIVE_TRAIT(int64, Int64)
	AA_DECLARE_PRIMITIVE_TRAIT(uint8, UInt8)
	AA_DECLARE_PRIMITIVE_TRAIT(uint16, UInt16)
	AA_DECLARE_PRIMITIVE_TRAIT(uint32, UInt32)
	AA_DECLARE_PRIMITIVE_TRAIT(uint64, UInt64)
	AA_DECLARE_PRIMITIVE_TRAIT(float, Float)
	AA_DECLARE_PRIMITIVE_TRAIT(double, Double)

#undef AA_DECLARE_PRIMITIVE_TRAIT

	template<typename T>
	inline FString PrimitiveTypeName()
	{
		return GetPrimitiveTypeDeclaration(TPrimitiveTypeTraits<T>::Value);
	}

	template<typename... Ts>
	bool Signature(const FString& Format, FString& OutSignature)
	{
		TArray<FString> Names;
		Names.Reserve(sizeof...(Ts));
		(Names.Add(PrimitiveTypeName<Ts>()), ...);
		for (const FString& Name : Names)
		{
			if (Name.IsEmpty())
			{
				OutSignature.Reset();
				return false;
			}
		}
		return FormatSignature(Format, Names, OutSignature);
	}

	template<typename... Ts>
	FString Signature(const FString& Format)
	{
		FString Result;
		return Signature<Ts...>(Format, Result) ? Result : FString();
	}
}

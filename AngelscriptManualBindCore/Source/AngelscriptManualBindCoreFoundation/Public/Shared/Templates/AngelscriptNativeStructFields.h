// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "Shared/Templates/AngelscriptNativeStruct.h"

namespace AngelscriptAutoBind::Foundation
{
	// This is an explicit C++ schema, not a guess at a type's private layout.
	// Unsupported members (including pointers, bitfields and custom allocators)
	// are omitted. The enclosing policy must still audit every native member.
	template<typename T, typename = void> struct TNativeFieldProperty
	{
		static constexpr bool Supported = false;
		static constexpr bool Persistent = false;
	};

	template<typename T, typename PropertyType> struct TNativeScalarField
	{
		static constexpr bool Supported = true;
		static constexpr bool Persistent = true;
		static FProperty* Create(FFieldVariant Owner, FName Name)
		{
			auto* Property = new PropertyType(Owner, Name, RF_Public);
			if constexpr (std::is_same_v<T, bool>) Property->SetBoolSize(sizeof(bool), true);
			return Property;
		}
	};
#define AS_NATIVE_SCALAR_FIELD(Type, Property) \
	template<> struct TNativeFieldProperty<Type> : TNativeScalarField<Type, Property> {};
	AS_NATIVE_SCALAR_FIELD(int8, FInt8Property)
	AS_NATIVE_SCALAR_FIELD(uint8, FByteProperty)
	AS_NATIVE_SCALAR_FIELD(int16, FInt16Property)
	AS_NATIVE_SCALAR_FIELD(uint16, FUInt16Property)
	AS_NATIVE_SCALAR_FIELD(int32, FIntProperty)
	AS_NATIVE_SCALAR_FIELD(uint32, FUInt32Property)
	AS_NATIVE_SCALAR_FIELD(int64, FInt64Property)
	AS_NATIVE_SCALAR_FIELD(uint64, FUInt64Property)
	AS_NATIVE_SCALAR_FIELD(float, FFloatProperty)
	AS_NATIVE_SCALAR_FIELD(double, FDoubleProperty)
	AS_NATIVE_SCALAR_FIELD(bool, FBoolProperty)
	AS_NATIVE_SCALAR_FIELD(FString, FStrProperty)
	AS_NATIVE_SCALAR_FIELD(FName, FNameProperty)
	AS_NATIVE_SCALAR_FIELD(FText, FTextProperty)
#undef AS_NATIVE_SCALAR_FIELD

	template<typename T> struct TNativeReflectedField
	{
		static constexpr bool Supported = true;
		static constexpr bool Persistent = true;
		static FProperty* Create(FFieldVariant Owner, FName Name)
		{
			auto* Property = new FStructProperty(Owner, Name, RF_Public);
			if constexpr (requires { T::StaticStruct(); }) Property->Struct = T::StaticStruct();
			else Property->Struct = TBaseStructure<T>::Get();
			Property->SetElementSize(sizeof(T));
			if constexpr (TModels<CGetTypeHashable, T>::Value) Property->SetPropertyFlags(CPF_HasGetValueTypeHash);
			return Property;
		}
	};
	template<typename T> struct TNativeFieldProperty<T, std::void_t<decltype(T::StaticStruct())>> : TNativeReflectedField<T> {};
#define AS_NATIVE_MATH_FIELD(Type) \
	template<> struct TNativeFieldProperty<Type> : TNativeReflectedField<Type> {};
	AS_NATIVE_MATH_FIELD(FVector)
	AS_NATIVE_MATH_FIELD(FVector2D)
	AS_NATIVE_MATH_FIELD(FVector4)
	AS_NATIVE_MATH_FIELD(FQuat)
	AS_NATIVE_MATH_FIELD(FRotator)
	AS_NATIVE_MATH_FIELD(FTransform)
#undef AS_NATIVE_MATH_FIELD

	template<typename T> struct TNativeFieldProperty<T, std::enable_if_t<NativeStructEnabled<T>>>
	{
		static constexpr bool Supported = true;
		static constexpr bool Persistent = TNativeStructPolicy<T>::Persistent;
		static FProperty* Create(FFieldVariant Owner, FName Name)
		{
			const TCHAR* TypeName = TNativeStructFields<T>::Name;
			if constexpr (std::is_same_v<T, FObjectKey>) TypeName = TEXT("FObjectKey");
			if constexpr (std::is_same_v<T, FDelegateHandle>) TypeName = TEXT("FDelegateHandle");
			checkf(TypeName, TEXT("Nested opaque fields require a stable schema Name"));
			auto* Property = new FStructProperty(Owner, Name, RF_Public);
			Property->Struct = GetNativeStruct<T>(TypeName);
			Property->SetElementSize(sizeof(T));
			if constexpr (TModels<CGetTypeHashable, T>::Value) Property->SetPropertyFlags(CPF_HasGetValueTypeHash);
			return Property;
		}
	};

	template<typename T> struct TNativeFieldProperty<TArray<T>>
	{
		static constexpr bool Supported = TNativeFieldProperty<T>::Supported;
		static constexpr bool Persistent = TNativeFieldProperty<T>::Persistent;
		static FProperty* Create(FFieldVariant Owner, FName Name) requires Supported
		{
			auto* Property = new FArrayProperty(Owner, Name, RF_Public);
			Property->Inner = TNativeFieldProperty<T>::Create(Property, TEXT("Inner"));
			return Property;
		}
	};
	template<typename K, typename V> struct TNativeFieldProperty<TMap<K, V>>
	{
		static constexpr bool Supported = TNativeFieldProperty<K>::Supported && TNativeFieldProperty<V>::Supported
			&& TModels<CGetTypeHashable, K>::Value;
		static constexpr bool Persistent = TNativeFieldProperty<K>::Persistent && TNativeFieldProperty<V>::Persistent;
		static FProperty* Create(FFieldVariant Owner, FName Name) requires Supported
		{
			auto* Property = new FMapProperty(Owner, Name, RF_Public);
			Property->KeyProp = TNativeFieldProperty<K>::Create(Property, TEXT("Key"));
			Property->ValueProp = TNativeFieldProperty<V>::Create(Property, TEXT("Value"));
			return Property;
		}
	};
	template<typename T> struct TNativeFieldProperty<TSet<T>>
	{
		static constexpr bool Supported = TNativeFieldProperty<T>::Supported && TModels<CGetTypeHashable, T>::Value;
		static constexpr bool Persistent = TNativeFieldProperty<T>::Persistent;
		static FProperty* Create(FFieldVariant Owner, FName Name) requires Supported
		{
			auto* Property = new FSetProperty(Owner, Name, RF_Public);
			Property->ElementProp = TNativeFieldProperty<T>::Create(Property, TEXT("Element"));
			return Property;
		}
	};

	template<typename OwnerType, typename FieldType>
	bool AddNativeStructField(UScriptStruct* Struct, FName Name, SIZE_T Offset)
	{
		static_assert(std::is_standard_layout_v<OwnerType>, "Native field offsets require standard-layout owners");
		if constexpr (!TNativeFieldProperty<FieldType>::Supported) return false;
		else
		{
			check(Offset + sizeof(FieldType) <= sizeof(OwnerType));
			FProperty* Property = TNativeFieldProperty<FieldType>::Create(Struct, Name);
			// UE exposes this fixup specifically for binding reflected fields to
			// explicitly mapped native C++ members after property creation.
			UEProperty_Private::FProperty_DoNotUse::Unsafe_AlterOffset(*Property, int32(Offset));
			Property->SetPropertyFlags(CPF_Edit | CPF_BlueprintVisible);
			if constexpr (!TNativeFieldProperty<FieldType>::Persistent) Property->SetPropertyFlags(CPF_Transient);
#if WITH_METADATA
			Property->SetMetaData(TEXT("Category"), TEXT("Native"));
#endif
			Struct->AddCppProperty(Property);
			return true;
		}
	}
}

// Taking decltype(Member) and offsetof here rejects private members and bitfields
// at the declaration site. Register only the active, non-overlapping union view.
#define AS_NATIVE_STRUCT_FIELD(Struct, Type, Member) \
	AngelscriptAutoBind::Foundation::AddNativeStructField<Type, decltype(Type::Member)>(Struct, TEXT(#Member), STRUCT_OFFSET(Type, Member))

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "AngelscriptInclude.h"
#include "AngelscriptType.h"
#include "Shared/Templates/AngelscriptAutoBindPlainType.h"
#include "Concepts/EqualityComparable.h"
#include "Concepts/GetTypeHashable.h"
#include "UObject/UnrealType.h"
#include "UObject/ObjectKey.h"
#include "UObject/Stack.h"
#include "UObject/NoExportTypes.h"
#include "Delegates/IDelegateInstance.h"
#include <type_traits>

namespace AngelscriptAutoBind::Foundation
{
	// Specialize only for audited public, non-overlapping fields. Register uses
	// AddNativeStructField with STRUCT_OFFSET; private fields and bitfields stay out.
	template<typename T> struct TNativeStructFields
	{
		static constexpr bool Defined = false;
		static constexpr const TCHAR* Name = nullptr;
		static void Register(UScriptStruct*) {}
	};
	/** Opt in only after auditing all members, including nested and private members.
	 *  No strong UObject references are permitted. Unknown types remain disabled.
	 *  Persistence additionally requires a serializer valid across process lifetimes.
	 */
	template<typename T> struct TNativeStructPolicy
	{
		static constexpr bool NoStrongObjectReferences = false;
		static constexpr bool Persistent = false;
	};

	// ObjectKey stores a weak index/serial pair. Its archive operator is explicitly
	// nonpersistent; an object identity cannot be restored in another process.
	template<> struct TNativeStructPolicy<FObjectKey>
	{
		static constexpr bool NoStrongObjectReferences = true;
		static constexpr bool Persistent = false;
	};
	// DelegateHandle stores a process-local uint64 ID, with no owning reference.
	// No native serializer exists. Property values are transient.
	template<> struct TNativeStructPolicy<FDelegateHandle>
	{
		static constexpr bool NoStrongObjectReferences = true;
		static constexpr bool Persistent = false;
	};

	template<typename T, typename = void> struct THasNativeSerialize : std::false_type {};
	template<typename T> struct THasNativeSerialize<T,
		std::void_t<decltype(std::declval<T&>().Serialize(std::declval<FArchive&>()))>> : std::true_type {};
	template<typename T, typename = void> struct THasNativeArchiveOperator : std::false_type {};
	template<typename T> struct THasNativeArchiveOperator<T,
		std::void_t<decltype(std::declval<FArchive&>() << std::declval<T&>())>> : std::true_type {};

	template<typename T> inline constexpr bool NativeStructHasSerializer =
		THasNativeSerialize<T>::value || THasNativeArchiveOperator<T>::value;
	template<typename T> inline constexpr bool NativeStructEnabled =
		TNativeStructPolicy<T>::NoStrongObjectReferences
		&& TPlainTypeLifecycle<T>::bDefaultConstructible
		&& TPlainTypeLifecycle<T>::bCopyConstructible
		&& TPlainTypeLifecycle<T>::bDestructible
		&& std::is_copy_assignable_v<T>;

	/** Ops-only layout adapter, never a registered script type or USTRUCT wrapper.
	 *  The sole member has exactly T's address, size and alignment. AS and native
	 *  property users continue to read/write T directly.
	 */
	template<typename T> struct TNativeStructStorage
	{
		T Value;
		bool Identical(const TNativeStructStorage* Other, uint32) const
		{
			if constexpr (TModels<CEqualityComparable, T>::Value)
				return Other && Value == Other->Value;
			else return false; // No reflected fields exist to compare as a fallback.
		}
		friend uint32 GetTypeHash(const TNativeStructStorage& Storage)
			requires (TModels<CGetTypeHashable, T>::Value)
		{
			return GetTypeHash(Storage.Value);
		}
		bool Serialize(FArchive& Archive)
		{
			// Process-local IDs have no persistent payload. Persistent values must
			// still traverse their serializer/fields during package harvesting:
			// the collector gathers property type names as well as object references.
			if (Archive.IsObjectReferenceCollector())
			{
				if constexpr (!TNativeStructPolicy<T>::Persistent) return true;
			}
			if (Archive.IsPersistent() && !TNativeStructPolicy<T>::Persistent)
			{
				const FProperty* Property = Archive.GetSerializedProperty();
				// UE also persists Transient fields while serializing class defaults.
				// Their native identities have no disk representation: consume no
				// payload and restore the native empty value when loading defaults.
				if (Archive.IsSerializingDefaults() && Property &&
					Property->GetOwnerProperty()->HasAnyPropertyFlags(CPF_Transient))
				{
					if (Archive.IsLoading()) Value = T{};
					return true;
				}
				// This is the backstop for assets compiled before editor validation
				// was registered. Refuse the save/load without discarding live data.
				UE_LOG(LogTemp, Warning, TEXT("Opaque native property '%s' requires explicit Transient; refusing persistent archive."),
					Property ? *Property->GetPathName() : TEXT("<native value>"));
				Archive.SetError();
				return true;
			}
			// Decline native serialization so UE visits the real field properties.
			// The persistent safety check above still applies to field-based types.
			if constexpr (TNativeStructFields<T>::Defined && !NativeStructHasSerializer<T>)
			{
				return false;
			}
			else
			{
				if constexpr (THasNativeSerialize<T>::value)
				{
					if constexpr (std::is_same_v<decltype(Value.Serialize(Archive)), bool>)
					{
						if (!Value.Serialize(Archive)) Archive.SetError();
					}
					else Value.Serialize(Archive);
				}
				else if constexpr (THasNativeArchiveOperator<T>::value)
				{
					Archive << Value;
				}
				else if constexpr (std::is_trivially_copyable_v<T>)
				{
					// Only same-process transient archives may carry raw native IDs.
					Archive.Serialize(&Value, sizeof(T));
				}
				else Archive.SetError(); // Never silently discard a nontrivial value.
				return true;
			}
		}
	};

	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API bool NativeStructRequiresTransient(const UScriptStruct* Struct);
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void InitializeNativeStructValidation();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API void ShutdownNativeStructValidation();
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API UScriptStruct* FindOrCreateNativeStruct(
		const TCHAR* Name, UScriptStruct::ICppStructOps* (*CreateOps)(), bool Persistent,
		void (*RegisterFields)(UScriptStruct*));
	ANGELSCRIPTMANUALBINDCOREFOUNDATION_API FStructProperty* CreateNativeStructProperty(
		const FAngelscriptType::FPropertyParams& Params, UScriptStruct* Struct, bool Persistent);

	template<typename T> UScriptStruct* GetNativeStruct(const TCHAR* Name)
	{
		if constexpr (NativeStructEnabled<T>)
		{
			using Storage = TNativeStructStorage<T>;
			static_assert(sizeof(Storage) == sizeof(T) && alignof(Storage) == alignof(T));
			static_assert(STRUCT_OFFSET(Storage, Value) == 0);
			static_assert(!TNativeStructPolicy<T>::Persistent || NativeStructHasSerializer<T> || TNativeStructFields<T>::Defined,
				"persistent native structs need a native serializer or audited fields");
			static UScriptStruct* Struct = FindOrCreateNativeStruct(Name, []() -> UScriptStruct::ICppStructOps* {
				return new UScriptStruct::TCppStructOps<Storage>();
			}, TNativeStructPolicy<T>::Persistent, &TNativeStructFields<T>::Register);
			return Struct;
		}
		else return nullptr;
	}

	/** Shared property adapter for manual and generated plain value bindings.
	 *  AutoBind can derive TAutoBindPlainType<T> from this adapter after abplain.
	 */
	template<typename T, typename Base> struct TNativeStructType : Base
	{
		void* GetData() const override
		{
			if constexpr (NativeStructEnabled<T>) return NativeStruct();
			else return Base::GetData();
		}
		UScriptStruct* NativeStruct() const { return GetNativeStruct<T>(*this->GetAngelscriptTypeName()); }
		UStruct* GetUnrealStruct(const FAngelscriptTypeUsage& Usage) const override
		{
			if constexpr (NativeStructEnabled<T>) return NativeStruct();
			else return Base::GetUnrealStruct(Usage);
		}
		bool CanCreateProperty(const FAngelscriptTypeUsage& Usage) const override
		{
			return NativeStructEnabled<T> || Base::CanCreateProperty(Usage);
		}
		FProperty* CreateProperty(const FAngelscriptTypeUsage& Usage, const FAngelscriptType::FPropertyParams& Params) const override
		{
			if constexpr (NativeStructEnabled<T>)
				return CreateNativeStructProperty(Params, NativeStruct(), TNativeStructPolicy<T>::Persistent);
			else return Base::CreateProperty(Usage, Params);
		}
		bool MatchesProperty(const FAngelscriptTypeUsage& Usage, const FProperty* Property,
			FAngelscriptType::EPropertyMatchType MatchType) const override
		{
			if constexpr (NativeStructEnabled<T>)
			{
				const auto* StructProperty = CastField<FStructProperty>(Property);
				return StructProperty && StructProperty->Struct == NativeStruct();
			}
			else return Base::MatchesProperty(Usage, Property, MatchType);
		}
		bool CanBeArgument(const FAngelscriptTypeUsage& Usage) const override
		{
			return NativeStructEnabled<T> || Base::CanBeArgument(Usage);
		}
		void SetArgument(const FAngelscriptTypeUsage& Usage, int32 Index, asIScriptContext* Context,
			FFrame& Stack, const FAngelscriptType::FArgData& Data) const override
		{
			if constexpr (NativeStructEnabled<T>)
			{
				T* Value = new(Data.StackPtr) T();
				if (Usage.bIsReference)
					Context->SetArgAddress(Index, &Stack.StepCompiledInRef<FStructProperty, T>(Value));
				else
				{
					Stack.StepCompiledIn<FStructProperty>(Value);
					Context->SetArgObject(Index, Value);
				}
			}
			else Base::SetArgument(Usage, Index, Context, Stack, Data);
		}
		bool CanBeReturned(const FAngelscriptTypeUsage& Usage) const override
		{
			return NativeStructEnabled<T> || Base::CanBeReturned(Usage);
		}
		void GetReturnValue(const FAngelscriptTypeUsage& Usage, asIScriptContext* Context, void* Destination) const override
		{
			if constexpr (NativeStructEnabled<T>)
			{
				if (Usage.bIsReference) *static_cast<T**>(Destination) = static_cast<T*>(Context->GetReturnAddress());
				else if (void* Value = Context->GetReturnObject()) *static_cast<T*>(Destination) = *static_cast<T*>(Value);
			}
			else Base::GetReturnValue(Usage, Context, Destination);
		}
	};
}

template<typename T> struct TStructOpsTypeTraits<AngelscriptAutoBind::Foundation::TNativeStructStorage<T>>
	: TStructOpsTypeTraitsBase2<AngelscriptAutoBind::Foundation::TNativeStructStorage<T>>
{
	enum
	{
		WithCopy = true,
		WithIdentical = TModels<CEqualityComparable, T>::Value || !AngelscriptAutoBind::Foundation::TNativeStructFields<T>::Defined,
		WithSerializer = true
	};
};

#include "Shared/Templates/AngelscriptNativeStructFields.h"

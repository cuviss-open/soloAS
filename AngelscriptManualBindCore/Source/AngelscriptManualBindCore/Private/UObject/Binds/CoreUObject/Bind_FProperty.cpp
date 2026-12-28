// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// AS-visible names are byte-identical to the origin; review-mandated fixes are
// marked inline (DestroyValue pairing, wildcard TypeId cross-checks, the
// TFieldIterator CppForm name, dead-code removal).
//
// Architectural deviation from the origin: the AS TRawPtr<T> template is owned
// by AngelscriptManualBindCoreFoundation and is only registered during the Adapter's
// PreCompile pass, which runs after the Runtime CallBinds phase where the
// AS_FORCE_LINK statics below execute. Every declaration mentioning TRawPtr
// therefore registers from RegisterBind_FPropertyDeferred() instead; see
// Bind_FProperty.h and AngelscriptAutoBindRuntimeModule.cpp. The deferred entry
// point is invoked from the Adapter's post-Foundation-pass callback list
// because the Runtime PreCompile multicast broadcasts in reverse registration
// order.

#include "UObject/Bind_FProperty.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Compat/SoloASRuntimeCompat.h"

#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"
#include "AngelscriptType.h"

#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/Field.h"
#include "UObject/FieldPathProperty.h"
#include "UObject/PropertyOptional.h"
// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 declares FStrProperty in UnrealType.h [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5)
#include "UObject/StrProperty.h"
#else
#include "UObject/UnrealType.h"
#endif
// SOLOAS-COMPAT-END
#include "UObject/TextProperty.h"

#include "AngelscriptManualBindCoreFoundationTypes.h"

#include "Shared/ManualBindHelpers.h"
#include "Shared/ManualReflectionPointers.h"

DEFINE_LOG_CATEGORY_STATIC(LogBindFProperty, Log, All);

namespace Foundation = AngelscriptAutoBind::Foundation;

// FDataPtr and FPropertyPtr are defined in Binds/ManualReflectionPointers.h,
// extracted verbatim in batch B2b so the legacy helper face can return
// FDataPtr. This file still owns their AS registration and script surface.

/**
 * FAngelscriptType for the reflection handle value classes (FProperty, FField,
 * FFieldClass and the bound FProperty subclasses). Script code can never create
 * or copy these values - no constructor or assignment behaviors are registered,
 * so plain value declarations fail to compile - but CanConstruct/CanDestruct
 * must still report true with no-op bodies: the Foundation pointer templates
 * validate each subtype through AcquireTypeOperations, which requires a
 * constructible/destructible lifecycle and a nonzero value size.
 */
template<typename NativeType>
struct TManualReflectionHandleType : public FAngelscriptType
{
	bool CanCopy(const FAngelscriptTypeUsage& Usage) const override { return false; }
	bool NeedCopy(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void CopyValue(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		// Handles never copy; nothing to do.
	}

	bool CanCompare(const FAngelscriptTypeUsage& Usage) const override { return false; }
	bool IsValueEqual(const FAngelscriptTypeUsage& Usage, void* SourcePtr, void* DestinationPtr) const override
	{
		return false;
	}

	bool CanConstruct(const FAngelscriptTypeUsage& Usage) const override { return true; } // no-op, see type comment
	bool NeedConstruct(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void ConstructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		// Nothing to do; script-declared values cannot exist, this only
		// satisfies the Foundation template validation contract.
	}

	bool CanDestruct(const FAngelscriptTypeUsage& Usage) const override { return true; } // no-op, see type comment
	bool NeedDestruct(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void DestructValue(const FAngelscriptTypeUsage& Usage, void* DestinationPtr) const override
	{
		// Nothing to do; see ConstructValue.
	}

	int32 GetValueSize(const FAngelscriptTypeUsage& Usage) const override
	{
		return sizeof(NativeType);
	}

	int32 GetValueAlignment(const FAngelscriptTypeUsage& Usage) const override
	{
		return alignof(NativeType);
	}

	bool CanHashValue(const FAngelscriptTypeUsage& Usage) const override { return false; }
	uint32 GetHash(const FAngelscriptTypeUsage& Usage, const void* Address) const override { return 0; }

	bool HasIntrusiveUnsetOptionalState(const FAngelscriptTypeUsage& Usage) const override { return false; }
	void InitializeIntrusiveUnsetOptionalValue(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		check(false);
	}
	bool IsIntrusiveOptionalValueSet(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		check(false);
		return false;
	}
	void ClearIntrusiveOptionalValue(const FAngelscriptTypeUsage& Usage, void* OptionalPtr) const override
	{
		check(false);
	}
};

#define MANUAL_DETAIL_DECLARE_REFLECTION_HANDLE_TYPE(TypeToBind) \
	struct FManualReflectionHandleType_##TypeToBind : TManualReflectionHandleType<TypeToBind> \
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

// Declares a reflection handle as an AS value class at EOrder::Early + 1 and
// registers its FAngelscriptType, mirroring the original project
// legacy registration macrongelscriptType_WithoutConstruct macro.
#define MANUAL_BIND_REFLECTION_HANDLE(TypeToBind) \
	MANUAL_DETAIL_DECLARE_REFLECTION_HANDLE_TYPE(TypeToBind) \
	AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##TypeToBind##_Declaration(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 1, [] \
	{ \
		FBindFlags Flags; \
		Flags.bPOD = false; \
		auto ThisBind = FAngelscriptBinds::ValueClass<TypeToBind>(#TypeToBind, Flags); \
		FAngelscriptType::Register(ThisBind, new FManualReflectionHandleType_##TypeToBind()); \
	});

MANUAL_BIND_REFLECTION_HANDLE(FProperty)
MANUAL_BIND_REFLECTION_HANDLE(FFieldClass)
MANUAL_BIND_REFLECTION_HANDLE(FField)

MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FDataPtr,
	"POD wrapper around a raw value address")

MANUAL_BIND_PLAIN_STRUCT_WITH_DOCUMENTATION(FPropertyPtr,
	"is TRawPtr<FProperty>, just make it can be use it TArray")

namespace
{
	/** Lease-map key: one borrowed-view lease per (address, AS type) pair. */
	struct FReflectionLeaseKey
	{
		const void* Address = nullptr;
		int32 TypeId = 0;

		bool operator==(const FReflectionLeaseKey& Other) const
		{
			return Address == Other.Address && TypeId == Other.TypeId;
		}

		friend uint32 GetTypeHash(const FReflectionLeaseKey& Key)
		{
			return HashCombine(PointerHash(Key.Address), static_cast<uint32>(Key.TypeId));
		}
	};

	/**
	 * Process-local view factory state. Tokens are epoch-stamped and leases pin
	 * script-visible addresses; both are dropped whenever the Foundation runtime
	 * epoch changes, so a hot reload invalidates every outstanding reflection
	 * view (partial mitigation for the raw FProperty and FField pointer
	 * exposure, review note L1). Game thread only: every caller below runs on
	 * a script call thunk.
	 */
	uint64 GViewCacheEpoch = 0;
	TMap<FString, Foundation::FTypeToken> GViewTokens;
	TMap<FReflectionLeaseKey, Foundation::FPointerLeaseOwner> GViewLeases;

	void EnsureViewCacheEpoch()
	{
		const uint64 Epoch = Foundation::GetRuntimeEpoch();
		if (Epoch != GViewCacheEpoch)
		{
			GViewLeases.Empty();
			GViewTokens.Empty();
			GViewCacheEpoch = Epoch;
		}
	}

	Foundation::FTypeToken ResolveViewToken(const TCHAR* TypeName)
	{
		if (const Foundation::FTypeToken* Cached = GViewTokens.Find(TypeName))
		{
			return *Cached;
		}
		Foundation::FTypeSnapshot Snapshot;
		Foundation::FTypeToken Token;
		if (Foundation::ResolveTypeByDeclaration(TypeName, Snapshot))
		{
			Token = Snapshot.Token;
		}
		GViewTokens.Add(TypeName, Token);
		return Token;
	}

	/**
	 * Mints a Foundation borrowed view of a reflection object address. Null
	 * addresses become typed-null views; an invalid token (type missing or
	 * epoch not started) yields an empty view instead of a crash.
	 */
	Foundation::FScriptBorrowedPointer MakeBorrowedFieldView(const void* Address, const TCHAR* TypeName)
	{
		EnsureViewCacheEpoch();
		const Foundation::FTypeToken Token = ResolveViewToken(TypeName);
		Foundation::FScriptBorrowedPointer View;
		if (Address == nullptr || !Token.IsValid())
		{
			if (Token.IsValid())
			{
				Foundation::InitializeBorrowedPointer(View, Token);
			}
			return View;
		}
		const FReflectionLeaseKey Key{Address, Token.TypeId};
		if (Foundation::FPointerLeaseOwner* Existing = GViewLeases.Find(Key))
		{
			return Existing->Borrow();
		}
		// Create<T> static_asserts against UObject targets; FField covers every
		// reflection object this face exposes (FProperty, FFieldClass, subclasses).
		Foundation::FPointerLeaseOwner& Owner = GViewLeases.Add(Key,
			Foundation::FPointerLeaseOwner::Create(static_cast<FField*>(const_cast<void*>(Address)), Token));
		return Owner.Borrow();
	}

	/**
	 * Review-mandated wildcard cross-check: the origin discarded every TypeId,
	 * so a script passing the wrong value type silently invoked UB. Returns
	 * false after queuing a script exception; callers must bail out without
	 * touching the value memory. Object-typed values are validated against the
	 * dereferenced object itself, so a base-typed handle holding a derived
	 * instance is accepted.
	 */
	bool CheckWildcardValueType(const FProperty& Property, const void* ValueStorage, int32 TypeId)
	{
		const FAngelscriptTypeUsage Expected = FAngelscriptTypeUsage::FromProperty(const_cast<FProperty*>(&Property));
		if (!Expected.IsValid())
		{
			// No AS mapping for this property type: nothing to check against.
			return true;
		}
		if (const UClass* ExpectedClass = Expected.GetClass())
		{
			// Object-typed values arrive as handles (asTYPEID_OBJHANDLE). A null
			// handle is a valid value for any object property; otherwise the
			// dereferenced object must be an instance of the value class.
			if ((TypeId & asTYPEID_OBJHANDLE) == 0)
			{
				FAngelscriptManager::Throw("Bind_FProperty object value argument must be an object handle.");
				return false;
			}
			const UObject* Object = ValueStorage != nullptr ? *static_cast<UObject* const*>(ValueStorage) : nullptr;
			if (Object != nullptr && !Object->IsA(ExpectedClass))
			{
				FAngelscriptManager::Throw("Bind_FProperty object value argument has an incompatible class.");
				return false;
			}
			return true;
		}
		const FAngelscriptTypeUsage Actual = FAngelscriptTypeUsage::FromTypeId(TypeId);
		if (!Actual.IsValid())
		{
			FAngelscriptManager::Throw("Bind_FProperty value argument has an unresolvable type id.");
			return false;
		}
		if (!Expected.EqualsUnqualified(Actual))
		{
			FAngelscriptManager::Throw("Bind_FProperty value argument type does not match the property value type.");
			return false;
		}
		return true;
	}

	/**
	 * Resolves a wildcard container argument to the real container address.
	 * UObject handles arrive as handle slots (UObject** in memory) and are
	 * dereferenced once; struct containers arrive as direct value storage.
	 * Returns nullptr after queuing a script exception; callers must bail out.
	 */
	void* ResolveWildcardContainer(const UStruct* Owner, const void* ContainerStorage, int32 TypeId)
	{
		if (ContainerStorage == nullptr)
		{
			FAngelscriptManager::Throw("Bind_FProperty container argument is null.");
			return nullptr;
		}
		if (const UClass* OwnerClass = Cast<UClass>(Owner))
		{
			if ((TypeId & asTYPEID_OBJHANDLE) == 0)
			{
				FAngelscriptManager::Throw("Bind_FProperty container for a class property must be an object handle.");
				return nullptr;
			}
			// UObject handles arrive as handle slots (UObject** in memory) and
			// are dereferenced once; the object itself must be an instance of the
			// owner class (a base-typed handle holding a derived instance is fine).
			UObject* Container = *static_cast<UObject* const*>(ContainerStorage);
			if (Container == nullptr)
			{
				FAngelscriptManager::Throw("Bind_FProperty container object handle is null.");
				return nullptr;
			}
			if (!Container->IsA(OwnerClass))
			{
				FAngelscriptManager::Throw("Bind_FProperty container object is not an instance of the property owner class.");
				return nullptr;
			}
			return Container;
		}
		if (const UScriptStruct* OwnerStruct = Cast<UScriptStruct>(Owner))
		{
			const FAngelscriptTypeUsage Actual = FAngelscriptTypeUsage::FromTypeId(TypeId);
			if (!Actual.IsValid() || Actual.GetUnrealStruct() != OwnerStruct)
			{
				FAngelscriptManager::Throw("Bind_FProperty container struct type does not match the property owner struct.");
				return nullptr;
			}
		}
		// Orphan or unknown owner (e.g. UFunction parameter buffers): pass through.
		return const_cast<void*>(ContainerStorage);
	}

	void* ResolveWildcardContainer(const FProperty& Property, const void* ContainerStorage, int32 TypeId)
	{
		return ResolveWildcardContainer(Property.GetOwnerStruct(), ContainerStorage, TypeId);
	}
}

// ---------------------------------------------------------------------------
// Bind groups. The original implementation organized these as Bind_FProperty_FField /
// Bind_FProperty_FProperty / Bind_FProperty_OtherType template functions; here
// each is split into an immediate half (registered during CallBinds) and a
// deferred half (declarations mentioning TRawPtr, registered from
// RegisterBind_FPropertyDeferred). AS declaration strings are byte-identical
// to the origin, including its trailing-space quirks.
// ---------------------------------------------------------------------------

// Bind_FProperty_FField, immediate half.
template<typename T>
static void Bind_FFieldGroupImmediate(FAngelscriptBinds& ThisBind)
{
	ThisBind.Method("bool IsA(const FFieldClass& FieldType) const", [](const T& Address, const FFieldClass& FieldType) -> bool
	{
		return Address.IsA(&FieldType);
	});

	ThisBind.Method("UObject GetOwnerUObject() const", METHOD_TRIVIAL(T, GetOwnerUObject));
	ThisBind.Method("UClass GetOwnerClass() const", METHOD_TRIVIAL(T, GetOwnerClass));
	ThisBind.Method("UStruct GetOwnerStruct() const", METHOD_TRIVIAL(T, GetOwnerStruct));
	ThisBind.Method("UField GetOwnerUField() const", METHOD_TRIVIAL(T, GetOwnerUField));
	ThisBind.Method("UPackage GetOutermost() const", METHOD_TRIVIAL(T, GetOutermost));
	ThisBind.Method("UObject GetTypedOwner(UClass Target) const", [](const T& This, UClass* Target)
	{
		return This.GetTypedOwner(Target);
	});

#if PLATFORM_MAC
	ThisBind.Method("FName GetFName() const", [](const T& Self) { return Self.GetFName(); });
	ThisBind.Method("FString GetName() const", [](const T& Self) { return Self.GetName(); });
#else
	ThisBind.Method("FName GetFName() const", METHODPR_TRIVIAL(FName, T, GetFName, () const));
	ThisBind.Method("FString GetName() const", METHODPR_TRIVIAL(FString, T, GetName,() const));
#endif
}

// Bind_FProperty_FField, deferred half (TRawPtr in the declarations).
template<typename T>
static void Bind_FFieldGroupDeferred(FAngelscriptBinds& ThisBind)
{
	ThisBind.Method("TRawPtr<FFieldClass> GetClass() const", [](const T& Address) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(Address.GetClass(), TEXT("FFieldClass"));
	});

	ThisBind.Method("TRawPtr<FField> GetTypedOwner(TRawPtr<FFieldClass> Target) const", [](const T& Address, const Foundation::FScriptBorrowedPointer& Target) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(Address.GetTypedOwner(static_cast<FFieldClass*>(Target.GetAddress())), TEXT("FField"));
	});

	ThisBind.Method("TRawPtr<FField> GetInnerFieldByName(const FName& InName)", [](T& Address, const FName& InName) -> Foundation::FScriptBorrowedPointer
	{
		// FField::GetInnerFieldByName is non-const in UE 5.7, matching the
		// origin's non-const AS declaration.
		return MakeBorrowedFieldView(Address.GetInnerFieldByName(InName), TEXT("FField"));
	});
	SCRIPT_BIND_DOCUMENTATION("Returns an inner field by name if the field has any");
}

// Bind_FProperty_FProperty, immediate half.
template<typename T>
static void Bind_FPropertyGroupImmediate(FAngelscriptBinds& ThisBind)
{
	// is-a relationship: FProperty derives from FField, so the reinterpret is sound.
	ThisBind.Method("const FField& ToFField() const", [](const T& This) -> const FField&
	{
		return reinterpret_cast<const FField&>(This);
	});

	ThisBind.Method("FField& ToFField()", [](T& This) -> FField&
	{
		return reinterpret_cast<FField&>(This);
	});

	ThisBind.Method("FProperty& ConstCast()",[](const T& Address) -> T&
	{
		// keep-with-fix (review): const escape hatch, retained for parity with
		// the origin; script code can mutate through the returned reference.
		return *const_cast<T*>(&Address);
	});

	ThisBind.Method("int32 GetArrayDim()",[](const T& Address) -> int32
	{
		// FProperty::ArrayDim is private in UE 5.7 and has no accessor;
		// GetSize() is defined as ArrayDim * GetElementSize() (UnrealType.h).
		return Address.GetSize() / SoloASBridge::Compat::GetPropertyElementSize(&Address);
	});

	ThisBind.Method("int32 GetElementSize()",[](const T& Address) -> int32
	{
		return SoloASBridge::Compat::GetPropertyElementSize(&Address);
	});

	ThisBind.Method("FString GetNameCPP() const", METHOD_TRIVIAL(T, GetNameCPP));
	SCRIPT_BIND_DOCUMENTATION("Returns the C++ name of the property, including the _DEPRECATED suffix if the property is deprecated.");

	ThisBind.Method("bool HasSetter() const", METHOD_TRIVIAL(T, HasSetter));
	ThisBind.Method("bool HasGetter() const", METHOD_TRIVIAL(T, HasGetter));
	ThisBind.Method("bool HasSetterOrGetter() const", METHOD_TRIVIAL(T, HasSetterOrGetter));

	ThisBind.Method("void CallSetter(?&in Container, const ?&in InValue) const ",[](const T& Address, void* Container, int ContainerTypeId, const void* InValue, int InValueTypeId)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr || !CheckWildcardValueType(Address, InValue, InValueTypeId))
		{
			return;
		}
		Address.CallSetter(ResolvedContainer, InValue);
	});

	ThisBind.Method("void CallGetter(const ?&in Container, ?&out OutValue) const ",[](const T& Address, const void* Container, int ContainerTypeId, void* OutValue, int OutValueTypeId)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr || !CheckWildcardValueType(Address, OutValue, OutValueTypeId))
		{
			return;
		}
		Address.CallGetter(ResolvedContainer, OutValue);
	});

	ThisBind.Method("void SetValue_InContainer(?&in Container, const ?&in InValue) const ",[](const T& Address, void* Container, int ContainerTypeId, const void* InValue, int InValueTypeId)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr || !CheckWildcardValueType(Address, InValue, InValueTypeId))
		{
			return;
		}
		// The TProperty<TCppType> template accessors hide the base-class
		// void* overloads, so upcast to FProperty first (the origin did the
		// same via reinterpret_cast; a static_cast upcast is the safe form).
		static_cast<const FProperty&>(Address).SetValue_InContainer(ResolvedContainer, InValue);
	});

	ThisBind.Method("void GetValue_InContainer(const ?&in Container, ?&out OutValue) const ",[](const T& Address, const void* Container, int ContainerTypeId, void* OutValue, int OutValueTypeId)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr || !CheckWildcardValueType(Address, OutValue, OutValueTypeId))
		{
			return;
		}
		static_cast<const FProperty&>(Address).GetValue_InContainer(ResolvedContainer, OutValue);
	});

	ThisBind.Method("void SetSingleValue_InContainer(?&in Container, const ?&in InValue, int32 ArrayIndex) const ",[](const T& Address, void* Container, int ContainerTypeId, const void* InValue, int InValueTypeId, int32 ArrayIndex)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr || !CheckWildcardValueType(Address, InValue, InValueTypeId))
		{
			return;
		}
		Address.SetSingleValue_InContainer(ResolvedContainer, InValue, ArrayIndex);
	});

	ThisBind.Method("void GetSingleValue_InContainer(const ?&in Container, ?&out OutValue, int32 ArrayIndex) const ",[](const T& Address, const void* Container, int ContainerTypeId, void* OutValue, int OutValueTypeId, int32 ArrayIndex)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr || !CheckWildcardValueType(Address, OutValue, OutValueTypeId))
		{
			return;
		}
		Address.GetSingleValue_InContainer(ResolvedContainer, OutValue, ArrayIndex);
	});

	ThisBind.Method("void CopySingleValue(?&in Dest, const ?&in Src) const",[](const T& Address, void* Dest, int DestTypeId, const void* Src, int SrcTypeId)
	{
		if (!CheckWildcardValueType(Address, Dest, DestTypeId) || !CheckWildcardValueType(Address, Src, SrcTypeId))
		{
			return;
		}
		Address.CopySingleValue(Dest, Src);
	});
	SCRIPT_BIND_DOCUMENTATION("Copy the value for a single element of this property. input property real ptr");

	ThisBind.Method("uint32 GetValueTypeHash(const ?&in Src) const",[](const T& Address, const void* Src, int SrcTypeId)
	{
		if (!CheckWildcardValueType(Address, Src, SrcTypeId))
		{
			return 0u;
		}
		return static_cast<uint32>(Address.GetValueTypeHash(Src));
	});
	SCRIPT_BIND_DOCUMENTATION("Returns the hash value for an element of this property.");

	ThisBind.Method("void CopyCompleteValue(?&in Dest, const ?&in Src) const",[](const T& Address, void* Dest, int DestTypeId, const void* Src, int SrcTypeId)
	{
		if (!CheckWildcardValueType(Address, Dest, DestTypeId) || !CheckWildcardValueType(Address, Src, SrcTypeId))
		{
			return;
		}
		Address.CopyCompleteValue(Dest, Src);
	});
	SCRIPT_BIND_DOCUMENTATION("Copy the value for all elements of this property. input property real ptr");

	ThisBind.Method("void CopyCompleteValue_InContainer(?&in Dest, const ?&in Src) const",[](const T& Address, void* Dest, int DestTypeId, const void* Src, int SrcTypeId)
	{
		void* ResolvedDest = ResolveWildcardContainer(Address, Dest, DestTypeId);
		void* ResolvedSrc = ResolveWildcardContainer(Address, Src, SrcTypeId);
		if (ResolvedDest == nullptr || ResolvedSrc == nullptr)
		{
			return;
		}
		Address.CopyCompleteValue_InContainer(ResolvedDest, ResolvedSrc);
	});
	SCRIPT_BIND_DOCUMENTATION("Copy the value for all elements of this property. input Container ptr");

	ThisBind.Method("void ClearValue(?&out Data) const",[](const T& Address, void* Data, int DataTypeId)
	{
		if (!CheckWildcardValueType(Address, Data, DataTypeId))
		{
			return;
		}
		Address.ClearValue(Data);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Zeros the value for this property. The existing data is assumed valid (so for example this calls FString::Empty)\n"
		"This only does one item and not the entire fixed size array.");

	ThisBind.Method("void ClearValue_InContainer(?&out Data, int32 ArrayIndex = 0 ) const",[](const T& Address, void* Data, int DataTypeId, int32 ArrayIndex)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Data, DataTypeId);
		if (ResolvedContainer == nullptr)
		{
			return;
		}
		Address.ClearValue_InContainer(ResolvedContainer, ArrayIndex);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Zeros the value for this property. The existing data is assumed valid (so for example this calls FString::Empty)\n"
		"This only does one item and not the entire fixed size array.");

	ThisBind.Method("void InitializeValue(?&out Data) const",[](const T& Address, void* Data, int DataTypeId)
	{
		if (!CheckWildcardValueType(Address, Data, DataTypeId))
		{
			return;
		}
		Address.InitializeValue(Data);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Zeros, copies from the default, or calls the constructor for on the value for this property. \n"
		"The existing data is assumed invalid (so for example this might indirectly call FString::FString,\n"
		"This will do the entire fixed size array.");

	ThisBind.Method("void InitializeValue_InContainer(?&out Data  ) const",[](const T& Address, void* Data, int DataTypeId)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Data, DataTypeId);
		if (ResolvedContainer == nullptr)
		{
			return;
		}
		Address.InitializeValue_InContainer(ResolvedContainer);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Zeros, copies from the default, or calls the constructor for on the value for this property. \n"
		"The existing data is assumed invalid (so for example this might indirectly call FString::FString,\n"
		"This will do the entire fixed size array.");

	// Review-mandated addition: the origin bound InitializeValue without
	// DestroyValue, so script-initialized property memory could never be
	// destructed. Both DestroyValue forms are bound alongside their
	// InitializeValue counterparts.
	ThisBind.Method("void DestroyValue(?&out Data) const",[](const T& Address, void* Data, int DataTypeId)
	{
		if (!CheckWildcardValueType(Address, Data, DataTypeId))
		{
			return;
		}
		Address.DestroyValue(Data);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Destroys the value for this property. Pairs with InitializeValue: any data initialized\n"
		"through InitializeValue must be destroyed through DestroyValue.");

	ThisBind.Method("void DestroyValue_InContainer(?&out Data) const",[](const T& Address, void* Data, int DataTypeId)
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, Data, DataTypeId);
		if (ResolvedContainer == nullptr)
		{
			return;
		}
		Address.DestroyValue_InContainer(ResolvedContainer);
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Destroys the value for this property inside its container. Pairs with InitializeValue_InContainer.");

	ThisBind.Method("FDataPtr ContainerPtrToValuePtr(?&out ContainerPtr, int32 ArrayIndex = 0) const",[](const T& Address, void* ContainerPtr, int ContainerTypeId, int32 ArrayIndex) -> FDataPtr
	{
		void* ResolvedContainer = ResolveWildcardContainer(Address, ContainerPtr, ContainerTypeId);
		if (ResolvedContainer == nullptr)
		{
			return FDataPtr();
		}
		// L1 (review): the returned address is raw and unleased; it must not be
		// retained across hot reload or owner destruction.
		return FDataPtr(Address.template ContainerPtrToValuePtr<void>(ResolvedContainer, ArrayIndex));
	});
	SCRIPT_BIND_DOCUMENTATION("Get the pointer to property value in a supplied 'container'.");

	ThisBind.Method("FDataPtr ContainerPtrToValuePtr_ByFSoloDataPtr(?&out ContainerPtr, int32 ArrayIndex = 0) const",[](const T& Address, const FDataPtr& ContainerPtr, int ContainerTypeId, int32 ArrayIndex) -> FDataPtr
	{
		// The wildcard storage is only an FDataPtr when the script passed one.
		const FAngelscriptTypeUsage Actual = FAngelscriptTypeUsage::FromTypeId(ContainerTypeId);
		if (!Actual.IsValid() || Actual.GetAngelscriptTypeName() != TEXT("FDataPtr"))
		{
			FAngelscriptManager::Throw("ContainerPtrToValuePtr_ByFSoloDataPtr expects an FDataPtr container argument.");
			return FDataPtr();
		}
		if (!ContainerPtr.IsValid())
		{
			FAngelscriptManager::Throw("ContainerPtrToValuePtr_ByFSoloDataPtr received a null container address.");
			return FDataPtr();
		}
		// L1 (review): same raw-address caveat as ContainerPtrToValuePtr.
		return FDataPtr(Address.template ContainerPtrToValuePtr<void>(ContainerPtr.GetDataPtr(), ArrayIndex));
	});
	SCRIPT_BIND_DOCUMENTATION("Get the pointer to property value in a supplied 'container'.");
}

// Bind_FProperty_FProperty, deferred half (TRawPtr in the declarations).
template<typename T>
static void Bind_FPropertyGroupDeferred(FAngelscriptBinds& ThisBind)
{
	ThisBind.Method("bool SameType(const TRawPtr<FProperty> Other) const", [](const T& Address, const Foundation::FScriptBorrowedPointer& Other) -> bool
	{
		// A stale or mismatched view resolves to null and simply compares false.
		return Address.SameType(static_cast<const FProperty*>(Other.GetAddress()));
	});

	ThisBind.Method("TRawPtr<FProperty> ToTRawPtrFProperty() const",[](const T& Address) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(&Address, TEXT("FProperty"));
	});

	ThisBind.Method("TRawPtr<FProperty> GetPropertyLinkNext()",[](const T& Address) -> Foundation::FScriptBorrowedPointer
	{
		// keep-with-fix (review): direct read of the public PropertyLinkNext
		// member in UE 5.7; no accessor exists, fragile against engine upgrades.
		return MakeBorrowedFieldView(Address.PropertyLinkNext, TEXT("FProperty"));
	});
	SCRIPT_BIND_DOCUMENTATION("Get : Linked list of properties from most-derived to base .");
}

// Bind_FProperty_OtherType of the origin (immediate; no TRawPtr involved).
template<typename T>
static void Bind_OtherTypeGroup(FAngelscriptBinds& ThisBind)
{
	// Sound only when the field actually is an FProperty (is-a relationship).
	ThisBind.Method("const FProperty& ToFProperty() const", [](const T& This) -> const FProperty&
	{
		return reinterpret_cast<const FProperty&>(This);
	});

	ThisBind.Method("FProperty& ToFProperty()", [](T& This) -> FProperty&
	{
		return reinterpret_cast<FProperty&>(This);
	});
}

// ---------------------------------------------------------------------------
// CallBinds-phase registrations (no TRawPtr in any declaration below).
// ---------------------------------------------------------------------------

AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_EFieldIterationFlags((int32)FAngelscriptBinds::EOrder::Early, []
{
	FAngelscriptBinds::FEnumBind ThisBind = FAngelscriptBinds::Enum("EFieldIterationFlags");
	ThisBind["None"]       = EFieldIterationFlags::None;
	ThisBind["IncludeSuper"]       = EFieldIterationFlags::IncludeSuper;  // Include super class
	ThisBind["IncludeDeprecated"]      = EFieldIterationFlags::IncludeDeprecated;  // Include deprecated properties
	ThisBind["IncludeInterfaces"]        = EFieldIterationFlags::IncludeInterfaces;  // Include interfaces
	ThisBind["IncludeAll"]    = EFieldIterationFlags::IncludeAll;  // IncludeSuper | IncludeDeprecated | IncludeInterfaces
	ThisBind["Default"]  = EFieldIterationFlags::Default;  // IncludeSuper | IncludeDeprecated
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FDataPtr_Methods(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FDataPtr");

	// The origin was a USTRUCT and received its constructors from reflection;
	// the plain-struct migration binds the equivalent surface explicitly.
	ThisBind.Constructor("void f()", [](FDataPtr* Address)
	{
		new(Address) FDataPtr();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FDataPtr");

	ThisBind.Constructor("void f(const FDataPtr& Other)", [](FDataPtr* Address, const FDataPtr& Other)
	{
		new(Address) FDataPtr(Other);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FDataPtr");

	ThisBind.Method("FDataPtr& opAssign(const FDataPtr& Other)", [](FDataPtr* Address, const FDataPtr& Other) -> FDataPtr*
	{
		*Address = Other;
		return Address;
	});
	SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(ThisBind, "FDataPtr");

	ThisBind.Method("FString ToString() const", METHOD_TRIVIAL(FDataPtr, ToString));

	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FDataPtr, IsValid));

	ThisBind.Method("bool opEquals(const FDataPtr& Other) const", METHODPR_TRIVIAL(bool, FDataPtr, operator==, (const FDataPtr& Other) const));
	ThisBind.Method("bool opNotEquals(const FDataPtr& Other) const", METHODPR_TRIVIAL(bool, FDataPtr, operator!=, (const FDataPtr& Other) const));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FDataPtr_Global(static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 100, []
{
	FAngelscriptBinds::FNamespace ns("FDataPtr");

	FAngelscriptBinds::BindGlobalFunction("FDataPtr Create(const ?&out Data)", &FDataPtr::Create);
	SCRIPT_BIND_DOCUMENTATION("Create FDataPtr by input anything except right value.");
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FPropertyPtr(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 10, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FPropertyPtr");

	// Mirrors the origin's BindTRawPtrCommon surface; ToTRawPtr() is registered
	// from the deferred pass because its declaration mentions TRawPtr<FProperty>.
	ThisBind.Constructor("void f()", [](FPropertyPtr* Address)
	{
		new(Address) FPropertyPtr();
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FPropertyPtr");

	ThisBind.Constructor("void f(const FPropertyPtr& Other)", [](FPropertyPtr* Address, const FPropertyPtr& Other)
	{
		new(Address) FPropertyPtr(Other);
	});
	FAngelscriptBinds::SetPreviousBindNoDiscard(true);
	SCRIPT_TRIVIAL_NATIVE_CONSTRUCTOR(ThisBind, "FPropertyPtr");

	ThisBind.Method("FPropertyPtr& opAssign(const FPropertyPtr& Other)", [](FPropertyPtr* Address, const FPropertyPtr& Other) -> FPropertyPtr*
	{
		*Address = Other;
		return Address;
	});
	SCRIPT_TRIVIAL_NATIVE_ASSIGNMENT(ThisBind, "FPropertyPtr");

	ThisBind.Method("bool opEquals(const FPropertyPtr& Other) const", METHODPR_TRIVIAL(bool, FPropertyPtr, operator==, (const FPropertyPtr& Other) const));
	ThisBind.Method("bool opNotEquals(const FPropertyPtr& Other) const", METHODPR_TRIVIAL(bool, FPropertyPtr, operator!=, (const FPropertyPtr& Other) const));

	ThisBind.Method("FString ToString() const", METHOD_TRIVIAL(FPropertyPtr, ToString));
	ThisBind.Method("bool IsValid() const", METHOD_TRIVIAL(FPropertyPtr, IsValid));
	ThisBind.Method("void Reset()", METHOD_TRIVIAL(FPropertyPtr, Reset));
	ThisBind.Method("FDataPtr ToDataPtr() const", METHOD_TRIVIAL(FPropertyPtr, ToDataPtr));
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FField(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 20, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FField");

	// Deviation from origin: the origin instantiated the FField group with
	// T=FProperty here; the group only calls FField base methods, so the honest
	// T=FField is used (same AS surface, no layout reinterpret on the receiver).
	Bind_FFieldGroupImmediate<FField>(ThisBind);
	Bind_OtherTypeGroup<FField>(ThisBind);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FProperty(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 10, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FProperty");

	Bind_FFieldGroupImmediate<FProperty>(ThisBind);
	Bind_FPropertyGroupImmediate<FProperty>(ThisBind);
});

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FFieldClass(static_cast<int32>(FAngelscriptBinds::EOrder::Early) + 10, []
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FFieldClass");

	ThisBind.Method("FName GetFName() const", METHODPR_TRIVIAL(FName, FFieldClass, GetFName, () const));
	ThisBind.Method("FString GetName() const", METHODPR_TRIVIAL(FString, FFieldClass, GetName,() const));
	ThisBind.Method("uint64 GetId() const", METHODPR_TRIVIAL(uint64, FFieldClass, GetId,() const));
});

////////////////////////////////////////
/// FProperty subclass registrations

#define MANUAL_BIND_FPROPERTY_SUBTYPE(SubTypeProperty)\
MANUAL_BIND_REFLECTION_HANDLE(SubTypeProperty)\
AS_FORCE_LINK FAngelscriptBinds::FBind Bind_##SubTypeProperty(static_cast<int32>(FAngelscriptBinds::EOrder::Normal) + 10, []\
{\
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(#SubTypeProperty);\
	Bind_FFieldGroupImmediate<SubTypeProperty>(ThisBind);\
	Bind_FPropertyGroupImmediate<SubTypeProperty>(ThisBind);\
	Bind_OtherTypeGroup<SubTypeProperty>(ThisBind);\
});

MANUAL_BIND_FPROPERTY_SUBTYPE(FBoolProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FFloatProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FDoubleProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FInt8Property)
MANUAL_BIND_FPROPERTY_SUBTYPE(FInt16Property)
MANUAL_BIND_FPROPERTY_SUBTYPE(FIntProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FInt64Property)
MANUAL_BIND_FPROPERTY_SUBTYPE(FByteProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FUInt16Property)
MANUAL_BIND_FPROPERTY_SUBTYPE(FUInt32Property)
MANUAL_BIND_FPROPERTY_SUBTYPE(FUInt64Property)

MANUAL_BIND_FPROPERTY_SUBTYPE(FNameProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FStrProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FTextProperty)

MANUAL_BIND_FPROPERTY_SUBTYPE(FEnumProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FStructProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FObjectProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FClassProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FWeakObjectProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FSoftObjectProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FSoftClassProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FDelegateProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FMulticastInlineDelegateProperty)

MANUAL_BIND_FPROPERTY_SUBTYPE(FArrayProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FMapProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FSetProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FOptionalProperty)

MANUAL_BIND_FPROPERTY_SUBTYPE(FInterfaceProperty)
MANUAL_BIND_FPROPERTY_SUBTYPE(FFieldPathProperty)
// FLazyObjectProperty  // deprecated in a future, use TSoftObjectPtr instead.
// FMulticastSparseDelegateProperty // uncommon delegate, sparse storage, occupies no object memory
// FLargeWorldCoordinatesRealProperty // only a placeholder (stub property)
// FNetPropertyHook // UE network replication hook for custom serialization logic
// FVerseStringProperty // Verse-only string

// ---------------------------------------------------------------------------
// Deferred pass: everything whose AS declaration mentions TRawPtr<...> or the
// TFieldIterator template. Invoked once per script engine from the Manual
// module's PreCompile listener, after the Foundation pointer pass.
// ---------------------------------------------------------------------------

struct FAngelscriptType_TFieldIterator : public FAngelscriptType
{
	FString GetAngelscriptTypeName(const FAngelscriptTypeUsage& Usage) const override
	{
		return TEXT("TFieldIterator");
	}

	virtual bool CanQueryPropertyType() const override { return false; }

	bool GetCppForm(const FAngelscriptTypeUsage& Usage, FCppForm& OutCppForm) const override
	{
		// keep-with-fix (review): the origin returned a stale C++ form name
		// here; the registered template name is TFieldIterator.
		OutCppForm.TemplateObjectForm = TEXT("TFieldIterator");
		return true;
	}
};

static void Bind_TFieldIteratorDeferred()
{
	FBindFlags ItFlags;
	ItFlags.bTemplate = true;
	ItFlags.TemplateType = "<T>";

	// The whole template registers in the deferred pass: Foundation registers
	// its own pointer templates at PreCompile the same way, and splitting a
	// template declaration across phases is not a supported Runtime route.
	auto ThisBind = FAngelscriptBinds::ValueClass<FFieldIterator>("TFieldIterator<class T>", ItFlags);
	FAngelscriptType::Register(ThisBind, new FAngelscriptType_TFieldIterator());

	ThisBind.Constructor("void f(const UStruct InStruct)", &FFieldIterator::Construct);

	ThisBind.Constructor("void f(const UStruct InStruct, const EFieldIterationFlags Flags)", &FFieldIterator::ConstructWithFlag);
	SCRIPT_BIND_DOCUMENTATION("Default: IncludeSuper | IncludeDeprecated \n IncludeAll: IncludeSuper | IncludeDeprecated | IncludeInterfaces");

	ThisBind.Method("bool CanProceed() const", METHOD_TRIVIAL(FFieldIterator, CanProceed));

	// ++It
	ThisBind.Method("TFieldIterator<T>& opPreInc()", &FFieldIterator::opPreInc);

	ThisBind.Method("TRawPtr<FProperty> Proceed()", &FFieldIterator::Proceed);

	ThisBind.Method("TRawPtr<FProperty> Deref()", &FFieldIterator::Deref);
}

// The origin's Bind_FPropertyForUSTRUCT block; every declaration mentions
// TRawPtr or the TFieldIterator template, so the whole group is deferred.
static void Bind_UStructPropertyLookupDeferred()
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("UStruct");

	ThisBind.Method("TRawPtr<FProperty> FindPropertyByName(FName InName) const", [](const UStruct* ThisStruct, FName InName) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(ThisStruct != nullptr ? ThisStruct->FindPropertyByName(InName) : nullptr, TEXT("FProperty"));
	});
	SCRIPT_BIND_DOCUMENTATION("Will also find the Properties in parent classes.");

	ThisBind.Method("TRawPtr<FProperty> FindPropertyByNameNotRecursive(const FName& InName) const", [](const UStruct* ThisStruct, const FName& InName) -> Foundation::FScriptBorrowedPointer
	{
		if (ThisStruct != nullptr)
		{
			for (TFieldIterator<FProperty> PropIt(ThisStruct, EFieldIterationFlags::None); PropIt; ++PropIt)
			{
				if (FProperty* Property = *PropIt; Property->GetFName() == InName)
				{
					return MakeBorrowedFieldView(Property, TEXT("FProperty"));
				}
			}
		}
		return MakeBorrowedFieldView(nullptr, TEXT("FProperty"));
	});
	SCRIPT_BIND_DOCUMENTATION("Will only find the Properties in current class.");

	ThisBind.Method("TRawPtr<FProperty> GetPropertyLink() const",[](const UStruct* ThisStruct) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(ThisStruct != nullptr ? ThisStruct->PropertyLink : nullptr, TEXT("FProperty"));
	});

	ThisBind.Method("TRawPtr<FProperty> FindPropertyByValue(const ?&in Container, const ?&out RefValue) const",[](const UStruct* ThisStruct, const void* Container, int ContainerTypeId, const void* PropertyValue, int ValueTypeId) -> Foundation::FScriptBorrowedPointer
	{
		// keep-with-fix (review): the origin computed the container's
		// struct/class usage and then never used it; here the container argument
		// is validated and resolved (object handles are dereferenced once).
		if (ThisStruct == nullptr)
		{
			return MakeBorrowedFieldView(nullptr, TEXT("FProperty"));
		}
		void* ResolvedContainer = ResolveWildcardContainer(ThisStruct, Container, ContainerTypeId);
		if (ResolvedContainer == nullptr)
		{
			return MakeBorrowedFieldView(nullptr, TEXT("FProperty"));
		}
		for (TFieldIterator<FProperty> PropIt(ThisStruct); PropIt; ++PropIt)
		{
			FProperty* Property = *PropIt;
			const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(ResolvedContainer);
			if (ValuePtr == PropertyValue)
			{
				return MakeBorrowedFieldView(Property, TEXT("FProperty"));
			}
		}
		return MakeBorrowedFieldView(nullptr, TEXT("FProperty"));
	});

	ThisBind.Method("TFieldIterator<FProperty> PropertyIterator(EFieldIterationFlags Flags = EFieldIterationFlags::Default) const",[](const UStruct* ThisStruct, const EFieldIterationFlags Flags) -> FFieldIterator
	{
		return FFieldIterator(ThisStruct, Flags);
	});
	SCRIPT_BIND_DOCUMENTATION("Default: IncludeSuper | IncludeDeprecated \n IncludeAll: IncludeSuper | IncludeDeprecated | IncludeInterfaces");
}

// The origin's Bind_FProperty_Global block.
static void Bind_GlobalFindFPropertyByPathDeferred()
{
	FAngelscriptBinds::FNamespace ns("FProperty");

	FAngelscriptBinds::BindGlobalFunction("TRawPtr<FField> FindFPropertyByPath(const FString& InFieldPath)", [](const FString& InFieldPath) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(::FindFPropertyByPath(*InFieldPath), TEXT("FField"));
	});
	SCRIPT_BIND_DOCUMENTATION(
		"Finds a field given a path to the field (Package.Class[:Subobject:...]:FieldName)"
	);
}

// FFieldClass methods whose declarations mention TRawPtr.
static void Bind_FFieldClassDeferred()
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FFieldClass");

	ThisBind.Method("TRawPtr<FField> GetDefaultObject() const", [](const FFieldClass& Address) -> Foundation::FScriptBorrowedPointer
	{
		// FFieldClass::GetDefaultObject is non-const in UE 5.7 (it lazily
		// constructs the default object); the const AS declaration is kept.
		return MakeBorrowedFieldView(const_cast<FFieldClass&>(Address).GetDefaultObject(), TEXT("FField"));
	});

	ThisBind.Method("TRawPtr<FFieldClass> GetSuperClass() const", [](const FFieldClass& Address) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(Address.GetSuperClass(), TEXT("FFieldClass"));
	});

	ThisBind.Method("bool IsChildOf(const TRawPtr<FFieldClass> InClass) const", [](const FFieldClass& Address, const Foundation::FScriptBorrowedPointer& InClass) -> bool
	{
		const FFieldClass* Other = static_cast<const FFieldClass*>(InClass.GetAddress());
		if (Other == nullptr)
		{
			// The origin dereferenced unconditionally; a null view is not a superclass.
			return false;
		}
		return Address.IsChildOf(Other);
	});
}

static void Bind_FPropertyPtrDeferred()
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FPropertyPtr");

	ThisBind.Method("TRawPtr<FProperty> ToTRawPtr() const", [](const FPropertyPtr& Address) -> Foundation::FScriptBorrowedPointer
	{
		return MakeBorrowedFieldView(Address.RawPtr, TEXT("FProperty"));
	});
}

template<typename T>
static void RegisterDeferredSubtypeSurface(const TCHAR* TypeName)
{
	FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass(FString(TypeName));
	Bind_FFieldGroupDeferred<T>(ThisBind);
	Bind_FPropertyGroupDeferred<T>(ThisBind);
}

namespace AngelscriptAutoBind::Manual
{
	void RegisterBind_FPropertyDeferred()
	{
		if (!IsInGameThread())
		{
			return;
		}
		asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
		if (Engine == nullptr)
		{
			return;
		}
		// Registered types and functions persist for the lifetime of a script
		// engine instance, so this pass runs at most once per engine.
		static const void* RegisteredEngine = nullptr;
		if (RegisteredEngine == Engine)
		{
			return;
		}
		if (Foundation::GetRuntimeEpoch() == 0 || Engine->GetTypeIdByDecl("TRawPtr<int>") < 0)
		{
			// The Adapter/Foundation PreCompile pass has not completed yet
			// (unexpected listener order or disabled bindings); the listener
			// stays installed and retries on the next PreCompile.
			UE_LOG(LogBindFProperty, Warning,
				TEXT("Bind_FProperty deferred pass skipped: Foundation pointer pass has not completed for this engine"));
			return;
		}
		if (Engine->GetTypeIdByDecl("TRawPtr<FProperty>") < 0
			|| Engine->GetTypeIdByDecl("TRawPtr<FField>") < 0
			|| Engine->GetTypeIdByDecl("TRawPtr<FFieldClass>") < 0)
		{
			UE_LOG(LogBindFProperty, Warning,
				TEXT("Bind_FProperty deferred pass skipped: TRawPtr template validation rejected a reflection handle subtype"));
			return;
		}

		Bind_TFieldIteratorDeferred();
		Bind_UStructPropertyLookupDeferred();
		Bind_GlobalFindFPropertyByPathDeferred();
		Bind_FFieldClassDeferred();
		Bind_FPropertyPtrDeferred();

		{
			FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FField");
			Bind_FFieldGroupDeferred<FField>(ThisBind);
		}
		{
			FAngelscriptBinds ThisBind = FAngelscriptBinds::ExistingClass("FProperty");
			Bind_FFieldGroupDeferred<FProperty>(ThisBind);
			Bind_FPropertyGroupDeferred<FProperty>(ThisBind);
		}

		RegisterDeferredSubtypeSurface<FBoolProperty>(TEXT("FBoolProperty"));
		RegisterDeferredSubtypeSurface<FFloatProperty>(TEXT("FFloatProperty"));
		RegisterDeferredSubtypeSurface<FDoubleProperty>(TEXT("FDoubleProperty"));
		RegisterDeferredSubtypeSurface<FInt8Property>(TEXT("FInt8Property"));
		RegisterDeferredSubtypeSurface<FInt16Property>(TEXT("FInt16Property"));
		RegisterDeferredSubtypeSurface<FIntProperty>(TEXT("FIntProperty"));
		RegisterDeferredSubtypeSurface<FInt64Property>(TEXT("FInt64Property"));
		RegisterDeferredSubtypeSurface<FByteProperty>(TEXT("FByteProperty"));
		RegisterDeferredSubtypeSurface<FUInt16Property>(TEXT("FUInt16Property"));
		RegisterDeferredSubtypeSurface<FUInt32Property>(TEXT("FUInt32Property"));
		RegisterDeferredSubtypeSurface<FUInt64Property>(TEXT("FUInt64Property"));
		RegisterDeferredSubtypeSurface<FNameProperty>(TEXT("FNameProperty"));
		RegisterDeferredSubtypeSurface<FStrProperty>(TEXT("FStrProperty"));
		RegisterDeferredSubtypeSurface<FTextProperty>(TEXT("FTextProperty"));
		RegisterDeferredSubtypeSurface<FEnumProperty>(TEXT("FEnumProperty"));
		RegisterDeferredSubtypeSurface<FStructProperty>(TEXT("FStructProperty"));
		RegisterDeferredSubtypeSurface<FObjectProperty>(TEXT("FObjectProperty"));
		RegisterDeferredSubtypeSurface<FClassProperty>(TEXT("FClassProperty"));
		RegisterDeferredSubtypeSurface<FWeakObjectProperty>(TEXT("FWeakObjectProperty"));
		RegisterDeferredSubtypeSurface<FSoftObjectProperty>(TEXT("FSoftObjectProperty"));
		RegisterDeferredSubtypeSurface<FSoftClassProperty>(TEXT("FSoftClassProperty"));
		RegisterDeferredSubtypeSurface<FDelegateProperty>(TEXT("FDelegateProperty"));
		RegisterDeferredSubtypeSurface<FMulticastInlineDelegateProperty>(TEXT("FMulticastInlineDelegateProperty"));
		RegisterDeferredSubtypeSurface<FArrayProperty>(TEXT("FArrayProperty"));
		RegisterDeferredSubtypeSurface<FMapProperty>(TEXT("FMapProperty"));
		RegisterDeferredSubtypeSurface<FSetProperty>(TEXT("FSetProperty"));
		RegisterDeferredSubtypeSurface<FOptionalProperty>(TEXT("FOptionalProperty"));
		RegisterDeferredSubtypeSurface<FInterfaceProperty>(TEXT("FInterfaceProperty"));
		RegisterDeferredSubtypeSurface<FFieldPathProperty>(TEXT("FFieldPathProperty"));

		RegisteredEngine = Engine;
	}
}

// ---------------------------------------------------------------------------
// FFieldIterator implementations.
// ---------------------------------------------------------------------------

void FFieldIterator::Construct(FFieldIterator& Iterator, const UStruct* InStruct)
{
	new(&Iterator) FFieldIterator(InStruct);
}

void FFieldIterator::ConstructWithFlag(FFieldIterator& Iterator, const UStruct* InStruct,
	const EFieldIterationFlags Flags)
{
	new(&Iterator) FFieldIterator(InStruct, Flags);
}

Foundation::FScriptBorrowedPointer FFieldIterator::Proceed()
{
	// keep-with-fix: the origin dereferenced the iterator before the bounds
	// check (operator* asserts on a spent iterator); check first, then step.
	if (!CanProceed())
	{
		FAngelscriptManager::Throw("Iterator out of bounds.");
		return MakeBorrowedFieldView(nullptr, TEXT("FProperty"));
	}
	FProperty* Current = operator*();
	operator++();
	return MakeBorrowedFieldView(Current, TEXT("FProperty"));
}

// ++It
FFieldIterator& FFieldIterator::opPreInc(FFieldIterator& Iterator)
{
	if (Iterator.operator bool())
	{
		++Iterator;
		return Iterator;
	}
	else
	{
		FAngelscriptManager::Throw("Iterator out of bounds.");
		return Iterator;
	}
}

Foundation::FScriptBorrowedPointer FFieldIterator::Deref(FFieldIterator& Iterator)
{
	if (!Iterator.CanProceed())
	{
		FAngelscriptManager::Throw("Iterator out of bounds.");
		return MakeBorrowedFieldView(nullptr, TEXT("FProperty"));
	}
	return MakeBorrowedFieldView(Iterator.operator*(), TEXT("FProperty"));
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindDynamicNative.h"

#if PLATFORM_WINDOWS && WITH_EDITOR && !IS_MONOLITHIC
#include "AngelscriptAutoBindRuntime.h"
#include "AngelscriptManualBindCoreRegistry.h"
#include "AngelscriptManualBindCoreFoundationTypes.h"
#include "AngelscriptBinds.h"
#include "AngelscriptManager.h"
#include "AngelscriptType.h"
#include "StartAngelscriptHeaders.h"
#include "as_scriptfunction.h"
#include "EndAngelscriptHeaders.h"
#include "Components/ActorComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakFieldPtr.h"
#include "Windows/WindowsHWrapper.h"
#include <bcrypt.h>
#include "ffi.h"
#include <vector>
#include <string>
#endif

namespace AngelscriptAutoBind::DynamicNative
{
namespace
{
bool Reject(FString& Reason, const TCHAR* Value)
{
	Reason = FString(TEXT("needs static build: ")) + Value;
	return false;
}

bool QualifyType(const FJsonObject& Type, bool bReturn, const TSet<FString>& ObjectClasses,
	EValueKind& Out, FString& ObjectClass, FString& Reason)
{
	FString Canonical;
	bool bReference = false, bPointer = false;
	if (!Type.TryGetStringField(TEXT("canonicalName"), Canonical)
		|| !Type.TryGetBoolField(TEXT("reference"), bReference)
		|| !Type.TryGetBoolField(TEXT("pointer"), bPointer))
		return Reject(Reason, TEXT("missing type facts"));
	if (bReference || Canonical.Contains(TEXT("&"))) return Reject(Reason, TEXT("reference ABI not qualified"));
	if (bPointer)
	{
		// A single raw pointer to a proven UCLASS only. No pointer/reference slots or templates.
		Canonical.TrimStartAndEndInline();
		if (!Canonical.RemoveFromEnd(TEXT("*"))) return Reject(Reason, TEXT("pointer spelling mismatch"));
		Canonical.TrimEndInline();
		Canonical.RemoveFromStart(TEXT("const "));
		if (!ObjectClasses.Contains(Canonical)) return Reject(Reason, TEXT("UObject pointer class not proven"));
		ObjectClass = Canonical;
		Out = EValueKind::Object;
		return true;
	}
	static const TMap<FString, EValueKind> Scalars = {
		{TEXT("void"), EValueKind::Void}, {TEXT("bool"), EValueKind::Bool},
		{TEXT("signed char"), EValueKind::Int8}, {TEXT("int8"), EValueKind::Int8},
		{TEXT("unsigned char"), EValueKind::UInt8}, {TEXT("uint8"), EValueKind::UInt8},
		{TEXT("short"), EValueKind::Int16}, {TEXT("int16"), EValueKind::Int16},
		{TEXT("unsigned short"), EValueKind::UInt16}, {TEXT("uint16"), EValueKind::UInt16},
		{TEXT("int"), EValueKind::Int32}, {TEXT("int32"), EValueKind::Int32},
		{TEXT("unsigned int"), EValueKind::UInt32}, {TEXT("uint32"), EValueKind::UInt32},
		{TEXT("long long"), EValueKind::Int64}, {TEXT("int64"), EValueKind::Int64},
		{TEXT("unsigned long long"), EValueKind::UInt64}, {TEXT("uint64"), EValueKind::UInt64},
		{TEXT("float"), EValueKind::Float}, {TEXT("double"), EValueKind::Double}
	};
	const EValueKind* Kind = Scalars.Find(Canonical);
	if (!Kind || (*Kind == EValueKind::Void && !bReturn))
		return Reject(Reason, TEXT("enum, aggregate or unknown scalar ABI"));
	Out = *Kind;
	return true;
}
}

bool QualifySignature(const FJsonObject& Symbol, const TSet<FString>& ObjectClasses,
	FSignature& Out, FString& Reason)
{
	Out = {};
	Reason.Reset();
	FString SymbolKind;
	if (Symbol.TryGetStringField(TEXT("kind"), SymbolKind) && SymbolKind == TEXT("data-member"))
	{
		FString Access, Disposition, Declaration, Reflection, OwnerReflection;
		bool bStatic, bBitField, bDependent, bGenerated;
		const TSharedPtr<FJsonObject>* Type;
		if (!Symbol.TryGetStringField(TEXT("access"), Access) || Access != TEXT("public")
			|| !Symbol.TryGetStringField(TEXT("disposition"), Disposition) || Disposition != TEXT("direct")
			|| !Symbol.TryGetStringField(TEXT("declarationKind"), Declaration) || Declaration != TEXT("FieldDecl")
			|| !Symbol.TryGetBoolField(TEXT("static"), bStatic) || bStatic
			|| !Symbol.TryGetBoolField(TEXT("bitField"), bBitField) || bBitField
			|| !Symbol.TryGetBoolField(TEXT("templateDependent"), bDependent) || bDependent
			|| !Symbol.TryGetBoolField(TEXT("generated"), bGenerated) || bGenerated)
			return Reject(Reason, TEXT("dynamic-field-shape-unsupported"));
		if (!Symbol.TryGetStringField(TEXT("reflectionKind"), Reflection) || Reflection != TEXT("UPROPERTY"))
			return Reject(Reason, TEXT("dynamic-field-layout-unproven"));
		if (!Symbol.TryGetStringField(TEXT("ownerReflectionKind"), OwnerReflection)
			|| (OwnerReflection != TEXT("UCLASS") && OwnerReflection != TEXT("USTRUCT")))
			return Reject(Reason, TEXT("dynamic-field-owner-unproven"));
		if (!Symbol.TryGetObjectField(TEXT("returnType"), Type))
			return Reject(Reason, TEXT("dynamic-field-type-missing"));
		bool bPointer, bReference;
		if (!(*Type)->TryGetBoolField(TEXT("pointer"), bPointer) || bPointer
			|| !(*Type)->TryGetBoolField(TEXT("reference"), bReference) || bReference
			|| (*Type)->GetStringField(TEXT("canonicalName")).Contains(TEXT("volatile")))
			return Reject(Reason, TEXT("dynamic-field-storage-unsupported"));
		// Reflection and the registered value operations prove storage at prepare time.
		Out.bMethod = true;
		Out.bDataMember = true;
		if (!QualifyType(**Type, false, ObjectClasses, Out.Return, Out.ReturnClass, Reason))
		{
			Out.Return = EValueKind::Value;
			Reason.Reset();
		}
		return true;
	}
	FString Kind, Access, Disposition, Reflection, Mangled, Owner, DeclarationKind;
	bool bExported, bInline, bVirtual, bVariadic, bDeleted, bDependent, bStatic;
	if (!Symbol.TryGetStringField(TEXT("kind"), Kind) || !Symbol.TryGetStringField(TEXT("access"), Access)
		|| !Symbol.TryGetStringField(TEXT("disposition"), Disposition)
		|| !Symbol.TryGetStringField(TEXT("reflectionKind"), Reflection)
		|| !Symbol.TryGetStringField(TEXT("mangledName"), Mangled)
		|| !Symbol.TryGetStringField(TEXT("declarationKind"), DeclarationKind)
		|| !Symbol.TryGetBoolField(TEXT("exported"), bExported) || !Symbol.TryGetBoolField(TEXT("inline"), bInline)
		|| !Symbol.TryGetBoolField(TEXT("virtual"), bVirtual) || !Symbol.TryGetBoolField(TEXT("variadic"), bVariadic)
		|| !Symbol.TryGetBoolField(TEXT("deleted"), bDeleted) || !Symbol.TryGetBoolField(TEXT("templateDependent"), bDependent)
		|| !Symbol.TryGetBoolField(TEXT("static"), bStatic)) return Reject(Reason, TEXT("missing callable facts"));
	if ((Kind != TEXT("method") && Kind != TEXT("function")) || (Access != TEXT("public") && (Access != TEXT("protected") || bStatic || Kind != TEXT("method")))
		|| Disposition != TEXT("direct") || !Reflection.IsEmpty() || bDeleted || bDependent
		|| (DeclarationKind != TEXT("CXXMethod") && DeclarationKind != TEXT("FunctionDecl")))
		return Reject(Reason, TEXT("not a classified non-reflected accessible direct callable"));
	if (!bExported || bInline || Mangled.IsEmpty()) return Reject(Reason, TEXT("native export unavailable"));
	if (bVirtual) return Reject(Reason, TEXT("virtual dispatch requires static binding"));
	if (bVariadic) return Reject(Reason, TEXT("variadic ABI not qualified"));
	Out.bMethod = Kind == TEXT("method") && !bStatic;
	if (Out.bMethod)
	{
		FString OwnerReflection;
		if (!Symbol.TryGetStringField(TEXT("owner"), Owner)
			|| !Symbol.TryGetStringField(TEXT("ownerReflectionKind"), OwnerReflection)
			|| OwnerReflection != TEXT("UCLASS") || !ObjectClasses.Contains(Owner))
			return Reject(Reason, TEXT("receiver has no proven UObject ABI"));
	}
	const TSharedPtr<FJsonObject>* ReturnType;
	const TArray<TSharedPtr<FJsonValue>>* Parameters;
	if (!Symbol.TryGetObjectField(TEXT("returnType"), ReturnType)
		|| !Symbol.TryGetArrayField(TEXT("parameters"), Parameters)) return Reject(Reason, TEXT("missing signature"));
	if (!QualifyType(**ReturnType, true, ObjectClasses, Out.Return, Out.ReturnClass, Reason)) return false;
	for (const TSharedPtr<FJsonValue>& Parameter : *Parameters)
	{
		const TSharedPtr<FJsonObject>* Object;
		const TSharedPtr<FJsonObject>* Type;
		if (!Parameter->TryGetObject(Object) || !(*Object)->TryGetObjectField(TEXT("type"), Type))
			return Reject(Reason, TEXT("missing parameter type"));
		EValueKind Value;
		FString ObjectClass;
		if (!QualifyType(**Type, false, ObjectClasses, Value, ObjectClass, Reason)) return false;
		Out.Parameters.Add(Value);
		Out.ParameterClasses.Add(MoveTemp(ObjectClass));
	}
	return true;
}

#if PLATFORM_WINDOWS && WITH_EDITOR && !IS_MONOLITHIC
namespace
{
DEFINE_LOG_CATEGORY_STATIC(LogAutoBindDynamicNative, Log, All);
TAutoConsoleVariable<int32> Enabled(TEXT("as.AutoBind.DynamicNative"), 1,
	TEXT("Allow qualified Editor native bindings when project static bindings are absent."), ECVF_Default);

FString Hash(const TArray<uint8>& Bytes)
{
	uint8 Result[32];
	BCRYPT_ALG_HANDLE Algorithm = nullptr;
	BCRYPT_HASH_HANDLE Hasher = nullptr;
	ON_SCOPE_EXIT
	{
		if (Hasher) BCryptDestroyHash(Hasher);
		if (Algorithm) BCryptCloseAlgorithmProvider(Algorithm, 0);
	};
	if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0
		|| BCryptCreateHash(Algorithm, &Hasher, nullptr, 0, nullptr, 0, 0) < 0
		|| BCryptHashData(Hasher, const_cast<uint8*>(Bytes.GetData()), Bytes.Num(), 0) < 0
		|| BCryptFinishHash(Hasher, Result, sizeof(Result), 0) < 0) return {};
	return BytesToHex(Result, sizeof(Result)).ToLower();
}

bool FileMatches(const FString& Path, const FString& Expected, bool* ReadFailed = nullptr)
{
	if (ReadFailed) *ReadFailed = false;
	if (Expected.Len() != 64) return false;
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
	if (!Reader || Reader->TotalSize() < 0 || Reader->IsError())
	{
		if (ReadFailed) *ReadFailed = true;
		return false;
	}
	BCRYPT_ALG_HANDLE Algorithm = nullptr;
	BCRYPT_HASH_HANDLE Hasher = nullptr;
	ON_SCOPE_EXIT
	{
		if (Hasher) BCryptDestroyHash(Hasher);
		if (Algorithm) BCryptCloseAlgorithmProvider(Algorithm, 0);
	};
	if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0
		|| BCryptCreateHash(Algorithm, &Hasher, nullptr, 0, nullptr, 0, 0) < 0) return false;
	uint8 Buffer[64 * 1024];
	int64 Remaining = Reader->TotalSize();
	while (Remaining > 0)
	{
		const ULONG Count = static_cast<ULONG>(FMath::Min<int64>(Remaining, static_cast<int64>(sizeof(Buffer))));
		Reader->Serialize(Buffer, Count);
		if (Reader->IsError())
		{
			if (ReadFailed) *ReadFailed = true;
			return false;
		}
		if (BCryptHashData(Hasher, Buffer, Count, 0) < 0) return false;
		Remaining -= Count;
	}
	if (!Reader->Close())
	{
		if (ReadFailed) *ReadFailed = true;
		return false;
	}
	uint8 Result[32];
	return BCryptFinishHash(Hasher, Result, sizeof(Result), 0) >= 0
		&& BytesToHex(Result, sizeof(Result)).ToLower() == Expected;
}

bool Portable(const FString& Path)
{
	TArray<FString> Parts;
	Path.ParseIntoArray(Parts, TEXT("/"));
	return !Path.IsEmpty() && FPaths::IsRelative(Path) && !Path.Contains(TEXT(":"))
		&& !Path.Contains(TEXT("\\")) && !Parts.Contains(TEXT("..")) && !Parts.Contains(TEXT("."));
}

FString RootPath(const FJsonObject& Item)
{
	const FString Root = Item.GetStringField(TEXT("root"));
	const FString Path = Item.GetStringField(TEXT("path"));
	if (!Portable(Path) || (Root != TEXT("project") && Root != TEXT("engine"))) return {};
	return (Root == TEXT("project") ? FPaths::ProjectDir() : FPaths::RootDir()) / Path;
}

bool CheckInput(const FJsonObject& Item, bool* ReadFailed = nullptr)
{
	const FString Path = RootPath(Item);
	return !Path.IsEmpty() && FileMatches(Path, Item.GetStringField(TEXT("sha256")), ReadFailed);
}

ffi_type* FfiType(EValueKind Kind)
{
	switch (Kind)
	{
	case EValueKind::Void: return &ffi_type_void;
	case EValueKind::Bool: case EValueKind::UInt8: return &ffi_type_uint8;
	case EValueKind::Int8: return &ffi_type_sint8;
	case EValueKind::Int16: return &ffi_type_sint16;
	case EValueKind::UInt16: return &ffi_type_uint16;
	case EValueKind::Int32: return &ffi_type_sint32;
	case EValueKind::UInt32: return &ffi_type_uint32;
	case EValueKind::Int64: return &ffi_type_sint64;
	case EValueKind::UInt64: return &ffi_type_uint64;
	case EValueKind::Float: return &ffi_type_float;
	case EValueKind::Double: return &ffi_type_double;
	case EValueKind::Object: return &ffi_type_pointer;
	}
	return nullptr;
}

struct FCallPlan
{
	FAutoBindPlanEntry Entry;
	FSignature Signature;
	TSharedPtr<FJsonObject> Projection;
	FString Owner, Namespace, Declaration;
	TWeakObjectPtr<UClass> ReceiverClass, ReturnClass;
	TWeakObjectPtr<UStruct> FieldOwner;
	TWeakFieldPtr<FProperty> Field;
	FAngelscriptTypeUsage FieldUsage;
	bool bFieldSetter = false;
	bool bProtected = false;
	TArray<TWeakObjectPtr<UClass>> ParameterClasses;
	TArray<ffi_type*> ArgumentTypes;
	ffi_cif Cif{};
	void* Address = nullptr;
	int32 FunctionId = INDEX_NONE;
	uint64 Epoch = 0;
	bool bRetired = false;
};

struct FModuleStats
{
	int32 Eligible = 0, Registered = 0, Rejected = 0, Suppressed = 0;
	TMap<FString, int32> Reasons;
	void Reject(const FString& Reason) { ++Rejected; ++Reasons.FindOrAdd(Reason); }
};

union FValue
{
	ffi_arg Integer;
	uint64 Wide;
	float Float;
	double Double;
	void* Pointer;
	FValue() : Wide(0) {}
};

bool LiveObject(UObject* Object, UClass* Expected, bool bNullable)
{
	return (!Object && bNullable) || (Expected && Object && GUObjectArray.IsValid(Object) && ::IsValid(Object) && !Object->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)
		&& Object->IsA(Expected));
}

void Dispatch(asIScriptGeneric* Generic)
{
	auto* Plan = static_cast<FCallPlan*>(Generic->GetFunction()->GetUserData());
	if (!IsInGameThread() || !Enabled.GetValueOnGameThread() || !Plan || Plan->bRetired
		|| !FAutoBindOverrideRegistry::Get().IsActiveEpoch(Plan->Epoch))
	{
		FAngelscriptManager::Throw("Editor native binding is disabled or its epoch has retired");
		return;
	}
	const FSignature& Signature = Plan->Signature;
	if (Signature.bDataMember)
	{
		auto* Property = Plan->Field.Get();
		void* Receiver = Generic->GetObject();
		if (!Property || !Plan->FieldOwner.IsValid() || Property->GetOwnerStruct() != Plan->FieldOwner.Get()
			|| !Receiver || (Plan->ReceiverClass.IsValid()
				&& !LiveObject(static_cast<UObject*>(Receiver), Plan->ReceiverClass.Get(), false)))
		{
			FAngelscriptManager::Throw("Editor native field receiver or storage has retired");
			return;
		}
		TStrongObjectPtr<UObject> KeepAlive(Plan->ReceiverClass.IsValid() ? static_cast<UObject*>(Receiver) : nullptr);
		void* Address = Property->ContainerPtrToValuePtr<void>(Receiver);
		if (Plan->bFieldSetter)
		{
			Plan->FieldUsage.CopyValue(Generic->GetAddressOfArg(0), Address);
			return;
		}
		if (Signature.Return == EValueKind::Value)
		{
			Generic->SetReturnObject(Address);
			return;
		}
		FValue Result;
		FMemory::Memcpy(&Result, Address, Plan->FieldUsage.GetValueSize());
		switch (Signature.Return)
		{
		case EValueKind::Bool: Generic->SetReturnByte(Result.Integer != 0); break;
		case EValueKind::Int8: case EValueKind::UInt8: Generic->SetReturnByte(static_cast<asBYTE>(Result.Integer)); break;
		case EValueKind::Int16: case EValueKind::UInt16: Generic->SetReturnWord(static_cast<asWORD>(Result.Integer)); break;
		case EValueKind::Int32: case EValueKind::UInt32: Generic->SetReturnDWord(static_cast<asDWORD>(Result.Integer)); break;
		case EValueKind::Int64: case EValueKind::UInt64: Generic->SetReturnQWord(Result.Wide); break;
		case EValueKind::Float: Generic->SetReturnFloat(Result.Float); break;
		case EValueKind::Double: Generic->SetReturnDouble(Result.Double); break;
		default: break;
		}
		return;
	}
	TArray<FValue, TInlineAllocator<16>> Values;
	TArray<void*, TInlineAllocator<16>> Arguments;
	TArray<TStrongObjectPtr<UObject>, TInlineAllocator<16>> KeepAlive;
	Values.SetNum(Signature.Parameters.Num() + (Signature.bMethod ? 1 : 0));
	int32 Offset = 0;
	if (Signature.bMethod)
	{
		auto* This = static_cast<UObject*>(Generic->GetObject());
		if (!LiveObject(This, Plan->ReceiverClass.Get(), false))
		{
			FAngelscriptManager::Throw("Editor native binding requires a live compatible receiver");
			return;
		}
		KeepAlive.Emplace(This);
		Values[0].Pointer = This;
		Arguments.Add(&Values[0]);
		Offset = 1;
	}
	for (int32 Index = 0; Index < Signature.Parameters.Num(); ++Index)
	{
		FValue& Value = Values[Index + Offset];
		switch (Signature.Parameters[Index])
		{
		case EValueKind::Bool: case EValueKind::Int8: case EValueKind::UInt8: Value.Integer = Generic->GetArgByte(Index); break;
		case EValueKind::Int16: case EValueKind::UInt16: Value.Integer = Generic->GetArgWord(Index); break;
		case EValueKind::Int32: case EValueKind::UInt32: Value.Integer = Generic->GetArgDWord(Index); break;
		case EValueKind::Int64: case EValueKind::UInt64: Value.Wide = Generic->GetArgQWord(Index); break;
		case EValueKind::Float: Value.Float = Generic->GetArgFloat(Index); break;
		case EValueKind::Double: Value.Double = Generic->GetArgDouble(Index); break;
		case EValueKind::Object:
		{
			auto* Object = static_cast<UObject*>(Generic->GetArgObject(Index));
			if (!LiveObject(Object, Plan->ParameterClasses[Index].Get(), true))
			{
				FAngelscriptManager::Throw("Editor native binding object argument is invalid or incompatible");
				return;
			}
			if (Object) KeepAlive.Emplace(Object);
			Value.Pointer = Object;
			break;
		}
		default: return;
		}
		Arguments.Add(&Value);
	}
	// libffi writes at least ffi_arg for narrow integer returns.
	FValue Result;
	ffi_call(&Plan->Cif, FFI_FN(Plan->Address), &Result, Arguments.GetData());
	switch (Signature.Return)
	{
	case EValueKind::Void: break;
	case EValueKind::Bool: Generic->SetReturnByte(Result.Integer != 0); break;
	case EValueKind::Int8: case EValueKind::UInt8: Generic->SetReturnByte(static_cast<asBYTE>(Result.Integer)); break;
	case EValueKind::Int16: case EValueKind::UInt16: Generic->SetReturnWord(static_cast<asWORD>(Result.Integer)); break;
	case EValueKind::Int32: case EValueKind::UInt32: Generic->SetReturnDWord(static_cast<asDWORD>(Result.Integer)); break;
	case EValueKind::Int64: case EValueKind::UInt64: Generic->SetReturnQWord(Result.Wide); break;
	case EValueKind::Float: Generic->SetReturnFloat(Result.Float); break;
	case EValueKind::Double: Generic->SetReturnDouble(Result.Double); break;
	case EValueKind::Object:
		if (!LiveObject(static_cast<UObject*>(Result.Pointer), Plan->ReturnClass.Get(), true))
			FAngelscriptManager::Throw("Editor native binding returned an invalid object");
		else Generic->SetReturnAddress(Result.Pointer);
		break;
	}
}

bool LoadSelectedModule(const FString& Module, const TSet<FString>& Selected, FString& Reason)
{
	if (!Selected.Contains(Module)) { Reason = TEXT("module is not selected"); return false; }
	auto& Manager = FModuleManager::Get();
	if (Manager.IsModuleLoaded(*Module)) return true;
	if (!Manager.ModuleExists(*Module))
	{
		Reason = TEXT("selected module is unknown to the module manager");
		return false;
	}
	EModuleLoadResult Result;
	if (!Manager.LoadModuleWithFailureReason(*Module, Result))
	{
		Reason = FString::Printf(TEXT("selected module load failed: %d"), static_cast<int32>(Result));
		return false;
	}
	return true;
}

// Types are supplied by the static projection, never extracted from declaration text.
bool Preflight(asIScriptEngine* Engine, const FJsonObject& Script, FString& Reason)
{
	const auto HasType = [Engine, &Reason](const FString& Type)
	{
		if (Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Type)) >= 0) return true;
		Reason = TEXT("type not registered: ") + Type;
		return false;
	};
	const auto Identifier = [Engine](const FString& Name)
	{
		FTCHARToUTF8 Utf8(*Name);
		asUINT Length = 0;
		return Engine->ParseToken(Utf8.Get(), Utf8.Length(), &Length) == asTC_IDENTIFIER
			&& Length == static_cast<asUINT>(Utf8.Length());
	};
	const FString Owner = Script.GetStringField(TEXT("owner"));
	if (!Owner.IsEmpty() && !HasType(Owner)) return false;
	const FString Return = Script.GetStringField(TEXT("returnType"));
	if (!HasType(Return)) return false;
	const auto& Types = Script.GetArrayField(TEXT("parameterTypes"));
	const auto& Names = Script.GetArrayField(TEXT("parameterNames"));
	const FString Name = Script.GetStringField(TEXT("name"));
	if (Types.Num() != Names.Num() || !Identifier(Name))
	{
		Reason = TEXT("invalid static declaration projection");
		return false;
	}
	TArray<FString> Parameters;
	for (int32 Index = 0; Index < Types.Num(); ++Index)
	{
		const FString Type = Types[Index]->AsString();
		if (!HasType(Type)) return false;
		if (!Identifier(Names[Index]->AsString()) || Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Type)) == asTYPEID_VOID)
		{
			Reason = TEXT("invalid static parameter projection");
			return false;
		}
		Parameters.Add(Type + TEXT(" ") + Names[Index]->AsString());
	}
	FString Declaration = Return + TEXT(" ") + Name + TEXT("(") + FString::Join(Parameters, TEXT(", ")) + TEXT(")");
	if (Script.GetBoolField(TEXT("const"))) Declaration += TEXT(" const");
	if (Declaration != Script.GetStringField(TEXT("declaration")))
	{
		Reason = TEXT("declaration differs from static projection");
		return false;
	}
	return true;
}

TSet<FName> ProductAliasPackages;

static bool AutoBindIsProductAliasOwner(const asITypeInfo* Type)
{
    const UClass* Class = Type ? FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() : nullptr;
    return Class && ProductAliasPackages.Contains(Class->GetOutermost()->GetFName());
}

#define AUTOBIND_METHOD_PARAMETERS std::vector<const char*>
#include "AngelscriptAutoBindMethodPolicy.inl"

bool ExistingMethod(asIScriptEngine* Engine, asITypeInfo* Owner, const FJsonObject& Script, bool bProtected)
{
    const auto& Types = Script.GetArrayField(TEXT("parameterTypes"));
    std::vector<std::string> Utf8Parameters;
    Utf8Parameters.reserve(Types.Num());
    for (const auto& Type : Types) Utf8Parameters.emplace_back(TCHAR_TO_UTF8(*Type->AsString()));
    std::vector<const char*> Parameters;
    for (const auto& Type : Utf8Parameters) Parameters.push_back(Type.c_str());
    const FTCHARToUTF8 Name(*Script.GetStringField(TEXT("name")));
    const FTCHARToUTF8 Return(*Script.GetStringField(TEXT("returnType")));
    const bool bReadOnly = Script.GetBoolField(TEXT("const"));
    if (AutoBindHasMethodIdentity(Engine, Owner, Name.Get(), Return.Get(), Parameters, bReadOnly)) return true;
    const auto Usage = FAngelscriptTypeUsage::FromTypeId(Owner->GetTypeId());
    const UClass* Class = Usage.GetClass();
    const UStruct* Native = Class ? static_cast<const UStruct*>(Class) : Usage.GetUnrealStruct();
    return AutoBindHasNativeInheritedMethod(Engine, Native, Name.Get(), Return.Get(), Parameters, bReadOnly)
        || (Class && AutoBindHasNativeDescendantMethod(Engine, Class, Owner, Name.Get(), Return.Get(), Parameters, bReadOnly, bProtected));
}

bool ExistingCallable(asIScriptEngine* Engine, asITypeInfo* Owner, const FJsonObject& Script, bool bProtected = false)
{
    if (Owner && !Script.HasField(TEXT("accessor"))) return ExistingMethod(Engine, Owner, Script, bProtected);
	const FString Name = Script.GetStringField(TEXT("name"));
	const auto& Types = Script.GetArrayField(TEXT("parameterTypes"));
	const auto Compatible = [&](asIScriptFunction* Function)
	{
		if (!Function || Name != UTF8_TO_TCHAR(Function->GetName())
			|| Function->IsReadOnly() != Script.GetBoolField(TEXT("const"))
			|| Function->GetParamCount() != static_cast<asUINT>(Types.Num())) return false;
		for (int32 Index = 0; Index < Types.Num(); ++Index)
		{
			int32 TypeId = 0;
			asDWORD Flags = 0;
			Function->GetParam(Index, &TypeId, &Flags);
			const FString Type = Types[Index]->AsString();
			// Top-level const does not distinguish admitted by-value scalars.
			// Object/pointer and reference qualifiers keep their original identity.
			const bool bScalarValue = !(TypeId & asTYPEID_MASK_OBJECT)
				&& !(Flags & asTM_INOUTREF) && !Type.Contains(TEXT("&"));
			const asDWORD ComparedFlags = bScalarValue ? Flags & ~asTM_CONST : Flags;
			const asDWORD ExpectedFlags = !bScalarValue && Type.StartsWith(TEXT("const ")) ? asTM_CONST : asTM_NONE;
			if (TypeId != Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Type))
				|| ComparedFlags != ExpectedFlags) return false;
		}
		// The VM rejects duplicate ordinary methods by parameters and constness,
		// even when their return type or property-accessor trait differs.
		return true;
	};
	if (!Owner)
	{
		for (asUINT Index = 0; Index < Engine->GetGlobalFunctionCount(); ++Index)
		{
			auto* Function = Engine->GetGlobalFunctionByIndex(Index);
			if (Script.GetStringField(TEXT("namespace")) == UTF8_TO_TCHAR(Function->GetNamespace()) && Compatible(Function)) return true;
		}
		return false;
	}
	for (asUINT Index = 0; Index < Engine->GetObjectTypeCount(); ++Index)
	{
		auto* Type = Engine->GetObjectTypeByIndex(Index);
		const UClass* OwnerClass = bProtected ? FAngelscriptTypeUsage::FromTypeId(Owner->GetTypeId()).GetClass() : nullptr;
		const UClass* CandidateClass = bProtected ? FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass() : nullptr;
		const bool bProtectedDescendant = OwnerClass && CandidateClass && CandidateClass->IsChildOf(OwnerClass);
		if (Type != Owner && !Owner->DerivesFrom(Type) && !Owner->ShadowsFrom(Type) && !bProtectedDescendant) continue;
		for (asUINT Method = 0; Method < Type->GetMethodCount(); ++Method)
			if (auto* Function = Type->GetMethodByIndex(Method); Compatible(Function)) return true;
	}
	return false;
}

const TCHAR* RegistrationMessage(int32 Code)
{
	switch (Code)
	{
	case asINVALID_DECLARATION: return TEXT("asINVALID_DECLARATION: invalid function declaration");
	case asINVALID_TYPE: return TEXT("asINVALID_TYPE: type is not registered");
	case asINVALID_OBJECT: return TEXT("asINVALID_OBJECT: invalid receiver");
	case asINVALID_ARG: return TEXT("asINVALID_ARG: invalid registration argument");
	case asALREADY_REGISTERED: return TEXT("asALREADY_REGISTERED: declaration already registered");
	case asNAME_TAKEN: return TEXT("asNAME_TAKEN: name occupied");
	case asWRONG_CALLING_CONV: return TEXT("asWRONG_CALLING_CONV: incompatible calling convention");
	case asNOT_SUPPORTED: return TEXT("asNOT_SUPPORTED: registration is not supported");
	case asOUT_OF_MEMORY: return TEXT("asOUT_OF_MEMORY: registration allocation failed");
	default: return Code < 0 ? TEXT("VM registration rejected") : TEXT("registered function or call-plan userdata missing");
	}
}

void* Resolve(const FString& Module, const FString& Symbol, const FJsonObject& Identity, FString& Reason)
{
	FModuleStatus Status;
	if (!FModuleManager::Get().QueryModule(*Module, Status))
	{
		Reason = TEXT("selected module is unknown to the module manager");
		return nullptr;
	}
	if (!Status.bIsLoaded)
	{
		Reason = TEXT("selected module is not loaded");
		return nullptr;
	}
	const FString Expected = RootPath(Identity);
	const FString& Loaded = Status.FilePath;
	if (!FPaths::IsSamePath(Loaded, Expected))
	{
		Reason = TEXT("selected module is not resident at the authenticated path");
		return nullptr;
	}
	HMODULE Handle = GetModuleHandleW(*FPaths::GetCleanFilename(Loaded));
	void* Address = Handle ? reinterpret_cast<void*>(GetProcAddress(Handle, TCHAR_TO_ANSI(*Symbol))) : nullptr;
	if (!Address) { Reason = TEXT("exact native export not found"); return nullptr; }
	const auto* Base = reinterpret_cast<const uint8*>(Handle);
	const auto* Dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(Base);
	const auto* Nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(Base + Dos->e_lfanew);
	if (Dos->e_magic != IMAGE_DOS_SIGNATURE || Nt->Signature != IMAGE_NT_SIGNATURE
		|| Nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) { Reason = TEXT("not an AMD64 PE image"); return nullptr; }
	const UPTRINT Rva = reinterpret_cast<UPTRINT>(Address) - reinterpret_cast<UPTRINT>(Base);
	const auto& Exports = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
	if (Rva >= Exports.VirtualAddress && Rva < Exports.VirtualAddress + Exports.Size)
	{
		Reason = TEXT("forwarded native export rejected");
		return nullptr;
	}
	const IMAGE_SECTION_HEADER* Section = IMAGE_FIRST_SECTION(Nt);
	for (int32 Index = 0; Index < Nt->FileHeader.NumberOfSections; ++Index, ++Section)
		if (Rva >= Section->VirtualAddress && Rva < Section->VirtualAddress + Section->Misc.VirtualSize
			&& (Section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) return Address;
	Reason = TEXT("native export outside executable module sections");
	return nullptr;
}

class FSession
{
public:
	TArray<TUniquePtr<FCallPlan>> Plans;
	TMap<FString, FModuleStats> Stats;
	uint64 RegisteredEpoch = 0;
	FString SourceDigest;
	bool bFailed = false;
	FDelegateHandle ModulesChanged;

	~FSession() { FModuleManager::Get().OnModulesChanged().Remove(ModulesChanged); }

	void Report() const
	{
		for (const auto& Module : Stats)
		{
			UE_LOG(LogAutoBindDynamicNative, Display, TEXT("DynamicNative module=%s eligible=%d registered=%d rejected=%d suppressed=%d"),
				*Module.Key, Module.Value.Eligible, Module.Value.Registered, Module.Value.Rejected, Module.Value.Suppressed);
			for (const auto& Reason : Module.Value.Reasons)
				UE_LOG(LogAutoBindDynamicNative, Display, TEXT("DynamicNative module=%s count=%d reason=%s"), *Module.Key, Reason.Value, *Reason.Key);
		}
	}

	bool Execute(uint64 Epoch)
	{
		if (bFailed) return false;
		if (RegisteredEpoch)
		{
			if (Epoch < RegisteredEpoch) return false;
			RegisteredEpoch = Epoch;
			// Native functions stay in the same VM across script reloads. Renew
			// their invocation leases without registering the functions again.
			for (const auto& Plan : Plans)
				if (!Plan->bRetired) Plan->Epoch = Epoch;
			return true;
		}
		RegisteredEpoch = Epoch;
		if (!Enabled.GetValueOnGameThread()) return true;
		const auto BadInput = [this](const TCHAR* Reason)
		{
			bFailed = true;
			UE_LOG(LogAutoBindDynamicNative, Error, TEXT("DynamicNative inputs rejected: %s"), Reason);
			return false;
		};
		FString Text;
		FString ManifestPath = FPaths::ProjectConfigDir() / TEXT("AngelscriptAutoBind/AutoBindGenerated.manifest.json");
		if (!IFileManager::Get().FileExists(*ManifestPath))
			ManifestPath = FPaths::ProjectIntermediateDir() / TEXT("AngelscriptAutoBind")
				/ FApp::GetProjectName() / TEXT("AutoBindGenerated.manifest.json");
		if (!FFileHelper::LoadFileToString(Text, *ManifestPath)) return true;
		TSharedPtr<FJsonObject> Manifest;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Manifest)) return BadInput(TEXT("invalid project manifest JSON"));
		const TSharedPtr<FJsonObject>* Project;
		const TSharedPtr<FJsonObject>* Dynamic;
		if (!Manifest->TryGetObjectField(TEXT("projectBindings"), Project)
			|| !(*Project)->TryGetObjectField(TEXT("dynamicNative"), Dynamic)) return true;
		FString Payload;
		if (!(*Dynamic)->TryGetStringField(TEXT("payload"), Payload)) return BadInput(TEXT("missing payload"));
		FTCHARToUTF8 Utf8(*Payload);
		TArray<uint8> PayloadBytes;
		PayloadBytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		TSharedPtr<FJsonObject> Data;
		if (Hash(PayloadBytes) != (*Dynamic)->GetStringField(TEXT("sha256"))
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Payload), Data)
			|| Manifest->GetStringField(TEXT("platform")) != TEXT("Win64")
			|| Manifest->GetStringField(TEXT("targetType")) != TEXT("Editor")
			|| Data->GetIntegerField(TEXT("supportVersion")) != ProjectBindingsSupportVersion) return BadInput(TEXT("payload digest or target/profile mismatch"));
		SourceDigest = (*Dynamic)->GetStringField(TEXT("sha256"));
		if (FModuleManager::Get().IsModuleLoaded(*Data->GetStringField(TEXT("staticModule"))))
		{
			const TSharedPtr<FJsonObject>* StaticBuild;
			if (!(*Project)->TryGetObjectField(TEXT("staticBuild"), StaticBuild)) return BadInput(TEXT("static project module has no verified build; compile project bindings"));
			for (const auto& File : (*StaticBuild)->GetArrayField(TEXT("files")))
				if (!CheckInput(*File->AsObject())) return BadInput(TEXT("static project binary changed; compile project bindings"));
			const FString ModulePath = FModuleManager::Get().GetModuleFilename(*Data->GetStringField(TEXT("staticModule")));
			FString NativeModulePath = FPaths::ConvertRelativePathToFull(ModulePath);
			FPaths::MakePlatformFilename(NativeModulePath);
			// UE borrows an already resident DLL; retain a reference before releasing it.
			HMODULE Handle = nullptr;
			if (!GetModuleHandleExW(0, *NativeModulePath, &Handle))
				return BadInput(TEXT("static project module handle absent"));
			using FInputDigest = const ANSICHAR* (*)();
			const auto InputDigest = reinterpret_cast<FInputDigest>(FPlatformProcess::GetDllExport(Handle, TEXT("AutoBindProjectInputSha256")));
			const bool bMatches = InputDigest && FString(ANSI_TO_TCHAR(InputDigest())) == (*StaticBuild)->GetStringField(TEXT("inputSha256"));
			FPlatformProcess::FreeDllHandle(Handle);
			if (!bMatches) return BadInput(TEXT("static project compiled input mismatch; compile project bindings"));
			UE_LOG(LogAutoBindDynamicNative, Display, TEXT("DynamicNative verified static project module; epoch=%llu dynamic claims=0 input=%s"), Epoch, *(*StaticBuild)->GetStringField(TEXT("inputSha256")));
			return true;
		}
		if (!CheckInput(*Data->GetObjectField(TEXT("engineBuild")))) return BadInput(TEXT("engine build mismatch"));
		const FString SdkRoot = RootPath(*Data->GetObjectField(TEXT("sdkRoot")));
		if (SdkRoot.IsEmpty()) return BadInput(TEXT("invalid SDK root"));
		for (const auto& Value : Data->GetArrayField(TEXT("sdkFilesSha256")))
		{
			const auto Item = Value->AsObject();
			const FString Path = Item->GetStringField(TEXT("path"));
			if (!Portable(Path) || !FileMatches(SdkRoot / Path, Item->GetStringField(TEXT("sha256")))) return BadInput(TEXT("SDK digest mismatch: the project binding plan belongs to a different Runtime SDK. "
				"Close the Editor and run the installed AutoBind Build/AutoBindBuildTool/project_bindings.py refresh "
				"--project-root <project> --engine-root <engine>. If startup/build is blocked, follow "
				"Build/AutoBindBuildTool/ProjectBindings.md: Upgrade or cold-start recovery. The old plan was not loaded."));
		}
		FString Config, ModuleList;
		FString ModuleListPath = FPaths::ProjectConfigDir() / TEXT("AngelscriptAutoBind/AutoBindModules.ini");
		if (!IFileManager::Get().FileExists(*ModuleListPath))
			ModuleListPath = FPaths::ProjectPluginsDir() / Data->GetStringField(TEXT("staticModule")) / TEXT("Config/AutoBindModules.ini");
		if (!FFileHelper::LoadFileToString(Config, *(FPaths::ProjectConfigDir() / TEXT("DefaultAngelscriptAutoBind.ini")))
			|| !FFileHelper::LoadFileToString(ModuleList, *ModuleListPath)) return BadInput(TEXT("project selection/config absent"));
		Config.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		ModuleList.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		if (Config != Data->GetStringField(TEXT("projectConfig")) || ModuleList != Data->GetStringField(TEXT("moduleList"))) return BadInput(TEXT("project selection/config changed"));
		for (const auto& Source : Data->GetArrayField(TEXT("sources")))
		{
			bool ReadFailed = false;
			if (!CheckInput(*Source->AsObject(), &ReadFailed))
				return BadInput(ReadFailed ? TEXT("source IR read failed") : TEXT("source IR digest mismatch"));
		}
		return PrepareAndRegister(*Data, Epoch);
	}

	bool PrepareAndRegister(const FJsonObject& Data, uint64 Epoch)
	{
		auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
		const auto Binaries = Data.GetObjectField(TEXT("moduleBinaries"));
		TMap<FString, FString> ModuleLoads;
		TSet<FString> Selected;
		for (const auto& Module : Data.GetArrayField(TEXT("selectedModules"))) Selected.Add(Module->AsString());
		for (const FString& Module : Selected)
		{
			if (FAutoBindRegistry::Get().GetModuleMode(FName(*Module)) == EAutoBindModuleMode::Off) continue;
			FString Reason;
			const TSharedPtr<FJsonObject>* Binary;
			if (!Binaries->TryGetObjectField(Module, Binary)) Reason = TEXT("module binary identity absent");
			else if (!CheckInput(**Binary)) Reason = TEXT("module binary digest mismatch");
			else LoadSelectedModule(Module, Selected, Reason);
			ModuleLoads.Add(Module, MoveTemp(Reason));
		}
		TSet<FString> Classes;
		for (asUINT Index = 0; Index < Engine->GetObjectTypeCount(); ++Index)
		{
			auto* Type = Engine->GetObjectTypeByIndex(Index);
			if (FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass()) Classes.Add(ANSI_TO_TCHAR(Type->GetName()));
		}
		TMap<FString, bool> ValidHeaders;
		TSet<FString> NativeIdentities, Declarations;
		const auto Headers = Data.GetObjectField(TEXT("headers"));
        ProductAliasPackages.Reset();
        for (const auto& Module : Data.GetArrayField(TEXT("productAliasModules")))
            ProductAliasPackages.Add(FName(*(TEXT("/Script/") + Module->AsString())));
		for (const auto& Value : Data.GetArrayField(TEXT("entries")))
		{
			const auto Row = Value->AsObject();
			const auto Ir = Row->GetObjectField(TEXT("ir"));
			const auto Script = Row->GetObjectField(TEXT("script"));
			const FString Module = Ir->GetStringField(TEXT("declaringModule"));
			if (FAutoBindRegistry::Get().GetModuleMode(FName(*Module)) != EAutoBindModuleMode::Direct) continue;
			FModuleStats& Stat = Stats.FindOrAdd(Module);
			const TSharedPtr<FJsonObject>* NativeSignature = nullptr;
			if (Ir->TryGetObjectField(TEXT("nativeSignature"), NativeSignature)
				&& (*NativeSignature)->GetStringField(TEXT("backend")) == TEXT("static"))
			{
				Stat.Reject(TEXT("needs static build: exact native signature"));
				continue;
			}
			FString Reason;
			auto Plan = MakeUnique<FCallPlan>();
			const bool bQualified = QualifySignature(*Ir, Classes, Plan->Signature, Reason);
			if (bQualified && !Script->HasField(TEXT("error"))) ++Stat.Eligible;
			if (!Script->HasField(TEXT("error")))
			{
				FAngelscriptBinds::FNamespace Namespace(Script->GetStringField(TEXT("namespace")));
				FString PreflightReason;
				if (!Preflight(Engine, *Script, PreflightReason)) { Stat.Reject(PreflightReason); continue; }
			}
			if (!bQualified || Script->HasField(TEXT("error")))
			{
				Stat.Reject(Reason.IsEmpty() ? TEXT("needs static build: script projection unavailable") : Reason);
				continue;
			}
			const TSharedPtr<FJsonObject>* Binary;
			if (!Binaries->TryGetObjectField(Module, Binary)) { Stat.Reject(TEXT("module binary identity absent")); continue; }
			const FString* LoadReason = ModuleLoads.Find(Module);
			if (!LoadReason) { Stat.Reject(TEXT("module is not selected")); continue; }
			if (!LoadReason->IsEmpty()) { Stat.Reject(*LoadReason); continue; }
			const FString Header = Ir->GetStringField(TEXT("headerPath"));
			bool* ValidHeader = ValidHeaders.Find(Header);
			if (!ValidHeader)
			{
				FString HeaderHash;
				const bool bValid = Portable(Header) && Headers->TryGetStringField(Header, HeaderHash)
					&& FileMatches(FPaths::RootDir() / Header, HeaderHash);
				ValidHeader = &ValidHeaders.Add(Header, bValid);
			}
			if (!*ValidHeader) { Stat.Reject(TEXT("native header identity mismatch")); continue; }
			if (!Plan->Signature.bDataMember)
			{
				Plan->Address = Resolve(Module, Ir->GetStringField(TEXT("mangledName")), **Binary, Reason);
				if (!Plan->Address) { Stat.Reject(Reason); continue; }
			}
			Plan->bProtected = Ir->GetStringField(TEXT("access")) == TEXT("protected");
			Plan->Projection = Script;
			Plan->Owner = Script->GetStringField(TEXT("owner"));
			Plan->Namespace = Script->GetStringField(TEXT("namespace"));
			Plan->Declaration = Script->GetStringField(TEXT("declaration"));
			FAngelscriptBinds::FNamespace Namespace(Plan->Namespace);
			asITypeInfo* Owner = Plan->Signature.bMethod ? Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*Plan->Owner)) : nullptr;
			if (Plan->Signature.bMethod && !Owner) { Stat.Reject(TEXT("type not registered: ") + Plan->Owner); continue; }
			if (ExistingCallable(Engine, Owner, *Script, Plan->bProtected))
			{
				Stat.Reject(Plan->bProtected ? TEXT("shadowed-by-script-visible-method") : TEXT("already provided by Existing VM callable"));
				continue;
			}
			Plan->ReceiverClass = Owner ? FAngelscriptTypeUsage::FromTypeId(Owner->GetTypeId()).GetClass() : nullptr;
			if (Plan->Signature.bDataMember)
			{
				const auto OwnerUsage = FAngelscriptTypeUsage::FromTypeId(Owner->GetTypeId());
				UStruct* NativeOwner = OwnerUsage.GetClass();
				if (!NativeOwner) NativeOwner = OwnerUsage.GetUnrealStruct();
				const FString FieldName = Script->GetStringField(TEXT("nativeFieldName"));
				if (Ir->GetStringField(TEXT("owner")) != Plan->Owner
					|| Ir->GetStringField(TEXT("canonicalName")) != Plan->Owner + TEXT("::") + FieldName)
				{ Stat.Reject(TEXT("dynamic-field-projection-identity-mismatch")); continue; }
				auto* Property = NativeOwner ? FindFProperty<FProperty>(NativeOwner, *FieldName) : nullptr;
				const auto Usage = FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl(
					TCHAR_TO_UTF8(*Script->GetStringField(TEXT("fieldType")))));
				if (!Property || Property->GetOwnerStruct() != NativeOwner || Property->ArrayDim != 1
					|| !Usage.IsValid() || !Usage.CanCopy() || !Usage.CanConstruct() || !Usage.CanDestruct()
					|| !Usage.MatchesProperty(Property, FAngelscriptType::InContainer) || Usage.GetValueSize() != Property->GetSize()
					|| (CastField<FBoolProperty>(Property) && !CastFieldChecked<FBoolProperty>(Property)->IsNativeBool()))
				{ Stat.Reject(TEXT("dynamic-field-storage-type-mismatch")); continue; }
				bool bExistingProperty = Property->HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintAssignable | CPF_Deprecated)
					|| (Property->HasAnyPropertyFlags(CPF_Edit) && !Property->HasAnyPropertyFlags(CPF_EditConst));
#if WITH_METADATA
				bExistingProperty |= Property->HasMetaData(TEXT("NotInAngelscript")) || Property->HasMetaData(TEXT("ScriptReadOnly"))
					|| Property->HasMetaData(TEXT("ScriptReadWrite")) || Property->HasMetaData(TEXT("ScriptEditOnly"));
#endif
				for (asUINT Index = 0; Index < Owner->GetPropertyCount(); ++Index)
				{
					const char* Name = nullptr;
					if (Owner->GetProperty(Index, &Name) >= 0 && Name && FieldName == UTF8_TO_TCHAR(Name)) bExistingProperty = true;
				}
				if (bExistingProperty) { Stat.Reject(TEXT("dynamic-field-existing-native-exposure-policy")); continue; }
				const int32 FieldTypeId = Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Script->GetStringField(TEXT("fieldType"))));
				if (Plan->Signature.Return == EValueKind::Value && (!(FieldTypeId & asTYPEID_MASK_OBJECT)
					|| (FieldTypeId & asTYPEID_OBJHANDLE)))
				{ Stat.Reject(TEXT("dynamic-field-value-abi-unqualified")); continue; }
				Plan->bFieldSetter = Script->GetStringField(TEXT("accessor")) == TEXT("set");
				if (Plan->bFieldSetter && Property->HasAnyPropertyFlags(CPF_EditConst | CPF_BlueprintReadOnly))
				{ Stat.Reject(TEXT("dynamic-field-write-policy")); continue; }
				Plan->Field = Property;
				Plan->FieldOwner = NativeOwner;
				Plan->FieldUsage = Usage;
			}

			const auto ClassFor = [Engine](const FString& Declaration) -> UClass*
			{
				return FAngelscriptTypeUsage::FromTypeId(Engine->GetTypeIdByDecl(TCHAR_TO_UTF8(*Declaration))).GetClass();
			};
			if (Plan->Signature.Return == EValueKind::Object) Plan->ReturnClass = ClassFor(Plan->Signature.ReturnClass);
			for (const FString& Class : Plan->Signature.ParameterClasses)
				Plan->ParameterClasses.Add(Class.IsEmpty() ? nullptr : ClassFor(Class));
			Plan->Entry.Module = FName(*Module);
			Plan->Entry.BindingId = Module + TEXT("|") + Ir->GetStringField(TEXT("overloadKey"));
			if (Plan->Signature.bDataMember) Plan->Entry.BindingId += TEXT("|") + Script->GetStringField(TEXT("accessor"));
			Plan->Entry.RegistrationKey = Plan->Owner + TEXT("|") + Plan->Namespace + TEXT("|") + Plan->Declaration;
			Plan->Entry.Fingerprint = TEXT("GeneratedDirect|Editor|MSVC-x64|libffi-3.4.6|") + SourceDigest + TEXT("|") + (*Binary)->GetStringField(TEXT("sha256"));
			Plan->Entry.Kind = EAutoBindBindingKind::Function;
			Plan->Entry.Stage = EAutoBindStage::Function;
			if (NativeIdentities.Contains(Plan->Entry.BindingId) || Declarations.Contains(Plan->Entry.RegistrationKey))
			{
				Stat.Reject(TEXT("duplicate native or script identity in input"));
				continue;
			}
			NativeIdentities.Add(Plan->Entry.BindingId);
			Declarations.Add(Plan->Entry.RegistrationKey);
			if (Plan->Signature.bMethod) Plan->ArgumentTypes.Add(&ffi_type_pointer);
			for (EValueKind Kind : Plan->Signature.Parameters) Plan->ArgumentTypes.Add(FfiType(Kind));
			if (!Plan->Signature.bDataMember && ffi_prep_cif(&Plan->Cif, FFI_WIN64, Plan->ArgumentTypes.Num(), FfiType(Plan->Signature.Return), Plan->ArgumentTypes.GetData()) != FFI_OK)
			{
				Stat.Reject(TEXT("libffi CIF rejected"));
				continue;
			}
			Plan->Epoch = Epoch;
			Plans.Add(MoveTemp(Plan));
		}
		return RegisterPlans(Engine, Epoch, [](FCallPlan& Plan)
		{
			const int32 FunctionId = Plan.Signature.bMethod
				? FAngelscriptBinds::BindMethodDirect(Plan.Owner, Plan.Declaration, asFUNCTION(Dispatch), asCALL_GENERIC, FASBindFunctionPointers{}, &Plan)
				: FAngelscriptBinds::BindGlobalGenericFunction(Plan.Declaration, &Dispatch, &Plan);
			if (FunctionId >= 0 && Plan.bProtected) static_cast<asCScriptFunction*>(FAngelscriptBinds::GetPreviousBind())->SetProtected(true);
			if (FunctionId >= 0 && Plan.Signature.bDataMember) FAngelscriptBinds::SetPreviousBindIsPropertyAccessor(true);
			if (FunctionId >= 0 && !Plan.Signature.bDataMember)
			{
				const auto* Function = FAngelscriptBinds::GetPreviousBind();
				if (Function && Function->GetUserData() == &Plan)
					RecordCppFunctionIdentity(Function, *Plan.Entry.BindingId, true);
			}
			return FunctionId;
		});
	}

	bool RegisterPlans(asIScriptEngine* Engine, uint64 Epoch, TFunctionRef<int32(FCallPlan&)> Register)
	{
		for (const auto& Plan : Plans)
		{
			FModuleStats* ModuleStats = Stats.Find(Plan->Entry.Module.ToString());
			if (!ModuleStats)
			{
				UE_LOG(LogAutoBindDynamicNative, Error, TEXT("DynamicNative plan has no module statistics: %s"), *Plan->Entry.Module.ToString());
				bFailed = true;
				break;
			}
			FModuleStats& Stat = *ModuleStats;
			FAngelscriptBinds::FNamespace Namespace(Plan->Namespace);
			auto* Owner = Plan->Signature.bMethod ? Engine->GetTypeInfoByDecl(TCHAR_TO_UTF8(*Plan->Owner)) : nullptr;
			if (ExistingCallable(Engine, Owner, *Plan->Projection, Plan->bProtected))
			{
				Stat.Reject(Plan->bProtected ? TEXT("shadowed-by-script-visible-method") : TEXT("already provided by Existing VM callable"));
				Plan->bRetired = true;
				continue;
			}
			auto& Registry = FAutoBindRegistry::Get();
			const FName Symbol(*Plan->Entry.BindingId);
			TOptional<FAutoBindRecord> Previous;
			if (const auto* Existing = Registry.Find(Plan->Entry.Module, Symbol)) Previous = *Existing;
			if (!Registry.TryRegister(Plan->Entry.Module, Symbol, EAutoBindSource::GeneratedDirect))
			{
				++Stat.Suppressed;
				continue;
			}
			const FAutoBindRecord Claim = *Registry.Find(Plan->Entry.Module, Symbol);
			const int32 FunctionId = Register(*Plan);
			asIScriptFunction* Function = FunctionId >= 0 ? Engine->GetFunctionById(FunctionId) : nullptr;
			const bool bRegistered = Function && Function->GetUserData() == Plan.Get();
			FAutoBindPlanRegistry::Get().RecordCommit(Plan->Entry, Epoch,
				bRegistered ? EAutoBindCommitStatus::Committed : EAutoBindCommitStatus::Failed,
				FString::Printf(TEXT("Editor GENERIC/libffi functionId=%d message=%s"), FunctionId,
					bRegistered ? TEXT("registered") : RegistrationMessage(FunctionId)), Stat.Registered);
			if (!bRegistered)
			{
				const FString Message = FString::Printf(TEXT("VM registration failed id=%d message=%s"), FunctionId, RegistrationMessage(FunctionId));
				Stat.Reject(Message);
				UE_LOG(LogAutoBindDynamicNative, Warning, TEXT("DynamicNative rejected native=%s declaration=%s %s"), *Plan->Entry.BindingId, *Plan->Declaration, *Message);
				Plan->bRetired = true;
				if (!Registry.RejectRegistration(Claim, Previous))
				{
					bFailed = true;
					UE_LOG(LogAutoBindDynamicNative, Error, TEXT("DynamicNative failed to roll back claim: %s"), *Plan->Entry.BindingId);
				}
				continue;
			}
			++Stat.Registered;
			Plan->FunctionId = FunctionId;
		}
		Report();
		return !bFailed;
	}
};
TWeakPtr<FSession> ActiveSession;
#if WITH_DEV_AUTOMATION_TESTS
TWeakPtr<FSession> TestSession;
void BatchInheritanceNoop(asIScriptGeneric*) {}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindDynamicModuleResolutionTest,
	"AngelscriptAutoBind.Generator.DynamicNative.ModuleResolution", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindDynamicModuleResolutionTest::RunTest(const FString& Parameters)
{
	FJsonObject Identity;
	FString Reason;
	TestTrue(TEXT("unknown module rejects before reading identity or querying exports"),
		Resolve(TEXT("AutoBindDynamicUnknownModuleTest"), TEXT("UnusedExport"), Identity, Reason) == nullptr);
	TestEqual(TEXT("unknown module rejection explains missing manager entry"), Reason,
		FString(TEXT("selected module is unknown to the module manager")));
	const FName Unloaded(TEXT("AutoBindDynamicUnloadedModuleTest"));
	FModuleManager::Get().AddModule(Unloaded);
	FModuleStatus Status;
	if (!TestTrue(TEXT("unloaded module is known"), FModuleManager::Get().QueryModule(Unloaded, Status))) return false;
	if (!TestFalse(TEXT("test does not load a module"), Status.bIsLoaded)) return false;
	TestTrue(TEXT("known unloaded module rejects before reading identity or querying exports"),
		Resolve(Unloaded.ToString(), TEXT("UnusedExport"), Identity, Reason) == nullptr);
	TestEqual(TEXT("unloaded module rejection explains residency requirement"), Reason,
		FString(TEXT("selected module is not loaded")));
	TestFalse(TEXT("rejected module remains unloaded"), FModuleManager::Get().IsModuleLoaded(Unloaded));
	TestFalse(TEXT("unselected modules are never loaded"), LoadSelectedModule(Unloaded.ToString(), {}, Reason));
	TestEqual(TEXT("selection is checked before the manager"), Reason, FString(TEXT("module is not selected")));
	const FString Unknown(TEXT("AutoBindDynamicUnknownModuleTest"));
	TestFalse(TEXT("selected unknown module still rejects"), LoadSelectedModule(Unknown, {Unknown}, Reason));
	TestEqual(TEXT("unknown selected module reason"), Reason, FString(TEXT("selected module is unknown to the module manager")));
	FString SelectedEngineModule;
	for (const TCHAR* Candidate : {TEXT("GeometryAlgorithms"), TEXT("GeometryCore"), TEXT("LocalFileNetworkReplayStreaming")})
	{
		if (!FModuleManager::Get().IsModuleLoaded(Candidate) && FModuleManager::Get().ModuleExists(Candidate))
		{
			SelectedEngineModule = Candidate;
			break;
		}
	}
	if (!TestFalse(TEXT("an unloaded engine module is available for the transition test"), SelectedEngineModule.IsEmpty())) return false;
	Reason.Reset();
	TestTrue(TEXT("selected engine module loads through the module manager"), LoadSelectedModule(SelectedEngineModule, {SelectedEngineModule}, Reason));
	TestTrue(TEXT("selected engine module is now resident"), FModuleManager::Get().IsModuleLoaded(*SelectedEngineModule));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindDynamicPreflightTest,
	"AngelscriptAutoBind.Generator.DynamicNative.Preflight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindDynamicPreflightTest::RunTest(const FString& Parameters)
{
	const FString DigestFile = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("AutoBindDigest-"), TEXT(".bin"));
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*DigestFile); };
	TArray<uint8> DigestBytes;
	DigestBytes.SetNumUninitialized(2 * 64 * 1024 + 17);
	for (int32 Index = 0; Index < DigestBytes.Num(); ++Index) DigestBytes[Index] = static_cast<uint8>(Index % 251);
	const FString ExpectedDigest = Hash(DigestBytes);
	if (!TestEqual(TEXT("digest matches SHA-256 reference"), ExpectedDigest,
		FString(TEXT("1ec3437cee3cccf3647e130524ade52848571960a3340ae33573beef17d330b3")))
		|| !TestTrue(TEXT("digest fixture written"), FFileHelper::SaveArrayToFile(DigestBytes, *DigestFile))) return false;
	bool ReadFailed = true;
	TestTrue(TEXT("streamed digest matches across full and partial chunks"), FileMatches(DigestFile, ExpectedDigest, &ReadFailed));
	TestFalse(TEXT("matching input was read successfully"), ReadFailed);
	FString WrongDigest = ExpectedDigest;
	WrongDigest[0] = WrongDigest[0] == '0' ? '1' : '0';
	TestFalse(TEXT("digest mismatch remains rejected"), FileMatches(DigestFile, WrongDigest, &ReadFailed));
	TestFalse(TEXT("digest mismatch is not a read failure"), ReadFailed);
	if (!TestTrue(TEXT("digest fixture removed"), IFileManager::Get().Delete(*DigestFile))) return false;
	TestFalse(TEXT("missing file remains rejected"), FileMatches(DigestFile, ExpectedDigest, &ReadFailed));
	TestTrue(TEXT("missing file is identified as a read failure"), ReadFailed);

	auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
	TSharedPtr<FJsonObject> Script;
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT(R"JSON({
		"owner":"UObject","namespace":"","name":"Query","const":false,
		"returnType":"bool","parameterTypes":["UObject"],"parameterNames":["Object"],
		"declaration":"bool Query(UObject Object)"
	})JSON")), Script);
	if (!TestTrue(TEXT("fixture parses"), Script.IsValid())) return false;
	FAngelscriptBinds::FNamespace Namespace("");
	FString Reason;
	TestTrue(TEXT("static projection with registered types passes"), Preflight(Engine, *Script, Reason));
	const FString Missing(TEXT("UAutoBindDynamicMissingType"));
	Script->SetArrayField(TEXT("parameterTypes"), {MakeShared<FJsonValueString>(Missing)});
	TestFalse(TEXT("missing parameter rejects before registration"), Preflight(Engine, *Script, Reason));
	TestEqual(TEXT("missing parameter reason names type"), Reason, TEXT("type not registered: ") + Missing);
	Script->SetArrayField(TEXT("parameterTypes"), {MakeShared<FJsonValueString>(TEXT("UObject"))});
	Script->SetStringField(TEXT("returnType"), Missing);
	TestFalse(TEXT("missing return rejects before registration"), Preflight(Engine, *Script, Reason));
	TestEqual(TEXT("missing return reason names type"), Reason, TEXT("type not registered: ") + Missing);
	Script->SetStringField(TEXT("returnType"), TEXT("bool"));
	Script->SetStringField(TEXT("owner"), Missing);
	TestFalse(TEXT("missing owner rejects before registration"), Preflight(Engine, *Script, Reason));
	TestEqual(TEXT("missing owner reason names type"), Reason, TEXT("type not registered: ") + Missing);
	Script->SetStringField(TEXT("owner"), TEXT("UObject"));
	Script->SetStringField(TEXT("declaration"), TEXT("bool Query(UObject)"));
	TestFalse(TEXT("declaration cannot diverge from static projection"), Preflight(Engine, *Script, Reason));
	Script->SetArrayField(TEXT("parameterNames"), {MakeShared<FJsonValueString>(TEXT("in"))});
	TestFalse(TEXT("VM tokenizer rejects reserved parameter name"), Preflight(Engine, *Script, Reason));
	Script->SetStringField(TEXT("owner"), TEXT("AActor"));
	Script->SetStringField(TEXT("name"), TEXT("SetInstigator"));
	Script->SetBoolField(TEXT("const"), false);
	Script->SetArrayField(TEXT("parameterTypes"), {MakeShared<FJsonValueString>(TEXT("APawn"))});
	// Return values and parameter names do not distinguish duplicate ordinary VM methods.
	Script->SetStringField(TEXT("returnType"), TEXT("int"));
	TestTrue(TEXT("existing reflected accessor is found without registering again"),
		ExistingCallable(Engine, Engine->GetTypeInfoByDecl("AActor"), *Script));
	Script->SetStringField(TEXT("owner"), TEXT("UParticleModuleLocationPrimitiveCylinder"));
	Script->SetStringField(TEXT("name"), TEXT("InitializeDefaults"));
	Script->SetArrayField(TEXT("parameterTypes"), {});
	TestTrue(TEXT("shadow-inherited method is found even without local methods"),
		ExistingCallable(Engine, Engine->GetTypeInfoByDecl("UParticleModuleLocationPrimitiveCylinder"), *Script));
	Script->SetArrayField(TEXT("parameterTypes"), {MakeShared<FJsonValueString>(TEXT("bool"))});
	TestFalse(TEXT("an incompatible overload is not suppressed"),
		ExistingCallable(Engine, Engine->GetTypeInfoByDecl("UParticleModuleLocationPrimitiveCylinder"), *Script));
	for (const char* Declaration : {"void AutoBindDynamicConstValueProbe(const uint Value)",
		"void AutoBindDynamicConstReferenceProbe(const uint&in Value)"})
	{
		if (!Engine->GetGlobalFunctionByDecl(Declaration))
			if (!TestTrue(TEXT("const parameter probe registers"),
				FAngelscriptBinds::BindGlobalGenericFunction(FString(UTF8_TO_TCHAR(Declaration)), &BatchInheritanceNoop, nullptr) >= 0)) return false;
	}
	Script->SetStringField(TEXT("owner"), TEXT(""));
	Script->SetStringField(TEXT("name"), TEXT("AutoBindDynamicConstValueProbe"));
	Script->SetArrayField(TEXT("parameterTypes"), {MakeShared<FJsonValueString>(TEXT("uint"))});
	TestTrue(TEXT("by-value scalar top-level const cannot create an ambiguous overload"),
		ExistingCallable(Engine, nullptr, *Script));
	Script->SetBoolField(TEXT("const"), true);
	TestFalse(TEXT("method constness remains distinct"), ExistingCallable(Engine, nullptr, *Script));
	Script->SetBoolField(TEXT("const"), false);
	Script->SetStringField(TEXT("name"), TEXT("AutoBindDynamicConstReferenceProbe"));
	TestFalse(TEXT("const reference does not suppress a by-value overload"), ExistingCallable(Engine, nullptr, *Script));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindDynamicIsolationTest,
	"AngelscriptAutoBind.Generator.DynamicNative.Isolation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindDynamicIsolationTest::RunTest(const FString& Parameters)
{
	auto& Registry = FAutoBindRegistry::Get();
	const FName Module(TEXT("AutoBindDynamicIsolationTest"));
	const bool bEnabled = Registry.IsEnabled();
	const auto Mode = Registry.GetModuleMode(Module);
	auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
	auto* Function = Engine->GetGlobalFunctionByIndex(0);
	if (!TestTrue(TEXT("existing VM function available for result validation"), Function != nullptr)) return false;
	Registry.SetEnabledForTesting(true);
	Registry.SetModuleModeForTesting(Module, EAutoBindModuleMode::Direct);
	void* PreviousUserData = Function->GetUserData();
	FSession Session;
	ON_SCOPE_EXIT
	{
		Function->SetUserData(PreviousUserData);
		for (const auto& Plan : Session.Plans)
			if (const auto* Record = Registry.Find(Module, FName(*Plan->Entry.BindingId)))
			{
				const FAutoBindRecord Claim = *Record;
				Registry.RejectRegistration(Claim, {});
			}
		Registry.SetModuleModeForTesting(Module, Mode);
		Registry.SetEnabledForTesting(bEnabled);
	};
	for (int32 Index = 0; Index < 3; ++Index)
	{
		auto Plan = MakeUnique<FCallPlan>();
		Plan->Entry.Module = Module;
		Plan->Entry.BindingId = FString::Printf(TEXT("DynamicIsolation%d"), Index);
		Plan->Declaration = TEXT("void AutoBindDynamicIsolationQuery()");
		Plan->Projection = MakeShared<FJsonObject>();
		Plan->Projection->SetStringField(TEXT("name"), TEXT("AutoBindDynamicIsolationQuery"));
		Plan->Projection->SetStringField(TEXT("namespace"), TEXT(""));
		Plan->Projection->SetBoolField(TEXT("const"), false);
		Plan->Projection->SetArrayField(TEXT("parameterTypes"), {});
		Session.Plans.Add(MoveTemp(Plan));
	}
	Session.Stats.Add(Module.ToString());
	const FName First(*Session.Plans[0]->Entry.BindingId);
	TestTrue(TEXT("lower priority producer initially holds first claim"), Registry.TryRegister(Module, First, EAutoBindSource::ReflectedDispatch));
	const FAutoBindRecord Previous = *Registry.Find(Module, First);
	int32 Calls = 0;
	// Inject a VM return code without submitting a deliberately invalid declaration to the shared VM.
	TestTrue(TEXT("rejected entries do not abort publication"), Session.RegisterPlans(Engine, 1, [&](FCallPlan& Plan)
	{
		if (++Calls < 3) return static_cast<int32>(asINVALID_DECLARATION);
		Function->SetUserData(&Plan);
		return Function->GetId();
	}));
	TestEqual(TEXT("publication reaches the following entry"), Calls, 3);
	const auto& Stats = Session.Stats[Module.ToString()];
	TestEqual(TEXT("both failed entries rejected"), Stats.Rejected, 2);
	TestEqual(TEXT("later real function result accepted"), Stats.Registered, 1);
	TestEqual(TEXT("failure records code and explanatory message"), Stats.Reasons.FindRef(
		TEXT("VM registration failed id=-10 message=asINVALID_DECLARATION: invalid function declaration")), 2);
	const auto* Restored = Registry.Find(Module, First);
	TestTrue(TEXT("superseded producer restored with its original generation"), Restored
		&& Restored->Source == Previous.Source && Restored->Generation == Previous.Generation);
	const FName Second(*Session.Plans[1]->Entry.BindingId);
	TestTrue(TEXT("failed claim without predecessor removed"), Registry.Find(Module, Second) == nullptr);
	TestTrue(TEXT("another producer can claim failed entry"), Registry.TryRegister(Module, Second, EAutoBindSource::ReflectedDispatch));
	TestTrue(TEXT("failed plan retired, successful plan remains live"), Session.Plans[0]->bRetired && !Session.Plans[2]->bRetired);

	FSession Batch;
	Batch.Stats.Add(Module.ToString());
	const FString ProbeName = TEXT("AutoBindDynamicBatchInheritanceProbe") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	ON_SCOPE_EXIT
	{
		// This VM has no config-group removal; leave the test-only no-op with no plan pointer.
		for (const auto& Plan : Batch.Plans)
			if (Plan->FunctionId >= 0) Engine->GetFunctionById(Plan->FunctionId)->SetUserData(nullptr);
		for (const auto& Plan : Batch.Plans)
			if (const auto* Record = Registry.Find(Module, FName(*Plan->Entry.BindingId)))
			{
				const FAutoBindRecord Claim = *Record;
				Registry.RejectRegistration(Claim, {});
			}
	};
	for (const FString Owner : {FString(TEXT("AActor")), FString(TEXT("AWorldDataLayers"))})
	{
		auto Plan = MakeUnique<FCallPlan>();
		Plan->Entry.Module = Module;
		Plan->Entry.BindingId = Owner + TEXT("::") + ProbeName;
		Plan->Owner = Owner;
		Plan->Signature.bMethod = true;
		Plan->Declaration = TEXT("void ") + ProbeName + TEXT("()");
		Plan->Projection = MakeShared<FJsonObject>();
		Plan->Projection->SetStringField(TEXT("name"), ProbeName);
		Plan->Projection->SetBoolField(TEXT("const"), false);
		Plan->Projection->SetArrayField(TEXT("parameterTypes"), {});
		Batch.Plans.Add(MoveTemp(Plan));
	}
	TestTrue(TEXT("test receiver inherits the base VM methods"), Engine->GetTypeInfoByDecl("AWorldDataLayers")->ShadowsFrom(Engine->GetTypeInfoByDecl("AActor")));
	int32 BatchCalls = 0;
	TestTrue(TEXT("base-then-derived batch succeeds without duplicate VM registration"), Batch.RegisterPlans(Engine, 1, [&](FCallPlan& Plan)
	{
		++BatchCalls;
		return FAngelscriptBinds::BindMethodDirect(Plan.Owner, Plan.Declaration, asFUNCTION(BatchInheritanceNoop), asCALL_GENERIC, FASBindFunctionPointers{}, &Plan);
	}));
	TestEqual(TEXT("only base method reaches the registration API"), BatchCalls, 1);
	TestEqual(TEXT("base method registers"), Batch.Stats[Module.ToString()].Registered, 1);
	TestEqual(TEXT("derived duplicate is rejected before the VM"), Batch.Stats[Module.ToString()].Reasons.FindRef(TEXT("already provided by Existing VM callable")), 1);
	TestTrue(TEXT("derived duplicate takes no claim"), Registry.Find(Module, FName(*Batch.Plans[1]->Entry.BindingId)) == nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindDynamicCollectedReceiverTest,
	"AngelscriptAutoBind.Generator.DynamicNative.CollectedReceiver", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindDynamicCollectedReceiverTest::RunTest(const FString& Parameters)
{
	const auto Session = TestSession.Pin();
	if (!TestTrue(TEXT("Editor producer shares Core lifetime"), Session.IsValid())) return false;
	FCallPlan* ReceiverPlan = nullptr;
	for (const auto& Plan : Session->Plans)
		if (Plan->FunctionId >= 0 && !Plan->bRetired && Plan->ReceiverClass.IsValid()
			&& Plan->ReceiverClass->IsChildOf(UActorComponent::StaticClass())
			&& !Plan->ReceiverClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
			&& Plan->Signature.Return == EValueKind::Bool && Plan->Signature.Parameters.Num() == 1
			&& (Plan->Signature.Parameters[0] == EValueKind::Int32 || Plan->Signature.Parameters[0] == EValueKind::UInt32))
		{
			ReceiverPlan = Plan.Get();
			break;
		}
	if (!TestNotNull(TEXT("selected dynamic receiver method is registered"), ReceiverPlan)) return false;
	auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
	auto* Function = Engine->GetFunctionById(ReceiverPlan->FunctionId);
	if (!TestNotNull(TEXT("selected dynamic function resolves"), Function)) return false;
	if (!TestTrue(TEXT("selected VM function retains this dynamic plan"), Function->GetUserData() == ReceiverPlan)) return false;
	UE_LOG(LogAutoBindDynamicNative, Display, TEXT("CollectedReceiver dynamic plan=%s declaration=%s receiver=%s"),
		*ReceiverPlan->Entry.BindingId, *ReceiverPlan->Declaration, *ReceiverPlan->ReceiverClass->GetName());
	auto* Context = Engine->CreateContext();
	if (!TestNotNull(TEXT("script context exists"), Context)) return false;
	ON_SCOPE_EXIT { Context->Release(); };
	if (!TestEqual(TEXT("dynamic method prepares"), Context->Prepare(Function), 0)) return false;
	UObject* Receiver = NewObject<UObject>(GetTransientPackage(), ReceiverPlan->ReceiverClass.Get());
	TWeakObjectPtr<UObject> WeakReceiver(Receiver);
	CollectGarbage(RF_NoFlags, true);
	if (!TestFalse(TEXT("unowned receiver was collected"), WeakReceiver.IsValid())) return false;
	if (!TestFalse(TEXT("collected receiver no longer occupies its object array slot"), GUObjectArray.IsValid(Receiver))) return false;
	if (!TestEqual(TEXT("collected receiver is passed to the dynamic method"), Context->SetObject(Receiver), 0)) return false;
	if (!TestEqual(TEXT("native argument prepares"), Context->SetArgDWord(0, 0), 0)) return false;
	TestEqual(TEXT("collected receiver raises a script exception and returns to the Editor"), Context->Execute(), asEXECUTION_EXCEPTION);
	TestEqual(TEXT("normal invalid receiver exception is preserved"), FString(ANSI_TO_TCHAR(Context->GetExceptionString())),
		FString(TEXT("Editor native binding requires a live compatible receiver")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindDynamicRegistrationHealthTest,
	"AngelscriptAutoBind.Generator.DynamicNative.RegistrationHealth", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindDynamicRegistrationHealthTest::RunTest(const FString& Parameters)
{
	const auto Session = TestSession.Pin();
	if (!TestTrue(TEXT("Editor producer shares Core lifetime"), Session.IsValid())) return false;
	TestFalse(TEXT("no terminal registration failure"), Session->bFailed);
	TestTrue(TEXT("Editor binding leases follow the active registered callback epoch"),
		FAutoBindOverrideRegistry::Get().IsActiveEpoch(Session->RegisteredEpoch));
	int32 Registered = 0;
	auto* Engine = FAngelscriptManager::Get().GetScriptEngine();
	for (const auto& Plan : Session->Plans)
	{
		if (Plan->FunctionId < 0) continue;
		auto* Function = Engine->GetFunctionById(Plan->FunctionId);
		TestTrue(TEXT("actual registered function ID resolves"), Function != nullptr);
		if (Function) TestTrue(TEXT("actual userdata retains the exact call plan"), Function->GetUserData() == Plan.Get());
		++Registered;
	}
	if (FModuleManager::Get().IsModuleLoaded(TEXT("AngelscriptProjectBindings")))
	{
		TestEqual(TEXT("static project module takes all dynamic claims"), Registered, 0);
		FString ModulePath = FPaths::ConvertRelativePathToFull(
			FModuleManager::Get().GetModuleFilename(TEXT("AngelscriptProjectBindings")));
		FPaths::MakePlatformFilename(ModulePath);
		const HMODULE OriginalHandle = GetModuleHandleW(*ModulePath);
		if (!TestNotNull(TEXT("static project DLL is resident before verification"), OriginalHandle)) return false;
		for (int32 Round = 0; Round != 2; ++Round)
		{
			// Separate sessions exercise verification twice instead of the epoch fast path.
			FSession Verification;
			if (!TestTrue(TEXT("static verification succeeds repeatedly"), Verification.Execute(Session->RegisteredEpoch))) return false;
			TestTrue(TEXT("verified static bindings renew their lease after script reload"),
				Verification.Execute(Session->RegisteredEpoch + 1));
			TestFalse(TEXT("an older callback cannot restore a prior binding lease"),
				Verification.Execute(Session->RegisteredEpoch));
			TestTrue(TEXT("module manager retains the static module"),
				FModuleManager::Get().IsModuleLoaded(TEXT("AngelscriptProjectBindings")));
			if (!TestTrue(TEXT("verification preserves the original resident DLL handle"),
				GetModuleHandleW(*ModulePath) == OriginalHandle)) return false;
			TestNotNull(TEXT("static digest export remains resident"),
				reinterpret_cast<void*>(GetProcAddress(OriginalHandle, "AutoBindProjectInputSha256")));
		}
		TArray<FModuleStatus> Statuses;
		FModuleManager::Get().QueryModules(Statuses);
		TestTrue(TEXT("module enumeration still sees the static module after both verifications"),
			Statuses.ContainsByPredicate([](const FModuleStatus& Status)
			{
				return Status.Name == TEXT("AngelscriptProjectBindings") && Status.bIsLoaded;
			}));
	}
	else
		TestTrue(TEXT("selected data-driven producer registered real native functions"), Registered > 0);
	return true;
}
#endif
}

TArray<FString> CoverageSummary()
{
	if (!FAutoBindRegistry::Get().IsEnabled() || !Enabled.GetValueOnGameThread())
		return {TEXT("AutoBind Editor dynamic bindings are disabled.")};
	TArray<FString> Lines;
	const auto Session = ActiveSession.Pin();
	if (!Session.IsValid() || Session->SourceDigest.IsEmpty())
		return {TEXT("No matching Editor binding inputs. Install a matching binding package or generate project bindings.")};
	if (FModuleManager::Get().IsModuleLoaded(TEXT("AngelscriptProjectBindings")))
		return {TEXT("Static project bindings loaded; dynamic bindings are inactive.")};
	if (Session->bFailed)
		Lines.Add(TEXT("Editor binding inputs rejected. Check the AutoBind log; regenerate or install matching inputs."));
	TArray<FString> Modules;
	Session->Stats.GetKeys(Modules);
	Modules.Sort();
	for (const FString& Module : Modules)
	{
		const FModuleStats& Stat = Session->Stats.FindChecked(Module);
		Lines.Add(FString::Printf(TEXT("%s: %d dynamic, %d rejected, %d suppressed (%d signature candidates)"),
			*Module, Stat.Registered, Stat.Rejected, Stat.Suppressed, Stat.Eligible));
		TArray<FString> Reasons;
		Stat.Reasons.GetKeys(Reasons);
		Reasons.Sort();
		for (const FString& Reason : Reasons)
			Lines.Add(FString::Printf(TEXT("%s: %d - %s"), *Module, Stat.Reasons.FindChecked(Reason), *Reason));
	}
	Lines.Add(TEXT("Rejected declarations are unavailable through this dynamic backend. Game requires compiled static bindings."));
	return Lines;
}

void Install()
{
	// Core's existing execution callback owns the session for the VM lifetime.
	auto Session = MakeShared<FSession>();
	ActiveSession = Session;
#if WITH_DEV_AUTOMATION_TESTS
	TestSession = Session;
#endif
	Session->ModulesChanged = FModuleManager::Get().OnModulesChanged().AddLambda(
		[Weak = TWeakPtr<FSession>(Session)](FName Module, EModuleChangeReason Reason)
		{
			if (Reason != EModuleChangeReason::ModuleUnloaded) return;
			if (const auto Pinned = Weak.Pin())
				for (const auto& Plan : Pinned->Plans) if (Plan->Entry.Module == Module) Plan->bRetired = true;
		});
	if (!InstallEditorGeneratedBackend([Session](uint64 Epoch) { return Session->Execute(Epoch); }))
		UE_LOG(LogAutoBindDynamicNative, Error, TEXT("DynamicNative producer must install before epoch execution"));
}
#else
void Install() {}
TArray<FString> CoverageSummary() { return {TEXT("Dynamic native bindings are unavailable on this Editor platform.")}; }
#endif
}

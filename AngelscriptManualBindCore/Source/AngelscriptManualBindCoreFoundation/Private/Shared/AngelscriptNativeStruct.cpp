// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "Shared/Templates/AngelscriptNativeStruct.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "AngelscriptManager.h"
#include "AngelscriptCodeModule.h"
#include "AngelscriptBinds.h"
#include "AngelscriptOptionalProviders.h"
#include "CollisionShape.h"

namespace AngelscriptAutoBind::Foundation
{
	// CollisionShape contains only its shape tag and float payload. It has no
	// object references or persistent serializer; fields arrive in a later phase.
	template<> struct TNativeStructPolicy<FCollisionShape>
	{
		static constexpr bool NoStrongObjectReferences = true;
		static constexpr bool Persistent = false;
	};
	namespace
	{
		TSet<const UStruct*> TransientNativeStructs;
		FDelegateHandle PropertyProviderHandle;
		TMap<const FAngelscriptType*, TUniquePtr<FAngelscriptType>> NativePropertyAdapters;
		struct FCompiledNativePropertyType
		{
			FString Name;
			int32 Size;
			int32 Alignment;
			TFunction<TUniquePtr<FAngelscriptType>()> MakeAdapter;
		};
		TArray<FCompiledNativePropertyType> CompiledNativePropertyTypes;

		template<typename T> struct TNativePropertyAdapter final : TNativeStructType<T, FAngelscriptType>
		{
			explicit TNativePropertyAdapter(FString InName) : Name(MoveTemp(InName)) {}
			FString GetAngelscriptTypeName(const FAngelscriptTypeUsage&) const override { return Name; }
			FString Name;
		};
		template<typename T> void AddCompiledNativePropertyType(const TCHAR* Name)
		{
			static_assert(NativeStructEnabled<T>);
			GetNativeStruct<T>(Name);
			CompiledNativePropertyTypes.Add({Name, sizeof(T), alignof(T), [ScriptName = FString(Name)]() -> TUniquePtr<FAngelscriptType> {
				return MakeUnique<TNativePropertyAdapter<T>>(ScriptName);
			}});
		}

		AS_FORCE_LINK FAngelscriptBinds::FBind Bind_NativePropertyAdapters(
			static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 1000, [] {
				// Binding is serial, before script compilation. The typed registry
				// supplies audited ops; discovery never guesses a native layout.
				asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
				if (!Engine) return;
				for (const auto& Compiled : CompiledNativePropertyTypes)
				{
					const int32 TypeId = Engine->GetTypeIdByDecl(TCHAR_TO_ANSI(*Compiled.Name));
					if (TypeId < 0) continue;
					const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
					const FAngelscriptType* Type = Usage.Type;
					if (!Type || Type->CanCreateProperty(Usage)) continue;
					if (Type->GetAngelscriptTypeName(Usage) != Compiled.Name) continue;
					if (Type->GetValueSize(Usage) != Compiled.Size
						|| Type->GetValueAlignment(Usage) != Compiled.Alignment
						|| !Type->CanConstruct(Usage)
						|| !Type->CanCopy(Usage)
						|| !Type->CanDestruct(Usage)
						|| Type->HasReferences(Usage)) continue;
					NativePropertyAdapters.Add(Type, Compiled.MakeAdapter());
				}
			});

		bool NeedsTransient(const FAngelscriptTypeUsage& Usage)
		{
			if (!Usage.IsValid()) return false;
			if (const UStruct* Struct = Usage.GetUnrealStruct())
				if (TransientNativeStructs.Contains(Struct)) return true;
			for (const auto& SubType : Usage.SubTypes)
				if (NeedsTransient(SubType)) return true;
			return false;
		}

		bool ValidateNativeStructProperties(TConstArrayView<TSharedRef<FAngelscriptModuleDesc>> Modules, FString& Error)
		{
			asIScriptEngine* Engine = FAngelscriptManager::Get().GetScriptEngine();
			// Resolve candidate identities once, without SDK internals or a VM-wide
			// scan for every script module in a full project compile.
			TMap<const void*, asIScriptModule*> Candidates;
			for (asUINT Index = 0; Index < Engine->GetModuleCount(); ++Index)
			{
				auto* Item = Engine->GetModuleByIndex(Index);
				Candidates.Add(Item, Item);
			}
			for (const auto& Module : Modules)
			{
				asIScriptModule* const* Found = Candidates.Find(Module->ScriptModule);
				if (!Found || Module->bCompileError) continue;
				asIScriptModule* Candidate = *Found;
				for (const auto& Class : Module->Classes)
				{
					asITypeInfo* Type = nullptr;
					const FString Namespace = Class->Namespace.IsSet() ? Class->Namespace.GetValue()
						: FString(UTF8_TO_TCHAR(Candidate->GetDefaultNamespace()));
					for (asUINT Index = 0; Index < Candidate->GetObjectTypeCount(); ++Index)
					{
						auto* Item = Candidate->GetObjectTypeByIndex(Index);
						if (Class->ClassName == UTF8_TO_TCHAR(Item->GetName()) && Namespace == UTF8_TO_TCHAR(Item->GetNamespace())) Type = Item;
					}
					if (!Type) continue;
					for (asUINT Index = 0; Index < Type->GetPropertyCount(); ++Index)
					{
						const char* Name = nullptr;
						int TypeId = 0;
						Type->GetProperty(Index, &Name, &TypeId);
						const FString PropertyName(UTF8_TO_TCHAR(Name));
						const auto Property = Class->GetProperty(PropertyName);
						if (!Class->bIsStruct && !Property.IsValid()) continue;
						const auto Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
						if (!NeedsTransient(Usage) || (Property.IsValid() && Property->bTransient)) continue;
						Error = FString::Printf(TEXT("Opaque native property '%s.%s' contains a process-local value without a persistent serializer; declare UPROPERTY(Transient) explicitly."), *Class->ClassName, *PropertyName);
						return false;
					}
				}
			}
			return true;
		}

	}

	bool NativeStructRequiresTransient(const UScriptStruct* Struct)
	{
		return Struct && TransientNativeStructs.Contains(Struct);
	}

	void InitializeNativeStructValidation()
	{
		AddCompiledNativePropertyType<FObjectKey>(TEXT("FObjectKey"));
		AddCompiledNativePropertyType<FDelegateHandle>(TEXT("FDelegateHandle"));
		AddCompiledNativePropertyType<FCollisionShape>(TEXT("FCollisionShape"));
		PropertyProviderHandle = AngelscriptCoreExtensionPoints::RegisterNativeStructPropertyProvider(
			TEXT("AngelscriptManualBindCore"), TEXT("OpaqueNativeStructProperties"),
			[](const FAngelscriptType& Type) -> const FAngelscriptType* {
				const auto* Found = NativePropertyAdapters.Find(&Type);
				return Found ? Found->Get() : nullptr;
			}, &ValidateNativeStructProperties);
		checkf(PropertyProviderHandle.IsValid(), TEXT("Opaque native struct property provider registration failed"));
	}
	void ShutdownNativeStructValidation()
	{
		const auto Removed = AngelscriptCoreExtensionPoints::UnregisterNativeStructPropertyProvider(PropertyProviderHandle);
		checkf(Removed == AngelscriptCoreExtensionPoints::ERemoveResult::Removed,
			TEXT("Opaque native struct property provider is still in use during shutdown"));
		PropertyProviderHandle.Reset();
		NativePropertyAdapters.Reset();
		CompiledNativePropertyTypes.Reset();
	}

	UScriptStruct* FindOrCreateNativeStruct(const TCHAR* Name,
		UScriptStruct::ICppStructOps* (*CreateOps)(), bool Persistent,
		void (*RegisterFields)(UScriptStruct*))
	{
		UPackage* Package = FindPackage(nullptr, TEXT("/Script/AngelscriptManualBindCoreFoundation"));
		const FName StructName(*FString::Printf(TEXT("Native_%s"), Name));
		if (Package)
			if (UScriptStruct* Existing = FindObject<UScriptStruct>(Package, *StructName.ToString()))
				return Existing;
		checkf(IsInGameThread(), TEXT("Register native structs during module startup before threaded script binding"));
		Package = CreatePackage(TEXT("/Script/AngelscriptManualBindCoreFoundation"));
		UScriptStruct::DeferCppStructOps(FTopLevelAssetPath(Package->GetFName(), StructName), CreateOps());
		UScriptStruct* Struct = NewObject<UScriptStruct>(Package, StructName, RF_Public | RF_Standalone | RF_MarkAsNative);
		Struct->StructFlags = EStructFlags(Struct->StructFlags | STRUCT_Native);
		Struct->Bind();
		Struct->StaticLink(true);
		// Native ops establish size/alignment first. Preserve declared C++ offsets
		// while linking the public fields, including gaps and omitted members.
		RegisterFields(Struct);
		Struct->StaticLink(false);
		for (FProperty* Field : TFieldRange<FProperty>(Struct))
		{
			checkf(Field->GetOffset_ForInternal() >= 0 && Field->GetOffset_ForInternal() + Field->GetSize() <= Struct->GetStructureSize(),
				TEXT("Native field '%s' exceeds its C++ layout"), *Field->GetPathName());
			for (FProperty* Other : TFieldRange<FProperty>(Struct))
				if (Field != Other)
					checkf(Field->GetOffset_ForInternal() + Field->GetSize() <= Other->GetOffset_ForInternal()
						|| Other->GetOffset_ForInternal() + Other->GetSize() <= Field->GetOffset_ForInternal(),
						TEXT("Overlapping native fields are unsupported: '%s', '%s'"), *Field->GetPathName(), *Other->GetPathName());
		}
		Struct->AddToRoot();
		if (!Persistent) TransientNativeStructs.Add(Struct);
#if WITH_METADATA
		// The existing plain binding owns the AS name and native lifecycle.
		Struct->SetMetaData(TEXT("NoAutoAngelscriptBind"), TEXT("true"));
		Struct->SetMetaData(TEXT("BlueprintType"), TEXT("true"));
		Struct->SetMetaData(TEXT("DisplayName"), Name);
		Struct->SetMetaData(TEXT("ToolTip"), Persistent
			? TEXT("Opaque native value. Members are accessed through its bound API.")
			: TEXT("Opaque process-local native value. Transient: resets when loaded from disk."));
#endif
		return Struct;
	}

	FStructProperty* CreateNativeStructProperty(const FAngelscriptType::FPropertyParams& Params,
		UScriptStruct* Struct, bool Persistent)
	{
		if (!Persistent && Params.Struct && !Params.bTransient)
			UE_LOG(Angelscript, Error, TEXT("Opaque native property '%s.%s' requires explicit Transient; property creation cannot make it persistent."),
				*Params.Struct->GetPathName(), *Params.PropertyName.ToString());
		auto* Property = FAngelscriptType::CreateStructPropertyStorage(Params);
		Property->Struct = Struct;
		if (!Persistent && Params.bTransient)
		{
			Property->SetPropertyFlags(CPF_Transient);
			// A container of process-local handles is transient as a whole.
			for (FField* Owner = Params.Outer.ToField(); Owner; Owner = Owner->GetOwnerVariant().ToField())
				if (auto* OwnerProperty = CastField<FProperty>(Owner)) OwnerProperty->SetPropertyFlags(CPF_Transient);
		}
		return Property;
	}
}

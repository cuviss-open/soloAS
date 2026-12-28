// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindMcpProvider.h"
#include "AngelscriptAutoBindApiTierPolicy.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"

#include "AngelscriptAutoBindRuntime.h"
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
#include "AngelscriptBindDatabase.h"
#include "AngelscriptInclude.h"
#include "AngelscriptManager.h"
#include "AngelscriptType.h"
#include "ClassGenerator/ASClass.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformAtomics.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Misc/ScopeLock.h"
#include "UObject/Package.h"
#include "UObject/Class.h"
#include "UObject/WeakObjectPtr.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <initializer_list>

namespace AngelscriptAutoBind::Mcp
{
	namespace
	{
		constexpr TCHAR StableIdVersion[] = TEXT("as-api-v2");
		constexpr TCHAR SnapshotIdVersion[] = TEXT("as-api-snapshot-v4");

		FString FromAnsi(const char* Value)
		{
			return Value != nullptr ? FString(UTF8_TO_TCHAR(Value)) : FString();
		}

		template<typename TObject, typename TResolve>
		TObject* ResolveNativeIdentity(const FString& Key, TResolve&& ResolveCurrent)
		{
			static TMap<FString, FString> Paths;
			static TMap<FString, TWeakObjectPtr<TObject>> WeakObjects;
			if (const FString* Path = Paths.Find(Key))
			{
				TWeakObjectPtr<TObject>& WeakObject = WeakObjects.FindOrAdd(Key);
				if (TObject* Current = WeakObject.Get())
				{
					return Current;
				}
				TObject* Current = FindObject<TObject>(nullptr, **Path);
				if (!IsValid(Current))
				{
					WeakObject.Reset();
					return nullptr;
				}
				WeakObject = Current;
				return Current;
			}

			TObject* Current = ResolveCurrent();
			if (!IsValid(Current))
			{
				return nullptr;
			}
			Paths.Add(Key, Current->GetPathName());
			WeakObjects.Add(Key, Current);
			return Current;
		}

		FString MakeField(const TCHAR* Name, const FString& Value)
		{
			return FString::Printf(TEXT("%s=%d:%s"), Name, Value.Len(), *Value);
		}

		FString MakeDigest(const FString& Canonical)
		{
			FTCHARToUTF8 Utf8(*Canonical);
			uint8 Digest[FSHA1::DigestSize];
			FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Digest);
			return FString::Printf(TEXT("%s:sha1=%s"), StableIdVersion,
				*BytesToHex(Digest, FSHA1::DigestSize).ToLower());
		}

		FString MakeSnapshotDigest(const FString& Canonical)
		{
			FTCHARToUTF8 Utf8(*Canonical);
			uint8 Digest[FSHA1::DigestSize];
			FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Digest);
			return FString::Printf(TEXT("%s:sha1=%s"), SnapshotIdVersion,
				*BytesToHex(Digest, FSHA1::DigestSize).ToLower());
		}

		FString MakePropertyMetadataCanonical(const TOptional<FApiPropertyMetadata>& Metadata)
		{
			if (!Metadata.IsSet())
			{
				return MakeField(TEXT("property_metadata"), TEXT("absent"));
			}

			const FApiPropertyMetadata& Value = Metadata.GetValue();
			return MakeField(TEXT("property_metadata"), TEXT("present")) + TEXT("|")
				+ MakeField(TEXT("property_visibility"), GetApiPropertyVisibilityName(Value.Visibility)) + TEXT("|")
				+ MakeField(TEXT("property_inherited"), Value.bInherited ? TEXT("true") : TEXT("false")) + TEXT("|")
				+ MakeField(TEXT("property_reference"), Value.bReference ? TEXT("true") : TEXT("false")) + TEXT("|")
				+ MakeField(TEXT("property_access_mask"), FString::Printf(TEXT("%u"), Value.AccessMask)) + TEXT("|")
				+ MakeField(TEXT("property_readable"), Value.bReadable ? TEXT("true") : TEXT("false")) + TEXT("|")
				+ MakeField(TEXT("property_blueprint_writable"), GetApiBlueprintWritabilityName(Value.BlueprintWritability)) + TEXT("|")
				+ MakeField(TEXT("property_writable"), GetApiPropertyWritabilityName(Value.Writability));
		}

		FString MakeCallableTypeCanonical(const FApiCallableType& Type)
		{
			return MakeField(TEXT("declaration"), Type.Declaration) + TEXT("|")
				+ MakeField(TEXT("type_id"), FString::Printf(TEXT("%d"), Type.TypeId)) + TEXT("|")
				+ MakeField(TEXT("flags"), FString::Printf(TEXT("%u"), Type.Flags)) + TEXT("|")
				+ MakeField(TEXT("knownness"), GetApiCallableTypeKnownnessName(Type.Knownness)) + TEXT("|")
				+ MakeField(TEXT("reason"), GetApiCallableTypeReasonName(Type.Reason));
		}

		FString MakeCallableMetadataCanonical(const TOptional<FApiCallableMetadata>& Metadata)
		{
			if (!Metadata.IsSet())
			{
				return MakeField(TEXT("callable_metadata"), TEXT("absent"));
			}

			const FApiCallableMetadata& Value = Metadata.GetValue();
			FString Canonical = MakeField(TEXT("callable_metadata"), TEXT("present")) + TEXT("|")
				+ MakeField(TEXT("return_type"), MakeCallableTypeCanonical(Value.ReturnType)) + TEXT("|")
				+ MakeField(TEXT("parameter_count"), FString::Printf(TEXT("%d"), Value.Parameters.Num()));
			for (const FApiCallableType& Parameter : Value.Parameters)
			{
				Canonical += TEXT("|") + MakeField(TEXT("parameter"), MakeCallableTypeCanonical(Parameter));
			}
			Canonical += TEXT("|") + MakeField(TEXT("read_only"), Value.bReadOnly ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("final"), Value.bFinal ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("override"), Value.bOverride ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("shared"), Value.bShared ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("property"), Value.bProperty ? TEXT("true") : TEXT("false"));
			return Canonical;
		}

		FString MakeDocumentationMetadataCanonical(const FApiDocumentationMetadata& Metadata)
		{
			return MakeField(TEXT("documentation_source"), GetApiDocumentationSourceName(Metadata.Source)) + TEXT("|")
				+ MakeField(TEXT("documentation_knownness"), GetApiDocumentationKnownnessName(Metadata.Knownness));
		}

		FString MakeSymbolValueCanonical(const FApiSymbol& Symbol)
		{
			FString Canonical = MakeField(TEXT("id"), Symbol.Id) + TEXT("|")
				+ MakeField(TEXT("origin"), GetApiOriginName(Symbol.Origin)) + TEXT("|")
				+ MakeField(TEXT("kind"), GetApiSymbolKindName(Symbol.Kind)) + TEXT("|")
				+ MakeField(TEXT("module"), Symbol.Module) + TEXT("|")
				+ MakeField(TEXT("owner"), Symbol.Owner) + TEXT("|")
				+ MakeField(TEXT("namespace"), Symbol.Namespace) + TEXT("|")
				+ MakeField(TEXT("name"), Symbol.Name) + TEXT("|")
				+ MakeField(TEXT("declaration"), Symbol.Declaration) + TEXT("|")
				+ MakeField(TEXT("documentation"), Symbol.Documentation) + TEXT("|")
				+ MakeDocumentationMetadataCanonical(Symbol.DocumentationMetadata) + TEXT("|")
				+ MakeField(TEXT("availability"), Symbol.bAvailable ? TEXT("true") : TEXT("false"));
			if (Symbol.Tier != EApiTier::Core || !Symbol.Tags.IsEmpty() || !Symbol.SourceModule.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("tier"), GetApiTierName(Symbol.Tier))
					+ TEXT("|") + MakeField(TEXT("source_module"), Symbol.SourceModule)
					+ TEXT("|") + MakeField(TEXT("tag_count"), FString::FromInt(Symbol.Tags.Num()));
				for (int32 Index = 0; Index < Symbol.Tags.Num(); ++Index)
				{
					Canonical += TEXT("|") + MakeField(TEXT("tag_index"), FString::FromInt(Index))
						+ TEXT("|") + MakeField(TEXT("tag"), Symbol.Tags[Index]);
				}
			}
			if (!Symbol.CppFunctionId.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("cppFunctionId"), Symbol.CppFunctionId)
					+ TEXT("|") + MakeField(TEXT("cppRegistration"), Symbol.CppRegistration);
			}
			if (!Symbol.NativeReflectionPath.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("nativeReflectionPath"), Symbol.NativeReflectionPath)
					+ TEXT("|") + MakeField(TEXT("declaringModule"), Symbol.DeclaringModule)
					+ TEXT("|") + MakeField(TEXT("registrationSource"), Symbol.RegistrationSource)
					+ TEXT("|") + MakeField(TEXT("registered"), Symbol.Registered.Get(false) ? TEXT("true") : TEXT("false"));
			}
			if (Symbol.ScriptTemplateArity.IsSet())
			{
				Canonical += TEXT("|") + MakeField(TEXT("scriptTemplateArity"), FString::FromInt(Symbol.ScriptTemplateArity.GetValue()));
			}
			if (!Symbol.NativeReflectionKind.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("nativeReflectionKind"), Symbol.NativeReflectionKind);
			}
			if (Symbol.Kind == EApiSymbolKind::Property)
			{
				Canonical += TEXT("|") + MakePropertyMetadataCanonical(Symbol.PropertyMetadata);
			}
			else if (IsApiCallableKind(Symbol.Kind))
			{
				Canonical += TEXT("|") + MakeCallableMetadataCanonical(Symbol.CallableMetadata);
			}
			return Canonical;
		}

		bool ArePropertyMetadataEqual(const TOptional<FApiPropertyMetadata>& Left,
			const TOptional<FApiPropertyMetadata>& Right)
		{
			if (Left.IsSet() != Right.IsSet())
			{
				return false;
			}
			return !Left.IsSet() || MakePropertyMetadataCanonical(Left) == MakePropertyMetadataCanonical(Right);
		}

		bool IsUnknownSentinel(const FString& Value)
		{
			const FString Trimmed = Value.TrimStartAndEnd();
			return Trimmed == TEXT("?") || Trimmed == TEXT("<unknown>");
		}

		bool IsValidCallableDeclaration(const FString& Declaration)
		{
			const FString Trimmed = Declaration.TrimStartAndEnd();
			return !Trimmed.IsEmpty() && !IsUnknownSentinel(Trimmed);
		}

		bool IsKnownCallableType(const FApiCallableType& Type)
		{
			return Type.Knownness == EApiCallableTypeKnownness::Known
				&& Type.Reason == EApiCallableTypeReason::None
				&& Type.TypeId >= 0
				&& IsValidCallableDeclaration(Type.Declaration);
		}

		bool IsClassifiedGenericCallableType(const FApiCallableType& Type)
		{
			return Type.Knownness == EApiCallableTypeKnownness::Unknown
				&& Type.Reason == EApiCallableTypeReason::GenericReferenceAbiUnproven
				&& Type.TypeId == INDEX_NONE
				&& Type.Declaration == TEXT("?");
		}

		bool IsClassifiedCallableType(const FApiCallableType& Type)
		{
			return IsKnownCallableType(Type) || IsClassifiedGenericCallableType(Type);
		}

		bool IsCompleteCallableType(const FApiCallableType& Type)
		{
			return IsKnownCallableType(Type);
		}

		bool IsClassifiedCallableMetadata(const FApiCallableMetadata& Metadata)
		{
			if (!IsCompleteCallableType(Metadata.ReturnType))
			{
				return false;
			}
			for (const FApiCallableType& Parameter : Metadata.Parameters)
			{
				if (!IsClassifiedCallableType(Parameter))
				{
					return false;
				}
			}
			return true;
		}

		bool IsCompleteCallableMetadata(const FApiCallableMetadata& Metadata)
		{
			if (!IsCompleteCallableType(Metadata.ReturnType))
			{
				return false;
			}
			for (const FApiCallableType& Parameter : Metadata.Parameters)
			{
				if (!IsCompleteCallableType(Parameter))
				{
					return false;
				}
			}
			return true;
		}

		bool IsValidSymbolText(const FString& Value)
		{
			return !IsUnknownSentinel(Value);
		}

		bool IsValidSymbolDeclaration(const FApiSymbol& Symbol)
		{
			return IsValidCallableDeclaration(Symbol.Declaration)
				&& IsValidSymbolText(Symbol.Module)
				&& IsValidSymbolText(Symbol.Owner)
				&& IsValidSymbolText(Symbol.Namespace)
				&& IsValidSymbolText(Symbol.Name);
		}

		bool IsValidDocumentationMetadata(const FApiSymbol& Symbol)
		{
			switch (Symbol.DocumentationMetadata.Source)
			{
			case EApiDocumentationSource::RuntimeDocumentationRegistry:
				switch (Symbol.DocumentationMetadata.Knownness)
				{
				case EApiDocumentationKnownness::Present:
					return !Symbol.Documentation.IsEmpty();
				case EApiDocumentationKnownness::ExplicitlyEmpty:
					return Symbol.Documentation.IsEmpty();
				default:
					return false;
				}
			case EApiDocumentationSource::PublicSdkUnavailable:
				return Symbol.DocumentationMetadata.Knownness == EApiDocumentationKnownness::Unavailable
					&& Symbol.Documentation.IsEmpty();
			default:
				return false;
			}
		}

		bool IsValidBlueprintWritability(EApiBlueprintWritability Writability)
		{
			switch (Writability)
			{
			case EApiBlueprintWritability::Unavailable:
			case EApiBlueprintWritability::NotWritable:
			case EApiBlueprintWritability::Writable:
				return true;
			default:
				return false;
			}
		}

		bool HasValidSymbolMetadata(const FApiSymbol& Symbol)
		{
			if (!IsValidSymbolDeclaration(Symbol) || !IsValidDocumentationMetadata(Symbol))
			{
				return false;
			}
			if (Symbol.Tier != EApiTier::Core && Symbol.Tier != EApiTier::Extended && Symbol.Tier != EApiTier::Internal)
			{
				return false;
			}
			TSet<FString> SeenTags;
			for (const FString& Tag : Symbol.Tags)
			{
				if (Tag.IsEmpty() || SeenTags.Contains(Tag))
				{
					return false;
				}
				SeenTags.Add(Tag);
			}
			if (IsApiCallableKind(Symbol.Kind))
			{
				return Symbol.CallableMetadata.IsSet()
					&& IsClassifiedCallableMetadata(Symbol.CallableMetadata.GetValue())
					&& (!Symbol.Declaration.EndsWith(TEXT(" mixin"))
						|| Symbol.CallableMetadata->Parameters.Num() > 0);
			}
			if (Symbol.Kind == EApiSymbolKind::Property && Symbol.PropertyMetadata.IsSet()
				&& !IsValidBlueprintWritability(Symbol.PropertyMetadata->BlueprintWritability))
			{
				return false;
			}
			return !Symbol.CallableMetadata.IsSet();
		}

		bool HasClassifiedSnapshotMetadata(const FApiCatalogSnapshot& Snapshot)
		{
			for (const FApiSymbol& Symbol : Snapshot.Symbols)
			{
				if (!HasValidSymbolMetadata(Symbol))
				{
					return false;
				}
			}
			return true;
		}

		bool HasValidSymbolIds(const FApiCatalogSnapshot& Snapshot)
		{
			TArray<FString> Ids;
			Ids.Reserve(Snapshot.Symbols.Num());
			for (const FApiSymbol& Symbol : Snapshot.Symbols)
			{
				if (Symbol.Id.IsEmpty())
				{
					return false;
				}
				Ids.Add(Symbol.Id);
			}
			Ids.Sort();
			for (int32 Index = 1; Index < Ids.Num(); ++Index)
			{
				if (Ids[Index - 1] == Ids[Index])
				{
					return false;
				}
			}
			return true;
		}

		bool HasValidCatalogCounts(const FApiCatalogSnapshot& Snapshot)
		{
			const FApiCatalogCounts& Counts = Snapshot.Counts;
			if (Counts.CppObserved < 0 || Counts.AsObserved < 0 || Counts.DuplicateObservations < 0
				|| Counts.CanonicalSymbols != Snapshot.Symbols.Num()
				|| Counts.IndexedSymbols != Snapshot.Symbols.Num())
			{
				return false;
			}
			const int64 ObservedTotal = static_cast<int64>(Counts.CppObserved) + Counts.AsObserved;
			const int64 CanonicalTotal = static_cast<int64>(Counts.CanonicalSymbols)
				+ Counts.DuplicateObservations;
			return ObservedTotal <= MAX_int32
				&& CanonicalTotal <= MAX_int32
				&& ObservedTotal == CanonicalTotal;
		}

		bool AreCatalogBoundariesEqual(
			const TArray<FApiCatalogBoundary>& Left,
			const TArray<FApiCatalogBoundary>& Right)
		{
			if (Left.Num() != Right.Num())
			{
				return false;
			}
			TArray<FString> LeftValues;
			TArray<FString> RightValues;
			LeftValues.Reserve(Left.Num());
			RightValues.Reserve(Right.Num());
			for (const FApiCatalogBoundary& Boundary : Left)
			{
				LeftValues.Add(MakeField(TEXT("code"), Boundary.Code) + TEXT("|")
					+ MakeField(TEXT("detail"), Boundary.Detail));
			}
			for (const FApiCatalogBoundary& Boundary : Right)
			{
				RightValues.Add(MakeField(TEXT("code"), Boundary.Code) + TEXT("|")
					+ MakeField(TEXT("detail"), Boundary.Detail));
			}
			LeftValues.Sort();
			RightValues.Sort();
			return LeftValues == RightValues;
		}

		bool IsReadySuccessfulSnapshot(const FApiCatalogSnapshot& Snapshot)
		{
			return Snapshot.bReady && Snapshot.SuccessGeneration != 0 && !Snapshot.SnapshotId.IsEmpty();
		}

		void RetainSuccessfulHistory(
			TArray<FApiCatalogSnapshot>& History,
			const FApiCatalogSnapshot& OutgoingCurrent,
			const FApiCatalogSnapshot& NewCurrent)
		{
			if (IsReadySuccessfulSnapshot(OutgoingCurrent)
				&& OutgoingCurrent.SnapshotId != NewCurrent.SnapshotId)
			{
				FApiCatalogSnapshot Historical = OutgoingCurrent;
				Historical.bStaleAfterFailedReload = false;
				Historical.Diagnostic = TEXT("Catalog was collected from final public AngelScript SDK registries");
				History.Insert(MoveTemp(Historical), 0);
			}

			TArray<FApiCatalogSnapshot> Deduplicated;
			TSet<FString> SeenIds;
			Deduplicated.Reserve(FMath::Min(History.Num(), MaxApiCatalogHistoryEntries));
			for (const FApiCatalogSnapshot& Snapshot : History)
			{
				if (!IsReadySuccessfulSnapshot(Snapshot)
					|| Snapshot.SnapshotId == NewCurrent.SnapshotId
					|| SeenIds.Contains(Snapshot.SnapshotId))
				{
					continue;
				}
				SeenIds.Add(Snapshot.SnapshotId);
				Deduplicated.Add(Snapshot);
				if (Deduplicated.Num() == MaxApiCatalogHistoryEntries)
				{
					break;
				}
			}
			History = MoveTemp(Deduplicated);
		}

		constexpr int32 MaxPersistedDiagnosticLength = 256;
		constexpr int32 PersistedCatalogVersion = 4;
		constexpr TCHAR PersistedEnvelopeDigestVersion[] = TEXT("as-api-envelope-v4");
		static volatile int32 PersistenceTemporaryFileCounter = 0;

		FString BoundPersistenceDiagnostic(const FString& Diagnostic)
		{
			const FString Bounded = Diagnostic.Left(MaxPersistedDiagnosticLength);
			return Bounded.IsEmpty() ? TEXT("MCP catalog persistence failed") : Bounded;
		}

		bool HasJsonFields(
			const TSharedPtr<FJsonObject>& Object,
			std::initializer_list<const TCHAR*> Fields)
		{
			if (!Object.IsValid())
			{
				return false;
			}
			for (const TCHAR* Field : Fields)
			{
				if (!Object->Values.Contains(Field))
				{
					return false;
				}
			}
			return true;
		}

		bool TryGetJsonObject(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			TSharedPtr<FJsonObject>& OutObject)
		{
			OutObject.Reset();
			if (!Parent.IsValid())
			{
				return false;
			}
			const TSharedPtr<FJsonValue>* Value = Parent->Values.Find(FieldName);
			if (Value == nullptr || !Value->IsValid() || (*Value)->Type != EJson::Object)
			{
				return false;
			}
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!(*Value)->TryGetObject(Object) || Object == nullptr || !Object->IsValid())
			{
				return false;
			}
			OutObject = *Object;
			return true;
		}

		bool TryGetJsonArray(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			const TArray<TSharedPtr<FJsonValue>>*& OutArray)
		{
			OutArray = nullptr;
			return Parent.IsValid() && Parent->TryGetArrayField(FieldName, OutArray) && OutArray != nullptr;
		}

		bool TryGetJsonString(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			FString& OutString)
		{
			OutString.Reset();
			return Parent.IsValid() && Parent->TryGetStringField(FieldName, OutString);
		}

		bool TryGetJsonBool(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			bool& OutBool)
		{
			OutBool = false;
			return Parent.IsValid() && Parent->TryGetBoolField(FieldName, OutBool);
		}

		bool TryGetJsonNumber(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			double& OutNumber)
		{
			OutNumber = 0.0;
			return Parent.IsValid() && Parent->TryGetNumberField(FieldName, OutNumber)
				&& FMath::IsFinite(OutNumber);
		}

		bool TryGetJsonUInt64(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			uint64& OutValue)
		{
			double Number = 0.0;
			if (!TryGetJsonNumber(Parent, FieldName, Number)
				|| Number < 0.0
				|| Number > 9007199254740992.0
				|| FMath::FloorToDouble(Number) != Number)
			{
				return false;
			}
			OutValue = static_cast<uint64>(Number);
			return true;
		}

		bool TryGetJsonUInt32(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			uint32& OutValue)
		{
			uint64 Value = 0;
			if (!TryGetJsonUInt64(Parent, FieldName, Value) || Value > MAX_uint32)
			{
				return false;
			}
			OutValue = static_cast<uint32>(Value);
			return true;
		}

		bool TryGetJsonInt32(
			const TSharedPtr<FJsonObject>& Parent,
			const TCHAR* FieldName,
			int32& OutValue)
		{
			double Number = 0.0;
			if (!TryGetJsonNumber(Parent, FieldName, Number)
				|| Number < static_cast<double>(MIN_int32)
				|| Number > static_cast<double>(MAX_int32)
				|| FMath::FloorToDouble(Number) != Number)
			{
				return false;
			}
			OutValue = static_cast<int32>(Number);
			return true;
		}

		bool ParsePersistedOrigin(const FString& Value, EApiOrigin& OutOrigin)
		{
			if (Value == TEXT("cpp"))
			{
				OutOrigin = EApiOrigin::Cpp;
				return true;
			}
			if (Value == TEXT("as"))
			{
				OutOrigin = EApiOrigin::As;
				return true;
			}
			return false;
		}

		bool ParsePersistedKind(const FString& Value, EApiSymbolKind& OutKind)
		{
			for (uint8 Index = 0; Index <= static_cast<uint8>(EApiSymbolKind::ImportedFunction); ++Index)
			{
				const EApiSymbolKind Candidate = static_cast<EApiSymbolKind>(Index);
				if (GetApiSymbolKindName(Candidate) == Value)
				{
					OutKind = Candidate;
					return true;
				}
			}
			return false;
		}

		bool ParsePersistedTier(const FString& Value, EApiTier& OutTier)
		{
			if (Value == TEXT("core"))
			{
				OutTier = EApiTier::Core;
				return true;
			}
			if (Value == TEXT("extended"))
			{
				OutTier = EApiTier::Extended;
				return true;
			}
			if (Value == TEXT("internal"))
			{
				OutTier = EApiTier::Internal;
				return true;
			}
			return false;
		}

		bool ParsePersistedPropertyVisibility(
			const FString& Value,
			EApiPropertyVisibility& OutVisibility)
		{
			if (Value == TEXT("public"))
			{
				OutVisibility = EApiPropertyVisibility::Public;
				return true;
			}
			if (Value == TEXT("protected"))
			{
				OutVisibility = EApiPropertyVisibility::Protected;
				return true;
			}
			if (Value == TEXT("private"))
			{
				OutVisibility = EApiPropertyVisibility::Private;
				return true;
			}
			return false;
		}

		bool ParsePersistedCallableKnownness(
			const FString& Value,
			EApiCallableTypeKnownness& OutKnownness)
		{
			if (Value == TEXT("known"))
			{
				OutKnownness = EApiCallableTypeKnownness::Known;
				return true;
			}
			if (Value == TEXT("unknown"))
			{
				OutKnownness = EApiCallableTypeKnownness::Unknown;
				return true;
			}
			return false;
		}

		bool ParsePersistedCallableReason(
			const FString& Value,
			EApiCallableTypeReason& OutReason)
		{
			if (Value == TEXT("none"))
			{
				OutReason = EApiCallableTypeReason::None;
				return true;
			}
			if (Value == TEXT("generic-reference-abi-unproven"))
			{
				OutReason = EApiCallableTypeReason::GenericReferenceAbiUnproven;
				return true;
			}
			return false;
		}

		bool ParsePersistedDocumentationSource(
			const FString& Value,
			EApiDocumentationSource& OutSource)
		{
			if (Value == TEXT("runtime_documentation_registry"))
			{
				OutSource = EApiDocumentationSource::RuntimeDocumentationRegistry;
				return true;
			}
			if (Value == TEXT("public_sdk_unavailable"))
			{
				OutSource = EApiDocumentationSource::PublicSdkUnavailable;
				return true;
			}
			return false;
		}

		bool ParsePersistedDocumentationKnownness(
			const FString& Value,
			EApiDocumentationKnownness& OutKnownness)
		{
			if (Value == TEXT("present"))
			{
				OutKnownness = EApiDocumentationKnownness::Present;
				return true;
			}
			if (Value == TEXT("explicitly_empty"))
			{
				OutKnownness = EApiDocumentationKnownness::ExplicitlyEmpty;
				return true;
			}
			if (Value == TEXT("unavailable"))
			{
				OutKnownness = EApiDocumentationKnownness::Unavailable;
				return true;
			}
			return false;
		}

		bool ParsePersistedBlueprintWritability(
			const FString& Value,
			EApiBlueprintWritability& OutWritability)
		{
			if (Value == TEXT("unavailable"))
			{
				OutWritability = EApiBlueprintWritability::Unavailable;
				return true;
			}
			if (Value == TEXT("false"))
			{
				OutWritability = EApiBlueprintWritability::NotWritable;
				return true;
			}
			if (Value == TEXT("true"))
			{
				OutWritability = EApiBlueprintWritability::Writable;
				return true;
			}
			return false;
		}

		TSharedRef<FJsonObject> MakePersistedCallableTypeObject(const FApiCallableType& Type)
		{
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(TEXT("declaration"), Type.Declaration);
			Object->SetNumberField(TEXT("type_id"), static_cast<double>(Type.TypeId));
			Object->SetNumberField(TEXT("flags"), static_cast<double>(Type.Flags));
			Object->SetStringField(TEXT("knownness"), GetApiCallableTypeKnownnessName(Type.Knownness));
			Object->SetStringField(TEXT("reason"), GetApiCallableTypeReasonName(Type.Reason));
			return Object;
		}

		TSharedRef<FJsonObject> MakePersistedSymbolObject(const FApiSymbol& Symbol)
		{
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(TEXT("id"), Symbol.Id);
			Object->SetStringField(TEXT("origin"), GetApiOriginName(Symbol.Origin));
			Object->SetStringField(TEXT("kind"), GetApiSymbolKindName(Symbol.Kind));
			Object->SetStringField(TEXT("module"), Symbol.Module);
			Object->SetStringField(TEXT("owner"), Symbol.Owner);
			Object->SetStringField(TEXT("namespace"), Symbol.Namespace);
			Object->SetStringField(TEXT("name"), Symbol.Name);
			Object->SetStringField(TEXT("declaration"), Symbol.Declaration);
			Object->SetStringField(TEXT("documentation"), Symbol.Documentation);
			if (!Symbol.CppFunctionId.IsEmpty())
			{
				Object->SetStringField(TEXT("cppFunctionId"), Symbol.CppFunctionId);
				Object->SetStringField(TEXT("cppRegistration"), Symbol.CppRegistration);
			}
			if (Symbol.ScriptTemplateArity.IsSet())
				Object->SetNumberField(TEXT("scriptTemplateArity"), Symbol.ScriptTemplateArity.GetValue());
			if (!Symbol.NativeReflectionPath.IsEmpty())
			{
				Object->SetStringField(TEXT("nativeReflectionPath"), Symbol.NativeReflectionPath);
				if (!Symbol.NativeReflectionKind.IsEmpty())
					Object->SetStringField(TEXT("nativeReflectionKind"), Symbol.NativeReflectionKind);
				Object->SetStringField(TEXT("declaringModule"), Symbol.DeclaringModule);
				Object->SetStringField(TEXT("registrationSource"), Symbol.RegistrationSource);
				Object->SetBoolField(TEXT("registered"), Symbol.Registered.Get(false));
			}
			if (Symbol.Tier != EApiTier::Core || !Symbol.Tags.IsEmpty() || !Symbol.SourceModule.IsEmpty())
			{
				Object->SetStringField(TEXT("tier"), GetApiTierName(Symbol.Tier));
				Object->SetStringField(TEXT("source_module"), Symbol.SourceModule);
				TArray<TSharedPtr<FJsonValue>> Tags;
				for (const FString& Tag : Symbol.Tags)
				{
					Tags.Add(MakeShared<FJsonValueString>(Tag));
				}
				Object->SetArrayField(TEXT("tags"), Tags);
			}
			const TSharedRef<FJsonObject> Documentation = MakeShared<FJsonObject>();
			Documentation->SetStringField(TEXT("source"),
				GetApiDocumentationSourceName(Symbol.DocumentationMetadata.Source));
			Documentation->SetStringField(TEXT("knownness"),
				GetApiDocumentationKnownnessName(Symbol.DocumentationMetadata.Knownness));
			Object->SetObjectField(TEXT("documentation_metadata"), Documentation);
			Object->SetBoolField(TEXT("available"), Symbol.bAvailable);

			if (Symbol.Kind == EApiSymbolKind::Property && Symbol.PropertyMetadata.IsSet())
			{
				const FApiPropertyMetadata& Metadata = Symbol.PropertyMetadata.GetValue();
				const TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
				Property->SetStringField(TEXT("visibility"), GetApiPropertyVisibilityName(Metadata.Visibility));
				Property->SetBoolField(TEXT("inherited"), Metadata.bInherited);
				Property->SetBoolField(TEXT("reference"), Metadata.bReference);
				Property->SetNumberField(TEXT("access_mask"), static_cast<double>(Metadata.AccessMask));
				Property->SetBoolField(TEXT("readable"), Metadata.bReadable);
				Property->SetStringField(TEXT("blueprint_writable"),
					GetApiBlueprintWritabilityName(Metadata.BlueprintWritability));
				Property->SetStringField(TEXT("writable"), GetApiPropertyWritabilityName(Metadata.Writability));
				Object->SetObjectField(TEXT("property_metadata"), Property);
			}

			if (Symbol.CallableMetadata.IsSet())
			{
				const FApiCallableMetadata& Metadata = Symbol.CallableMetadata.GetValue();
				const TSharedRef<FJsonObject> Callable = MakeShared<FJsonObject>();
				Callable->SetObjectField(TEXT("return_type"), MakePersistedCallableTypeObject(Metadata.ReturnType));
				TArray<TSharedPtr<FJsonValue>> Parameters;
				Parameters.Reserve(Metadata.Parameters.Num());
				for (const FApiCallableType& Parameter : Metadata.Parameters)
				{
					Parameters.Add(MakeShared<FJsonValueObject>(MakePersistedCallableTypeObject(Parameter)));
				}
				Callable->SetArrayField(TEXT("parameters"), Parameters);
				Callable->SetBoolField(TEXT("read_only"), Metadata.bReadOnly);
				Callable->SetBoolField(TEXT("final"), Metadata.bFinal);
				Callable->SetBoolField(TEXT("override"), Metadata.bOverride);
				Callable->SetBoolField(TEXT("shared"), Metadata.bShared);
				Callable->SetBoolField(TEXT("property"), Metadata.bProperty);
				Object->SetObjectField(TEXT("callable_metadata"), Callable);
			}
			return Object;
		}

		TSharedRef<FJsonObject> MakePersistedSnapshotObject(const FApiCatalogSnapshot& Snapshot)
		{
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(TEXT("snapshot_id"), Snapshot.SnapshotId);
			Object->SetNumberField(TEXT("success_generation"), static_cast<double>(Snapshot.SuccessGeneration));
			const TSharedRef<FJsonObject> Counts = MakeShared<FJsonObject>();
			Counts->SetNumberField(TEXT("cpp_observed"), Snapshot.Counts.CppObserved);
			Counts->SetNumberField(TEXT("as_observed"), Snapshot.Counts.AsObserved);
			Counts->SetNumberField(TEXT("duplicate_observations"), Snapshot.Counts.DuplicateObservations);
			Counts->SetNumberField(TEXT("canonical_symbols"), Snapshot.Counts.CanonicalSymbols);
			Counts->SetNumberField(TEXT("indexed_symbols"), Snapshot.Counts.IndexedSymbols);
			Object->SetObjectField(TEXT("counts"), Counts);
			TArray<TSharedPtr<FJsonValue>> Boundaries;
			for (const FApiCatalogBoundary& Boundary : Snapshot.Boundaries)
			{
				const TSharedRef<FJsonObject> BoundaryObject = MakeShared<FJsonObject>();
				BoundaryObject->SetStringField(TEXT("code"), Boundary.Code);
				BoundaryObject->SetStringField(TEXT("detail"), Boundary.Detail);
				Boundaries.Add(MakeShared<FJsonValueObject>(BoundaryObject));
			}
			Object->SetArrayField(TEXT("boundaries"), Boundaries);
			TArray<TSharedPtr<FJsonValue>> Symbols;
			for (const FApiSymbol& Symbol : Snapshot.Symbols)
			{
				Symbols.Add(MakeShared<FJsonValueObject>(MakePersistedSymbolObject(Symbol)));
			}
			Object->SetArrayField(TEXT("symbols"), Symbols);
			if (Snapshot.bApiTiersEnabled)
			{
				Object->SetBoolField(TEXT("api_tiers_enabled"), true);
			}
			return Object;
		}

		FString MakeIndexedCanonical(const TCHAR* Role, int32 Index, const FString& Value)
		{
			return MakeField(TEXT("role"), Role) + TEXT("|")
				+ MakeField(TEXT("index"), FString::FromInt(Index)) + TEXT("|")
				+ MakeField(TEXT("value"), Value);
		}

		FString MakePersistedCallableMetadataCanonical(const TOptional<FApiCallableMetadata>& Metadata)
		{
			if (!Metadata.IsSet())
			{
				return MakeField(TEXT("callable_metadata"), TEXT("absent"));
			}
			const FApiCallableMetadata& Value = Metadata.GetValue();
			FString Canonical = MakeField(TEXT("callable_metadata"), TEXT("present")) + TEXT("|")
				+ MakeField(TEXT("return_type"), MakeCallableTypeCanonical(Value.ReturnType)) + TEXT("|")
				+ MakeField(TEXT("parameter_count"), FString::FromInt(Value.Parameters.Num()));
			for (int32 Index = 0; Index < Value.Parameters.Num(); ++Index)
			{
				Canonical += TEXT("|") + MakeIndexedCanonical(TEXT("parameter"), Index,
					MakeCallableTypeCanonical(Value.Parameters[Index]));
			}
			return Canonical + TEXT("|") + MakeField(TEXT("read_only"), Value.bReadOnly ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("final"), Value.bFinal ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("override"), Value.bOverride ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("shared"), Value.bShared ? TEXT("true") : TEXT("false"))
				+ TEXT("|") + MakeField(TEXT("property"), Value.bProperty ? TEXT("true") : TEXT("false"));
		}

		FString MakePersistedSymbolCanonical(const FApiSymbol& Symbol)
		{
			FString Canonical = MakeField(TEXT("id"), Symbol.Id) + TEXT("|")
				+ MakeField(TEXT("origin"), GetApiOriginName(Symbol.Origin)) + TEXT("|")
				+ MakeField(TEXT("kind"), GetApiSymbolKindName(Symbol.Kind)) + TEXT("|")
				+ MakeField(TEXT("module"), Symbol.Module) + TEXT("|")
				+ MakeField(TEXT("owner"), Symbol.Owner) + TEXT("|")
				+ MakeField(TEXT("namespace"), Symbol.Namespace) + TEXT("|")
				+ MakeField(TEXT("name"), Symbol.Name) + TEXT("|")
				+ MakeField(TEXT("declaration"), Symbol.Declaration) + TEXT("|")
				+ MakeField(TEXT("documentation"), Symbol.Documentation) + TEXT("|")
				+ MakeDocumentationMetadataCanonical(Symbol.DocumentationMetadata) + TEXT("|")
				+ MakeField(TEXT("availability"), Symbol.bAvailable ? TEXT("true") : TEXT("false"));
			if (Symbol.Tier != EApiTier::Core || !Symbol.Tags.IsEmpty() || !Symbol.SourceModule.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("tier"), GetApiTierName(Symbol.Tier))
					+ TEXT("|") + MakeField(TEXT("source_module"), Symbol.SourceModule)
					+ TEXT("|") + MakeField(TEXT("tag_count"), FString::FromInt(Symbol.Tags.Num()));
				for (int32 Index = 0; Index < Symbol.Tags.Num(); ++Index)
				{
					Canonical += TEXT("|") + MakeField(TEXT("tag_index"), FString::FromInt(Index))
						+ TEXT("|") + MakeField(TEXT("tag"), Symbol.Tags[Index]);
				}
			}
			if (!Symbol.CppFunctionId.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("cppFunctionId"), Symbol.CppFunctionId)
					+ TEXT("|") + MakeField(TEXT("cppRegistration"), Symbol.CppRegistration);
			}
			if (!Symbol.NativeReflectionPath.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("nativeReflectionPath"), Symbol.NativeReflectionPath)
					+ TEXT("|") + MakeField(TEXT("declaringModule"), Symbol.DeclaringModule)
					+ TEXT("|") + MakeField(TEXT("registrationSource"), Symbol.RegistrationSource)
					+ TEXT("|") + MakeField(TEXT("registered"), Symbol.Registered.Get(false) ? TEXT("true") : TEXT("false"));
			}
			if (Symbol.ScriptTemplateArity.IsSet())
			{
				Canonical += TEXT("|") + MakeField(TEXT("scriptTemplateArity"), FString::FromInt(Symbol.ScriptTemplateArity.GetValue()));
			}
			if (!Symbol.NativeReflectionKind.IsEmpty())
			{
				Canonical += TEXT("|") + MakeField(TEXT("nativeReflectionKind"), Symbol.NativeReflectionKind);
			}
			if (Symbol.Kind == EApiSymbolKind::Property)
			{
				Canonical += TEXT("|") + MakePropertyMetadataCanonical(Symbol.PropertyMetadata);
			}
			else if (IsApiCallableKind(Symbol.Kind))
			{
				Canonical += TEXT("|") + MakePersistedCallableMetadataCanonical(Symbol.CallableMetadata);
			}
			return Canonical;
		}

		FString MakePersistedSnapshotCanonical(const FApiCatalogSnapshot& Snapshot)
		{
			FString Canonical = MakeField(TEXT("snapshot_id"), Snapshot.SnapshotId) + TEXT("|")
				+ MakeField(TEXT("success_generation"), LexToString(Snapshot.SuccessGeneration)) + TEXT("|")
				+ MakeField(TEXT("cpp_observed"), FString::FromInt(Snapshot.Counts.CppObserved)) + TEXT("|")
				+ MakeField(TEXT("as_observed"), FString::FromInt(Snapshot.Counts.AsObserved)) + TEXT("|")
				+ MakeField(TEXT("duplicate_observations"), FString::FromInt(Snapshot.Counts.DuplicateObservations)) + TEXT("|")
				+ MakeField(TEXT("canonical_symbols"), FString::FromInt(Snapshot.Counts.CanonicalSymbols)) + TEXT("|")
				+ MakeField(TEXT("indexed_symbols"), FString::FromInt(Snapshot.Counts.IndexedSymbols));
			if (Snapshot.bApiTiersEnabled)
			{
				Canonical += TEXT("|") + MakeField(TEXT("api_tiers_enabled"), TEXT("true"));
			}
			for (int32 Index = 0; Index < Snapshot.Boundaries.Num(); ++Index)
			{
				const FApiCatalogBoundary& Boundary = Snapshot.Boundaries[Index];
				Canonical += TEXT("|") + MakeIndexedCanonical(TEXT("boundary"), Index,
					MakeField(TEXT("code"), Boundary.Code) + TEXT("|") + MakeField(TEXT("detail"), Boundary.Detail));
			}
			for (int32 Index = 0; Index < Snapshot.Symbols.Num(); ++Index)
			{
				Canonical += TEXT("|") + MakeIndexedCanonical(TEXT("symbol"), Index,
					MakePersistedSymbolCanonical(Snapshot.Symbols[Index]));
			}
			return Canonical;
		}

		FString BuildPersistedEnvelopeDigest(const FApiCatalogReadView& View)
		{
			FString Canonical = MakeField(TEXT("schema"), TEXT("v3")) + TEXT("|")
				+ MakeIndexedCanonical(TEXT("current"), 0, MakePersistedSnapshotCanonical(View.Current));
			for (int32 Index = 0; Index < View.SuccessfulHistory.Num(); ++Index)
			{
				Canonical += TEXT("|") + MakeIndexedCanonical(TEXT("history"), Index,
					MakePersistedSnapshotCanonical(View.SuccessfulHistory[Index]));
			}
			if (!View.StreamId.IsEmpty()) Canonical += TEXT("|") + MakeField(TEXT("stream_id"), View.StreamId);
			FTCHARToUTF8 Utf8(*Canonical);
			uint8 Digest[FSHA1::DigestSize];
			FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Digest);
			return FString::Printf(TEXT("%s:sha1=%s"), PersistedEnvelopeDigestVersion,
				*BytesToHex(Digest, FSHA1::DigestSize).ToLower());
		}

		bool ArePersistedSnapshotValuesEqual(const FApiCatalogSnapshot& Left, const FApiCatalogSnapshot& Right)
		{
			if (Left.SnapshotId != Right.SnapshotId
				|| Left.bApiTiersEnabled != Right.bApiTiersEnabled
				|| Left.SuccessGeneration != Right.SuccessGeneration
				|| Left.Counts.CppObserved != Right.Counts.CppObserved
				|| Left.Counts.AsObserved != Right.Counts.AsObserved
				|| Left.Counts.DuplicateObservations != Right.Counts.DuplicateObservations
				|| Left.Counts.CanonicalSymbols != Right.Counts.CanonicalSymbols
				|| Left.Counts.IndexedSymbols != Right.Counts.IndexedSymbols
				|| Left.Boundaries.Num() != Right.Boundaries.Num()
				|| Left.Symbols.Num() != Right.Symbols.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < Left.Boundaries.Num(); ++Index)
			{
				if (Left.Boundaries[Index].Code != Right.Boundaries[Index].Code
					|| Left.Boundaries[Index].Detail != Right.Boundaries[Index].Detail)
				{
					return false;
				}
			}
			for (int32 Index = 0; Index < Left.Symbols.Num(); ++Index)
			{
				if (!AreApiSymbolValuesEqual(Left.Symbols[Index], Right.Symbols[Index]))
				{
					return false;
				}
			}
			return true;
		}

		bool ArePersistedViewsEqual(const FApiCatalogReadView& Left, const FApiCatalogReadView& Right)
		{
			if (Left.StreamId != Right.StreamId || !ArePersistedSnapshotValuesEqual(Left.Current, Right.Current)
				|| Left.SuccessfulHistory.Num() != Right.SuccessfulHistory.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < Left.SuccessfulHistory.Num(); ++Index)
			{
				if (!ArePersistedSnapshotValuesEqual(Left.SuccessfulHistory[Index], Right.SuccessfulHistory[Index]))
				{
					return false;
				}
			}
			return true;
		}

		bool ParsePersistedCallableType(
			const TSharedPtr<FJsonObject>& Object,
			FApiCallableType& OutType)
		{
			if (!HasJsonFields(Object, {TEXT("declaration"), TEXT("type_id"), TEXT("flags"), TEXT("knownness"), TEXT("reason")})
				|| Object->Values.Num() != 5)
			{
				return false;
			}
			FString Declaration;
			FString Knownness;
			FString Reason;
			int32 TypeId = INDEX_NONE;
			uint32 Flags = 0;
			if (!TryGetJsonString(Object, TEXT("declaration"), Declaration)
				|| !TryGetJsonString(Object, TEXT("knownness"), Knownness)
				|| !TryGetJsonString(Object, TEXT("reason"), Reason)
				|| !TryGetJsonInt32(Object, TEXT("type_id"), TypeId)
				|| !TryGetJsonUInt32(Object, TEXT("flags"), Flags))
			{
				return false;
			}
			OutType = FApiCallableType();
			OutType.Declaration = MoveTemp(Declaration);
			OutType.TypeId = TypeId;
			OutType.Flags = Flags;
			if (!ParsePersistedCallableKnownness(Knownness, OutType.Knownness)
				|| !ParsePersistedCallableReason(Reason, OutType.Reason))
			{
				return false;
			}
			return true;
		}

		bool ParsePersistedDocumentation(
			const TSharedPtr<FJsonObject>& Object,
			FApiDocumentationMetadata& OutMetadata)
		{
			if (!HasJsonFields(Object, {TEXT("source"), TEXT("knownness")}) || Object->Values.Num() != 2)
			{
				return false;
			}
			FString Source;
			FString Knownness;
			if (!TryGetJsonString(Object, TEXT("source"), Source)
				|| !TryGetJsonString(Object, TEXT("knownness"), Knownness))
			{
				return false;
			}
			OutMetadata = FApiDocumentationMetadata();
			return ParsePersistedDocumentationSource(Source, OutMetadata.Source)
				&& ParsePersistedDocumentationKnownness(Knownness, OutMetadata.Knownness);
		}

		bool ParsePersistedProperty(
			const TSharedPtr<FJsonObject>& Object,
			FApiPropertyMetadata& OutMetadata)
		{
			if (!HasJsonFields(Object, {TEXT("visibility"), TEXT("inherited"), TEXT("reference"), TEXT("access_mask"), TEXT("readable"), TEXT("blueprint_writable"), TEXT("writable")})
				|| Object->Values.Num() != 7)
			{
				return false;
			}
			FString Visibility;
			FString BlueprintWritability;
			FString Writability;
			if (!TryGetJsonString(Object, TEXT("visibility"), Visibility)
				|| !TryGetJsonString(Object, TEXT("blueprint_writable"), BlueprintWritability)
				|| !TryGetJsonString(Object, TEXT("writable"), Writability)
				|| Writability != TEXT("unknown")
				|| !TryGetJsonBool(Object, TEXT("inherited"), OutMetadata.bInherited)
				|| !TryGetJsonBool(Object, TEXT("reference"), OutMetadata.bReference)
				|| !TryGetJsonUInt32(Object, TEXT("access_mask"), OutMetadata.AccessMask)
				|| !TryGetJsonBool(Object, TEXT("readable"), OutMetadata.bReadable)
				|| !ParsePersistedBlueprintWritability(BlueprintWritability, OutMetadata.BlueprintWritability)
				|| !ParsePersistedPropertyVisibility(Visibility, OutMetadata.Visibility))
			{
				return false;
			}
			OutMetadata.Writability = EApiPropertyWritability::Unknown;
			return true;
		}

		bool ParsePersistedCallable(
			const TSharedPtr<FJsonObject>& Object,
			FApiCallableMetadata& OutMetadata)
		{
			if (!HasJsonFields(Object, {TEXT("return_type"), TEXT("parameters"), TEXT("read_only"), TEXT("final"), TEXT("override"), TEXT("shared"), TEXT("property")})
				|| Object->Values.Num() != 7)
			{
				return false;
			}
			TSharedPtr<FJsonObject> ReturnType;
			const TArray<TSharedPtr<FJsonValue>>* Parameters = nullptr;
			if (!TryGetJsonObject(Object, TEXT("return_type"), ReturnType)
				|| !TryGetJsonArray(Object, TEXT("parameters"), Parameters)
				|| !ParsePersistedCallableType(ReturnType, OutMetadata.ReturnType)
				|| !TryGetJsonBool(Object, TEXT("read_only"), OutMetadata.bReadOnly)
				|| !TryGetJsonBool(Object, TEXT("final"), OutMetadata.bFinal)
				|| !TryGetJsonBool(Object, TEXT("override"), OutMetadata.bOverride)
				|| !TryGetJsonBool(Object, TEXT("shared"), OutMetadata.bShared)
				|| !TryGetJsonBool(Object, TEXT("property"), OutMetadata.bProperty))
			{
				return false;
			}
			OutMetadata.Parameters.Reset();
			OutMetadata.Parameters.Reserve(Parameters->Num());
			for (const TSharedPtr<FJsonValue>& ParameterValue : *Parameters)
			{
				if (!ParameterValue.IsValid() || ParameterValue->Type != EJson::Object)
				{
					return false;
				}
				const TSharedPtr<FJsonObject>* ParameterObject = nullptr;
				FApiCallableType Parameter;
				if (!ParameterValue->TryGetObject(ParameterObject)
					|| ParameterObject == nullptr || !ParameterObject->IsValid()
					|| !ParsePersistedCallableType(*ParameterObject, Parameter))
				{
					return false;
				}
				OutMetadata.Parameters.Add(MoveTemp(Parameter));
			}
			return true;
		}

		bool ParsePersistedSymbol(
			const TSharedPtr<FJsonObject>& Object,
			FApiSymbol& OutSymbol)
		{
			constexpr int32 BaseFieldCount = 11;
			if (!HasJsonFields(Object, {TEXT("id"), TEXT("origin"), TEXT("kind"), TEXT("module"), TEXT("owner"), TEXT("namespace"), TEXT("name"), TEXT("declaration"), TEXT("documentation"), TEXT("documentation_metadata"), TEXT("available")}))
			{
				return false;
			}
			FString Id;
			FString Origin;
			FString Kind;
			FString Documentation;
			FString Module;
			FString Owner;
			FString Namespace;
			FString Name;
			FString Declaration;
			bool bAvailable = false;
			TSharedPtr<FJsonObject> DocumentationMetadata;
			if (!TryGetJsonString(Object, TEXT("id"), Id)
				|| !TryGetJsonString(Object, TEXT("origin"), Origin)
				|| !TryGetJsonString(Object, TEXT("kind"), Kind)
				|| !TryGetJsonString(Object, TEXT("module"), Module)
				|| !TryGetJsonString(Object, TEXT("owner"), Owner)
				|| !TryGetJsonString(Object, TEXT("namespace"), Namespace)
				|| !TryGetJsonString(Object, TEXT("name"), Name)
				|| !TryGetJsonString(Object, TEXT("declaration"), Declaration)
				|| !TryGetJsonString(Object, TEXT("documentation"), Documentation)
				|| !TryGetJsonObject(Object, TEXT("documentation_metadata"), DocumentationMetadata)
				|| !TryGetJsonBool(Object, TEXT("available"), bAvailable))
			{
				return false;
			}
			OutSymbol = FApiSymbol();
			OutSymbol.Id = MoveTemp(Id);
			OutSymbol.Module = MoveTemp(Module);
			OutSymbol.Owner = MoveTemp(Owner);
			OutSymbol.Namespace = MoveTemp(Namespace);
			OutSymbol.Name = MoveTemp(Name);
			OutSymbol.Declaration = MoveTemp(Declaration);
			OutSymbol.Documentation = MoveTemp(Documentation);
			OutSymbol.bAvailable = bAvailable;
			if (Object->Values.Contains(TEXT("scriptTemplateArity")))
			{
				int32 Arity = -1;
				if (!Object->TryGetNumberField(TEXT("scriptTemplateArity"), Arity) || Arity < 0) return false;
				OutSymbol.ScriptTemplateArity = Arity;
			}
			if (Object->Values.Contains(TEXT("nativeReflectionPath")))
			{
				bool bRegistered = false;
				if (!TryGetJsonString(Object, TEXT("nativeReflectionPath"), OutSymbol.NativeReflectionPath)
					|| !TryGetJsonString(Object, TEXT("declaringModule"), OutSymbol.DeclaringModule)
					|| !TryGetJsonString(Object, TEXT("registrationSource"), OutSymbol.RegistrationSource)
					|| !Object->TryGetBoolField(TEXT("registered"), bRegistered)) return false;
				OutSymbol.Registered = bRegistered;
				if (Object->Values.Contains(TEXT("nativeReflectionKind"))
					&& !TryGetJsonString(Object, TEXT("nativeReflectionKind"), OutSymbol.NativeReflectionKind)) return false;
			}
			const bool bHasTierMetadata = Object->Values.Contains(TEXT("tier"))
				|| Object->Values.Contains(TEXT("tags"))
				|| Object->Values.Contains(TEXT("source_module"));
			if (bHasTierMetadata)
			{
				FString Tier;
				const TArray<TSharedPtr<FJsonValue>>* Tags = nullptr;
				if (!Object->Values.Contains(TEXT("tier"))
					|| !Object->Values.Contains(TEXT("tags"))
					|| !Object->Values.Contains(TEXT("source_module"))
					|| !TryGetJsonString(Object, TEXT("tier"), Tier)
					|| !TryGetJsonString(Object, TEXT("source_module"), OutSymbol.SourceModule)
					|| !TryGetJsonArray(Object, TEXT("tags"), Tags)
					|| !ParsePersistedTier(Tier, OutSymbol.Tier))
				{
					return false;
				}
				for (const TSharedPtr<FJsonValue>& TagValue : *Tags)
				{
					if (!TagValue.IsValid() || TagValue->Type != EJson::String)
					{
						return false;
					}
					FString Tag;
					if (!TagValue->TryGetString(Tag) || Tag.IsEmpty())
					{
						return false;
					}
					OutSymbol.Tags.Add(MoveTemp(Tag));
				}
			}
			if (!ParsePersistedOrigin(Origin, OutSymbol.Origin)
				|| !ParsePersistedKind(Kind, OutSymbol.Kind)
				|| !ParsePersistedDocumentation(DocumentationMetadata, OutSymbol.DocumentationMetadata))
			{
				return false;
			}

			const bool bProperty = OutSymbol.Kind == EApiSymbolKind::Property;
			const bool bCallable = IsApiCallableKind(OutSymbol.Kind);
			const bool bHasCppIdentity = Object->Values.Contains(TEXT("cppFunctionId"));
			if (bHasCppIdentity && (!bCallable || OutSymbol.Origin != EApiOrigin::Cpp
				|| !TryGetJsonString(Object, TEXT("cppFunctionId"), OutSymbol.CppFunctionId) || OutSymbol.CppFunctionId.IsEmpty()
				|| !TryGetJsonString(Object, TEXT("cppRegistration"), OutSymbol.CppRegistration)
				|| (OutSymbol.CppRegistration != TEXT("reflection") && OutSymbol.CppRegistration != TEXT("autobind-static")
					&& OutSymbol.CppRegistration != TEXT("autobind-dynamic")))) return false;
			const bool bHasPropertyMetadata = Object->Values.Contains(TEXT("property_metadata"));
			const int32 ExpectedFieldCount = BaseFieldCount + (bHasPropertyMetadata ? 1 : 0) + (bCallable ? 1 : 0)
				+ (bHasTierMetadata ? 3 : 0) + (bHasCppIdentity ? 2 : 0)
				+ (OutSymbol.ScriptTemplateArity.IsSet() ? 1 : 0)
				+ (Object->Values.Contains(TEXT("nativeReflectionPath")) ? 4 : 0)
				+ (OutSymbol.NativeReflectionKind.IsEmpty() ? 0 : 1);
			if (Object->Values.Num() != ExpectedFieldCount)
			{
				return false;
			}
			if (bHasPropertyMetadata)
			{
				if (!bProperty)
				{
					return false;
				}
				TSharedPtr<FJsonObject> PropertyMetadata;
				if (!TryGetJsonObject(Object, TEXT("property_metadata"), PropertyMetadata))
				{
					return false;
				}
				FApiPropertyMetadata Property;
				if (!ParsePersistedProperty(PropertyMetadata, Property))
				{
					return false;
				}
				OutSymbol.PropertyMetadata = Property;
			}
			if (bCallable)
			{
				TSharedPtr<FJsonObject> CallableMetadata;
				if (!TryGetJsonObject(Object, TEXT("callable_metadata"), CallableMetadata))
				{
					return false;
				}
				FApiCallableMetadata Callable;
				if (!ParsePersistedCallable(CallableMetadata, Callable))
				{
					return false;
				}
				OutSymbol.CallableMetadata = MoveTemp(Callable);
			}
			return HasValidSymbolMetadata(OutSymbol)
				&& BuildStableSymbolId(OutSymbol) == OutSymbol.Id;
		}

		bool ParsePersistedSnapshot(
			const TSharedPtr<FJsonObject>& Object,
			FApiCatalogSnapshot& OutSnapshot)
		{
			if (!HasJsonFields(Object, {TEXT("snapshot_id"), TEXT("success_generation"), TEXT("counts"), TEXT("boundaries"), TEXT("symbols")})
				|| (Object->Values.Num() != 5 && Object->Values.Num() != 6))
			{
				return false;
			}
			FString SnapshotId;
			uint64 SuccessGeneration = 0;
			FApiCatalogCounts ParsedCounts;
			TSharedPtr<FJsonObject> Counts;
			const TArray<TSharedPtr<FJsonValue>>* Boundaries = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Symbols = nullptr;
			if (!TryGetJsonString(Object, TEXT("snapshot_id"), SnapshotId)
				|| !TryGetJsonUInt64(Object, TEXT("success_generation"), SuccessGeneration)
				|| SuccessGeneration == 0
				|| !TryGetJsonObject(Object, TEXT("counts"), Counts)
				|| !HasJsonFields(Counts, {TEXT("cpp_observed"), TEXT("as_observed"), TEXT("duplicate_observations"), TEXT("canonical_symbols"), TEXT("indexed_symbols")})
				|| Counts->Values.Num() != 5
				|| !TryGetJsonInt32(Counts, TEXT("cpp_observed"), ParsedCounts.CppObserved)
				|| !TryGetJsonInt32(Counts, TEXT("as_observed"), ParsedCounts.AsObserved)
				|| !TryGetJsonInt32(Counts, TEXT("duplicate_observations"), ParsedCounts.DuplicateObservations)
				|| !TryGetJsonInt32(Counts, TEXT("canonical_symbols"), ParsedCounts.CanonicalSymbols)
				|| !TryGetJsonInt32(Counts, TEXT("indexed_symbols"), ParsedCounts.IndexedSymbols)
				|| !TryGetJsonArray(Object, TEXT("boundaries"), Boundaries)
				|| !TryGetJsonArray(Object, TEXT("symbols"), Symbols))
			{
				return false;
			}
			OutSnapshot = FApiCatalogSnapshot();
			OutSnapshot.SnapshotId = MoveTemp(SnapshotId);
			OutSnapshot.SuccessGeneration = SuccessGeneration;
			OutSnapshot.bReady = true;
			OutSnapshot.Counts = ParsedCounts;
			if (Object->Values.Contains(TEXT("api_tiers_enabled"))
				&& !TryGetJsonBool(Object, TEXT("api_tiers_enabled"), OutSnapshot.bApiTiersEnabled))
			{
				return false;
			}
			for (const TSharedPtr<FJsonValue>& BoundaryValue : *Boundaries)
			{
				if (!BoundaryValue.IsValid() || BoundaryValue->Type != EJson::Object)
				{
					return false;
				}
				const TSharedPtr<FJsonObject>* BoundaryObject = nullptr;
				if (!BoundaryValue->TryGetObject(BoundaryObject) || BoundaryObject == nullptr || !BoundaryObject->IsValid()
					|| !HasJsonFields(*BoundaryObject, {TEXT("code"), TEXT("detail")})
					|| (*BoundaryObject)->Values.Num() != 2)
				{
					return false;
				}
				FApiCatalogBoundary Boundary;
				if (!TryGetJsonString(*BoundaryObject, TEXT("code"), Boundary.Code)
					|| !TryGetJsonString(*BoundaryObject, TEXT("detail"), Boundary.Detail)
					|| Boundary.Code.IsEmpty() || Boundary.Detail.IsEmpty())
				{
					return false;
				}
				OutSnapshot.Boundaries.Add(MoveTemp(Boundary));
			}
			for (const TSharedPtr<FJsonValue>& SymbolValue : *Symbols)
			{
				if (!SymbolValue.IsValid() || SymbolValue->Type != EJson::Object)
				{
					return false;
				}
				const TSharedPtr<FJsonObject>* SymbolObject = nullptr;
				FApiSymbol Symbol;
				if (!SymbolValue->TryGetObject(SymbolObject) || SymbolObject == nullptr || !SymbolObject->IsValid()
					|| !ParsePersistedSymbol(*SymbolObject, Symbol))
				{
					return false;
				}
				OutSnapshot.Symbols.Add(MoveTemp(Symbol));
			}
			return HasValidCatalogCounts(OutSnapshot)
				&& OutSnapshot.Counts.IsConserved()
				&& HasValidSymbolIds(OutSnapshot)
				&& HasClassifiedSnapshotMetadata(OutSnapshot)
				&& BuildApiSnapshotId(OutSnapshot) == OutSnapshot.SnapshotId;
		}

		bool TryParsePersistedCatalog(
			const FString& Json,
			FApiCatalogReadView& OutView,
			FString& OutDiagnostic)
		{
			OutView = FApiCatalogReadView();
			OutDiagnostic.Reset();
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()
				|| !HasJsonFields(Root, {TEXT("version"), TEXT("envelope_digest"), TEXT("current"), TEXT("history")})
				|| Root->Values.Num() != (Root->Values.Contains(TEXT("stream_id")) ? 5 : 4))
			{
				OutDiagnostic = TEXT("Persisted MCP catalog is malformed");
				return false;
			}
			double Version = 0.0;
			FString EnvelopeDigest;
			if (!TryGetJsonNumber(Root, TEXT("version"), Version) || Version != PersistedCatalogVersion
				|| !TryGetJsonString(Root, TEXT("envelope_digest"), EnvelopeDigest)
				|| !EnvelopeDigest.StartsWith(PersistedEnvelopeDigestVersion))
			{
				OutDiagnostic = TEXT("Persisted MCP catalog uses an unsupported version");
				return false;
			}
			OutView.StreamId.Reset();
			if (Root->Values.Contains(TEXT("stream_id")))
			{
				FGuid Id;
				if (!TryGetJsonString(Root, TEXT("stream_id"), OutView.StreamId)
					|| !FGuid::ParseExact(OutView.StreamId, EGuidFormats::Digits, Id)) return false;
			}
			TSharedPtr<FJsonObject> Current;
			const TArray<TSharedPtr<FJsonValue>>* History = nullptr;
			if (!TryGetJsonObject(Root, TEXT("current"), Current)
				|| !TryGetJsonArray(Root, TEXT("history"), History)
				|| History->Num() > MaxApiCatalogHistoryEntries
				|| !ParsePersistedSnapshot(Current, OutView.Current))
			{
				OutDiagnostic = TEXT("Persisted MCP catalog has invalid snapshot values");
				return false;
			}
			OutView.SuccessfulHistory.Reserve(History->Num());
			TSet<FString> SeenSnapshotIds;
			SeenSnapshotIds.Add(OutView.Current.SnapshotId);
			for (const TSharedPtr<FJsonValue>& HistoricalValue : *History)
			{
				if (!HistoricalValue.IsValid() || HistoricalValue->Type != EJson::Object)
				{
					OutDiagnostic = TEXT("Persisted MCP catalog has invalid history values");
					return false;
				}
				const TSharedPtr<FJsonObject>* HistoricalObject = nullptr;
				FApiCatalogSnapshot Historical;
				if (!HistoricalValue->TryGetObject(HistoricalObject) || HistoricalObject == nullptr || !HistoricalObject->IsValid()
					|| !ParsePersistedSnapshot(*HistoricalObject, Historical)
					|| SeenSnapshotIds.Contains(Historical.SnapshotId)
					|| (OutView.SuccessfulHistory.Num() > 0
						&& Historical.SuccessGeneration >= OutView.SuccessfulHistory.Last().SuccessGeneration)
					|| Historical.SuccessGeneration >= OutView.Current.SuccessGeneration)
				{
					OutDiagnostic = TEXT("Persisted MCP catalog has non-monotonic history");
					return false;
				}
				OutView.SuccessfulHistory.Add(MoveTemp(Historical));
				SeenSnapshotIds.Add(OutView.SuccessfulHistory.Last().SnapshotId);
			}
			if (BuildPersistedEnvelopeDigest(OutView) != EnvelopeDigest)
			{
				OutDiagnostic = TEXT("Persisted MCP catalog envelope digest does not match its value projection");
				return false;
			}
			OutDiagnostic = TEXT("Persisted MCP catalog is valid");
			return true;
		}

		bool SerializePersistedCatalog(const FApiCatalogReadView& View, FString& OutJson)
		{
			const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetNumberField(TEXT("version"), static_cast<double>(PersistedCatalogVersion));
			if (!View.StreamId.IsEmpty()) Root->SetStringField(TEXT("stream_id"), View.StreamId);
			Root->SetStringField(TEXT("envelope_digest"), BuildPersistedEnvelopeDigest(View));
			Root->SetObjectField(TEXT("current"), MakePersistedSnapshotObject(View.Current));
			TArray<TSharedPtr<FJsonValue>> History;
			for (const FApiCatalogSnapshot& Snapshot : View.SuccessfulHistory)
			{
				History.Add(MakeShared<FJsonValueObject>(MakePersistedSnapshotObject(Snapshot)));
			}
			Root->SetArrayField(TEXT("history"), History);
			OutJson.Reset();
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutJson);
			return FJsonSerializer::Serialize(Root, Writer) && !OutJson.IsEmpty();
		}

		bool TryLoadPersistedView(
			const FString& Path,
			FApiCatalogReadView& OutView,
			FString& OutDiagnostic)
		{
			const int64 FileSize = IFileManager::Get().FileSize(*Path);
			if (FileSize < 0)
			{
				OutDiagnostic = TEXT("persisted MCP catalog file is missing");
				return false;
			}
			if (FileSize > MaxPersistedCatalogBytes)
			{
				OutDiagnostic = FString::Printf(TEXT("persisted MCP catalog is oversized (%lld bytes)"), FileSize);
				return false;
			}
			FString Json;
			if (!FFileHelper::LoadFileToString(Json, *Path))
			{
				OutDiagnostic = TEXT("persisted MCP catalog could not be read");
				return false;
			}
			return TryParsePersistedCatalog(Json, OutView, OutDiagnostic);
		}

		bool DeletePersistenceFile(const FString& Path)
		{
			return !IFileManager::Get().FileExists(*Path) || IFileManager::Get().Delete(*Path, false, true, true);
		}

		FString MakePersistenceTemporaryPath(const FString& Path)
		{
			const int32 Counter = FPlatformAtomics::InterlockedIncrement(&PersistenceTemporaryFileCounter);
			return FString::Printf(TEXT("%s.tmp-%u-%d"), *Path, FPlatformProcess::GetCurrentProcessId(), Counter);
		}

		FString GetTypeModuleName(const asITypeInfo* Type)
		{
			return Type != nullptr && Type->GetModule() != nullptr
				? FromAnsi(Type->GetModule()->GetName())
				: FString();
		}

		FString GetQualifiedTypeName(const asITypeInfo* Type)
		{
			if (Type == nullptr)
			{
				return FString();
			}
			const FString Namespace = FromAnsi(Type->GetNamespace());
			const FString Name = FromAnsi(Type->GetName());
			return Namespace.IsEmpty() ? Name : Namespace + TEXT("::") + Name;
		}

		EApiOrigin GetFunctionOrigin(const asIScriptFunction* Function)
		{
			return Function != nullptr && Function->GetModule() != nullptr
				? EApiOrigin::As : EApiOrigin::Cpp;
		}

		EApiOrigin GetTypeOrigin(const asITypeInfo* Type)
		{
			return Type != nullptr && Type->GetModule() != nullptr
				? EApiOrigin::As : EApiOrigin::Cpp;
		}

		FString GetTypeDeclaration(asIScriptEngine* Engine, const asITypeInfo* Type)
		{
			if (Engine == nullptr || Type == nullptr)
			{
				return FString();
			}
			const int TypeId = Type->GetTypeId();
			if (TypeId < 0)
			{
				return FString();
			}
			return FromAnsi(Engine->GetTypeDeclaration(TypeId, true));
		}

		void SetCallableExtractionFailure(FString* Failure, const FString& Message)
		{
			if (Failure != nullptr)
			{
				*Failure = Message;
			}
		}

		void SetRuntimeDocumentation(FApiSymbol& Symbol, FString Documentation)
		{
			Symbol.Documentation = MoveTemp(Documentation);
			Symbol.DocumentationMetadata.Source = EApiDocumentationSource::RuntimeDocumentationRegistry;
			Symbol.DocumentationMetadata.Knownness = Symbol.Documentation.IsEmpty()
				? EApiDocumentationKnownness::ExplicitlyEmpty
				: EApiDocumentationKnownness::Present;
		}

		bool TryGetFunctionParameterToken(
			const FString& FunctionDeclaration,
			asUINT ParameterIndex,
			FString& OutToken)
		{
			OutToken.Reset();
			const int32 OpenParen = FunctionDeclaration.Find(TEXT("("));
			const int32 CloseParen = FunctionDeclaration.Find(
				TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			if (OpenParen == INDEX_NONE || CloseParen <= OpenParen)
			{
				return false;
			}

			int32 AngleDepth = 0;
			int32 ParenDepth = 0;
			int32 BracketDepth = 0;
			int32 BraceDepth = 0;
			int32 TokenStart = OpenParen + 1;
			int32 CurrentIndex = 0;
			for (int32 Index = OpenParen + 1; Index <= CloseParen; ++Index)
			{
				const TCHAR Character = FunctionDeclaration[Index];
				if (Character == TEXT('<'))
				{
					++AngleDepth;
				}
				else if (Character == TEXT('>') && AngleDepth > 0)
				{
					--AngleDepth;
				}
				else if (Character == TEXT('('))
				{
					++ParenDepth;
				}
				else if (Character == TEXT(')') && ParenDepth > 0)
				{
					--ParenDepth;
				}
				else if (Character == TEXT('['))
				{
					++BracketDepth;
				}
				else if (Character == TEXT(']') && BracketDepth > 0)
				{
					--BracketDepth;
				}
				else if (Character == TEXT('{'))
				{
					++BraceDepth;
				}
				else if (Character == TEXT('}') && BraceDepth > 0)
				{
					--BraceDepth;
				}

				const bool bAtTopLevel = AngleDepth == 0 && ParenDepth == 0
					&& BracketDepth == 0 && BraceDepth == 0;
				if ((Character == TEXT(',') && bAtTopLevel) || Index == CloseParen)
				{
					if (CurrentIndex == static_cast<int32>(ParameterIndex))
					{
						OutToken = FunctionDeclaration.Mid(TokenStart, Index - TokenStart).TrimStartAndEnd();
						return true;
					}
					if (Character == TEXT(','))
					{
						++CurrentIndex;
						TokenStart = Index + 1;
					}
				}
			}
			return false;
		}

		bool IsGenericReferenceIdentifierStart(TCHAR Character)
		{
			return (Character >= TEXT('A') && Character <= TEXT('Z'))
				|| (Character >= TEXT('a') && Character <= TEXT('z'))
				|| Character == TEXT('_');
		}

		bool IsGenericReferenceIdentifierContinue(TCHAR Character)
		{
			return IsGenericReferenceIdentifierStart(Character)
				|| (Character >= TEXT('0') && Character <= TEXT('9'));
		}

		bool IsGenericReferenceWhitespace(TCHAR Character)
		{
			return Character == TEXT(' ')
				|| Character == TEXT('\t')
				|| Character == TEXT('\r')
				|| Character == TEXT('\n')
				|| Character == TEXT('\f')
				|| Character == TEXT('\v');
		}

		bool IsActiveAngelScriptKeyword(const FString& Identifier)
		{
			// Exact mirror of the locked SDK tokenWords active set. MCP is kept
			// on the P5 public AngelscriptCode contract and cannot add a Foundation
			// module edge solely to inspect tokenizer internals.
			static const TCHAR* const ActiveKeywords[] = {
				TEXT("access"), TEXT("auto"), TEXT("bool"), TEXT("break"), TEXT("case"),
				TEXT("Cast"), TEXT("class"), TEXT("const"), TEXT("continue"), TEXT("default"),
				TEXT("do"), TEXT("double"), TEXT("else"), TEXT("enum"), TEXT("false"),
				TEXT("float"), TEXT("float32"), TEXT("float64"), TEXT("for"), TEXT("if"),
				TEXT("import"), TEXT("in"), TEXT("inout"), TEXT("int"), TEXT("int8"),
				TEXT("int16"), TEXT("int32"), TEXT("int64"), TEXT("local"), TEXT("mixin"),
				TEXT("namespace"), TEXT("nullptr"), TEXT("out"), TEXT("private"),
				TEXT("protected"), TEXT("return"), TEXT("struct"), TEXT("switch"),
				TEXT("true"), TEXT("uint"), TEXT("uint8"), TEXT("uint16"), TEXT("uint32"),
				TEXT("uint64"), TEXT("unresolved_object"), TEXT("void"), TEXT("while"),
				TEXT("fallthrough")};
			for (const TCHAR* Keyword : ActiveKeywords)
			{
				if (Identifier.Equals(Keyword, ESearchCase::CaseSensitive)) return true;
			}
			return false;
		}

		bool IsGenericReferenceParameterDeclaration(
			const FString& Declaration,
			bool bAllowInOutDirection, bool bAllowSdkConstOut = false)
		{
			int32 Index = 0;
			const auto SkipWhitespace = [&]()
			{
				while (Index < Declaration.Len() && IsGenericReferenceWhitespace(Declaration[Index])) ++Index;
			};
			const auto ConsumeIdentifier = [&](FString& OutIdentifier)
			{
				SkipWhitespace();
				if (Index >= Declaration.Len() || !IsGenericReferenceIdentifierStart(Declaration[Index])) return false;
				const int32 Start = Index++;
				while (Index < Declaration.Len() && IsGenericReferenceIdentifierContinue(Declaration[Index])) ++Index;
				OutIdentifier = Declaration.Mid(Start, Index - Start);
				return true;
			};

			SkipWhitespace();
			bool bHasConst = false;
			FString Identifier;
			if (ConsumeIdentifier(Identifier))
			{
				if (Identifier.Equals(TEXT("const"), ESearchCase::CaseSensitive))
				{
					bHasConst = true;
				}
				else
				{
					return false;
				}
			}
			SkipWhitespace();
			if (Index >= Declaration.Len() || Declaration[Index++] != TEXT('?')) return false;
			SkipWhitespace();
			if (Index >= Declaration.Len() || Declaration[Index++] != TEXT('&')) return false;
			SkipWhitespace();
			bool bHasOutDirection = false;
			bool bHasParameterName = false;
			if (ConsumeIdentifier(Identifier))
			{
				if (Identifier.Equals(TEXT("in"), ESearchCase::CaseSensitive))
				{
					// The SDK omits the in modifier from display declarations, but
					// retains it in the full declaration used for parameter indexing.
				}
				else if (Identifier.Equals(TEXT("out"), ESearchCase::CaseSensitive))
				{
					bHasOutDirection = true;
				}
				else if (bAllowInOutDirection
					&& Identifier.Equals(TEXT("inout"), ESearchCase::CaseSensitive))
				{
					// The caller authorizes inout through the SDK parameter flags.
				}
				else
				{
					if (IsActiveAngelScriptKeyword(Identifier)) return false;
					bHasParameterName = true;
				}
			}
			// The locked SDK legitimately reports readonly generic inout
			// references as const ?&inout (flags 7); the declaration-only validator
			// rejects const ?&out unless the actual SDK flags confirm that shape.
			if (bHasConst && bHasOutDirection && !bAllowSdkConstOut) return false;
			if (!bHasParameterName && ConsumeIdentifier(Identifier))
			{
				if (IsActiveAngelScriptKeyword(Identifier)) return false;
				bHasParameterName = true;
			}
			SkipWhitespace();
			return Index == Declaration.Len();
		}

		bool IsGenericWildcardParameter(
			const FString& FunctionDeclaration,
			asUINT ParameterIndex,
			asDWORD ParameterFlags,
			FString* OutParameterToken = nullptr)
		{
			FString ParameterToken;
			if (!TryGetFunctionParameterToken(FunctionDeclaration, ParameterIndex, ParameterToken))
			{
				if (OutParameterToken != nullptr)
				{
					OutParameterToken->Reset();
				}
				return false;
			}
			if (OutParameterToken != nullptr)
			{
				*OutParameterToken = ParameterToken;
			}
			const asDWORD DirectionMask = static_cast<asDWORD>(asTM_INREF | asTM_OUTREF | asTM_INOUTREF);
			const bool bAllowInOutDirection =
				(ParameterFlags & DirectionMask) == static_cast<asDWORD>(asTM_INOUTREF);
			// Metadata observation only: the SDK can expose const ?&out (flags 6).
			// It remains ABI-unproven and is never promoted to a known callable type.
			const bool bSdkConstOut = ParameterFlags == static_cast<asDWORD>(asTM_OUTREF | asTM_CONST);
			return IsGenericReferenceParameterDeclaration(ParameterToken, bAllowInOutDirection, bSdkConstOut);
		}

		bool ExtractCallableType(
			asIScriptEngine* Engine,
			int TypeId,
			asDWORD Flags,
			FApiCallableType& OutType,
			FString* Failure = nullptr)
		{
			if (Engine == nullptr)
			{
				SetCallableExtractionFailure(Failure, TEXT("engine was unavailable"));
				return false;
			}
			if (TypeId < 0)
			{
				SetCallableExtractionFailure(Failure,
					FString::Printf(TEXT("type id was negative: type_id=%d"), TypeId));
				return false;
			}
			const char* Declaration = Engine->GetTypeDeclaration(TypeId, true);
			if (Declaration == nullptr)
			{
				SetCallableExtractionFailure(Failure,
					FString::Printf(TEXT("GetTypeDeclaration returned null: type_id=%d"), TypeId));
				return false;
			}
			const FString TypeDeclaration = FromAnsi(Declaration);
			if (!IsValidCallableDeclaration(TypeDeclaration))
			{
				SetCallableExtractionFailure(Failure,
					FString::Printf(TEXT("GetTypeDeclaration returned an invalid declaration: type_id=%d declaration=\"%s\""),
						TypeId, *TypeDeclaration));
				return false;
			}
			OutType.Declaration = TypeDeclaration;
			OutType.TypeId = static_cast<int32>(TypeId);
			OutType.Flags = static_cast<uint32>(Flags);
			OutType.Knownness = EApiCallableTypeKnownness::Known;
			OutType.Reason = EApiCallableTypeReason::None;
			return true;
		}

		bool ExtractCallableMetadata(
			asIScriptFunction* Function,
			asIScriptEngine* Engine,
			FApiCallableMetadata& OutMetadata,
			FString* Failure = nullptr)
		{
			if (Function == nullptr || Engine == nullptr)
			{
				SetCallableExtractionFailure(Failure, TEXT("function or engine was unavailable"));
				return false;
			}
			const char* RawDeclaration = Function->GetDeclaration(true, true, false, false);
			if (RawDeclaration == nullptr)
			{
				SetCallableExtractionFailure(Failure, TEXT("function raw declaration was unavailable"));
				return false;
			}
			const FString RawFunctionDeclaration = FromAnsi(RawDeclaration);

			FApiCallableMetadata Metadata;
			asDWORD ReturnFlags = 0;
			const int ReturnTypeId = Function->GetReturnTypeId(&ReturnFlags);
			if (ReturnTypeId < 0)
			{
				SetCallableExtractionFailure(Failure,
					FString::Printf(TEXT("return: GetReturnTypeId returned a negative type id: type_id=%d"), ReturnTypeId));
				return false;
			}
			FString TypeFailure;
			if (!ExtractCallableType(Engine, ReturnTypeId, ReturnFlags, Metadata.ReturnType, &TypeFailure))
			{
				SetCallableExtractionFailure(Failure, TEXT("return: ") + TypeFailure);
				return false;
			}

			const asUINT ParameterCount = Function->GetParamCount();
			if (ParameterCount > static_cast<asUINT>(MAX_int32))
			{
				SetCallableExtractionFailure(Failure,
					FString::Printf(TEXT("parameter count exceeded the value snapshot bound: count=%u maximum=%d"),
						ParameterCount, MAX_int32));
				return false;
			}
			Metadata.Parameters.Reserve(static_cast<int32>(ParameterCount));
			for (asUINT Index = 0; Index < ParameterCount; ++Index)
			{
				int ParameterTypeId = INDEX_NONE;
				asDWORD ParameterFlags = 0;
				const int ParameterStatus = Function->GetParam(Index, &ParameterTypeId, &ParameterFlags, nullptr, nullptr);
				if (ParameterStatus != asSUCCESS)
				{
					SetCallableExtractionFailure(Failure,
						FString::Printf(TEXT("parameter[%u]: GetParam returned status=%d, expected=%d, type_id=%d"),
							Index, ParameterStatus, asSUCCESS, ParameterTypeId));
					return false;
				}
				if (ParameterTypeId < 0)
				{
					FString ParameterToken;
					const bool bGenericWildcard = IsGenericWildcardParameter(
						RawFunctionDeclaration, Index, ParameterFlags, &ParameterToken);
					if (ParameterTypeId != INDEX_NONE
						|| !bGenericWildcard)
					{
						SetCallableExtractionFailure(Failure,
							FString::Printf(TEXT("parameter[%u]: GetParam returned an unclassified negative type id: type_id=%d flags=%u raw_declaration=\"%s\" parameter_token=\"%s\""),
								Index, ParameterTypeId, static_cast<uint32>(ParameterFlags),
								*RawFunctionDeclaration, *ParameterToken));
						return false;
					}
					FApiCallableType GenericParameter;
					GenericParameter.Declaration = TEXT("?");
					GenericParameter.TypeId = static_cast<int32>(ParameterTypeId);
					GenericParameter.Flags = static_cast<uint32>(ParameterFlags);
					GenericParameter.Knownness = EApiCallableTypeKnownness::Unknown;
					GenericParameter.Reason = EApiCallableTypeReason::GenericReferenceAbiUnproven;
					Metadata.Parameters.Add(MoveTemp(GenericParameter));
					continue;
				}
				FApiCallableType Parameter;
				TypeFailure.Reset();
				if (!ExtractCallableType(Engine, ParameterTypeId, ParameterFlags, Parameter, &TypeFailure))
				{
					SetCallableExtractionFailure(Failure,
						FString::Printf(TEXT("parameter[%u]: %s"), Index, *TypeFailure));
					return false;
				}
				Metadata.Parameters.Add(MoveTemp(Parameter));
			}

			Metadata.bReadOnly = Function->IsReadOnly();
			Metadata.bFinal = Function->IsFinal();
			Metadata.bOverride = Function->IsOverride();
			Metadata.bShared = Function->IsShared();
			Metadata.bProperty = Function->IsProperty();
			OutMetadata = MoveTemp(Metadata);
			return true;
		}

		struct FDirectNativePropertyBind
		{
			FString PropertyName;
			FString Declaration;
			FString UnrealPath;
		};
		using FDirectNativePropertyOwnerKey = TPair<FString, FString>;
		static TMap<FDirectNativePropertyOwnerKey, TArray<FDirectNativePropertyBind>> GCachedDirectNativeProperties;

		static void CaptureDirectNativePropertiesFromDatabase(
			const FAngelscriptBindDatabase& Database,
			TMap<FDirectNativePropertyOwnerKey, TArray<FDirectNativePropertyBind>>& OutRecords)
		{
			auto Capture = [&](const auto& Records)
			{
				for (const auto& Record : Records)
				{
					TArray<FDirectNativePropertyBind>* Dest = nullptr;
					for (const FAngelscriptPropertyBind& Property : Record.Properties)
					{
						if (Property.Declaration.IsEmpty() || Property.PropertyName.IsEmpty()
							|| Property.bGeneratedGetter || Property.bGeneratedSetter
							|| Property.bGeneratedHandle || Property.bGeneratedUnresolvedObject)
						{
							continue;
						}
						if (Dest == nullptr)
						{
							Dest = &OutRecords.FindOrAdd(FDirectNativePropertyOwnerKey(Record.UnrealPath, Record.TypeName));
						}
						Dest->Add({ Property.PropertyName, Property.Declaration, Property.UnrealPath });
					}
				}
			};
			Capture(Database.Classes);
			Capture(Database.Structs);
		}

		AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_CaptureDirectNativePropertiesForMcp(
			static_cast<int32>(FAngelscriptBinds::EOrder::Late) + 10000,
			[]()
			{
				GCachedDirectNativeProperties.Reset();
				CaptureDirectNativePropertiesFromDatabase(FAngelscriptBindDatabase::Get(), GCachedDirectNativeProperties);
			});

		class FSnapshotBuilder final
		{
			using FBlueprintWritablePropertyKey = TPair<asITypeInfo*, FString>;
			using FBlueprintWritablePropertyMap = TMap<FBlueprintWritablePropertyKey, bool>;
			using FNativePropertyOwnerKey = FDirectNativePropertyOwnerKey;
			TMap<FNativePropertyOwnerKey, TArray<FDirectNativePropertyBind>> NativePropertyRecords;

		public:
			explicit FSnapshotBuilder(asIScriptEngine* InEngine, const FAngelscriptManager& InManager, FString InNamespace = FString())
				: NamespaceFilter(MoveTemp(InNamespace))
				, Engine(InEngine)
				, Manager(InManager)
			{
				Snapshot.Boundaries.Add({
					TEXT("public-sdk-internal-generated"),
					TEXT("AngelScript internal generated implementation details are not enumerable through the public SDK and are reported as an explicit boundary.")});
				Snapshot.Boundaries.Add({
					TEXT("public-sdk-source-locations"),
					TEXT("The public SDK does not expose a portable source location for every final runtime symbol; this provider does not infer one.")});
			}

			bool Build()
			{
				Snapshot.bApiTiersEnabled = ApiTierPolicy.IsEnabled();
				if (Engine == nullptr)
				{
					Fail(TEXT("AngelScript engine is unavailable"));
					return false;
				}
				FBlueprintWritablePropertyMap BlueprintWritableProperties;
				CollectBlueprintPropertyClassifications(BlueprintWritableProperties);
				const FAngelscriptBindDatabase& Database = FAngelscriptBindDatabase::Get();
				CaptureDirectNativePropertiesFromDatabase(Database, NativePropertyRecords);
				if (NativePropertyRecords.IsEmpty() && !GCachedDirectNativeProperties.IsEmpty())
				{
					NativePropertyRecords = GCachedDirectNativeProperties;
				}


				for (asUINT Index = 0; Index < Engine->GetGlobalFunctionCount() && !bObservationLimitReached; ++Index)
				{
					AppendFunction(Engine->GetGlobalFunctionByIndex(Index), GetFunctionOrigin(Engine->GetGlobalFunctionByIndex(Index)), EApiSymbolKind::GlobalFunction, FString(), FString());
				}
				for (asUINT Index = 0; Index < Engine->GetGlobalPropertyCount() && !bObservationLimitReached; ++Index)
				{
					AppendEngineGlobalProperty(Index);
				}
				for (asUINT Index = 0; Index < Engine->GetObjectTypeCount() && !bObservationLimitReached; ++Index)
				{
					asITypeInfo* Type = Engine->GetObjectTypeByIndex(Index);
					AppendType(Type, GetTypeOrigin(Type), EApiSymbolKind::Type, GetTypeModuleName(Type), BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Engine->GetEnumCount() && !bObservationLimitReached; ++Index)
				{
					asITypeInfo* Type = Engine->GetEnumByIndex(Index);
					AppendType(Type, GetTypeOrigin(Type), EApiSymbolKind::Enum, GetTypeModuleName(Type), BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Engine->GetFuncdefCount() && !bObservationLimitReached; ++Index)
				{
					asITypeInfo* Type = Engine->GetFuncdefByIndex(Index);
					AppendType(Type, GetTypeOrigin(Type), EApiSymbolKind::Funcdef, GetTypeModuleName(Type), BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Engine->GetTypedefCount() && !bObservationLimitReached; ++Index)
				{
					asITypeInfo* Type = Engine->GetTypedefByIndex(Index);
					AppendType(Type, GetTypeOrigin(Type), EApiSymbolKind::Typedef, GetTypeModuleName(Type), BlueprintWritableProperties);
				}
				for (const TSharedRef<FAngelscriptModuleDesc>& Module : Manager.GetActiveModules())
				{
					if (bObservationLimitReached) break;
					if (Module->ScriptModule == nullptr) continue;
					AppendScriptModule(Engine->GetModule(TCHAR_TO_ANSI(*Module->ModuleName), asGM_ONLY_IF_EXISTS), BlueprintWritableProperties);
				}

				Snapshot.Symbols.Sort([](const FApiSymbol& Left, const FApiSymbol& Right)
				{
					return Left.Id < Right.Id;
				});
				Snapshot.Counts.CanonicalSymbols = Snapshot.Symbols.Num();
				Snapshot.Counts.IndexedSymbols = Snapshot.Symbols.Num();
				Snapshot.SnapshotId = BuildApiSnapshotId(Snapshot);
				if (bComplete && (!Snapshot.Counts.IsConserved() || !HasClassifiedSnapshotMetadata(Snapshot)))
				{
					Failure = TEXT("A committed catalog symbol did not have classified public SDK metadata");
					bComplete = false;
				}
				Snapshot.bReady = bComplete;
				Snapshot.Diagnostic = bComplete
					? TEXT("Catalog was collected from final public AngelScript SDK registries")
					: Failure;
				return Snapshot.bReady;
			}

			FApiCatalogSnapshot TakeSnapshot()
			{
				return MoveTemp(Snapshot);
			}

		private:
			void CollectBlueprintPropertyClassifications(FBlueprintWritablePropertyMap& OutClassifications)
			{
				for (const TSharedRef<FAngelscriptModuleDesc>& Module : Manager.GetActiveModules())
				{
					for (const TSharedRef<FAngelscriptClassDesc>& Class : Module->Classes)
					{
						if (Class->ScriptType == nullptr)
						{
							continue;
						}
						for (const TSharedRef<FAngelscriptPropertyDesc>& Property : Class->Properties)
						{
							OutClassifications.Add(
								FBlueprintWritablePropertyKey(Class->ScriptType, Property->PropertyName),
								Property->bBlueprintWritable);
						}
					}
				}
			}

			void Fail(const FString& Message)
			{
				if (bComplete)
				{
					Failure = Message;
				}
				bComplete = false;
			}

			void Observe(FApiSymbol&& Symbol)
			{
				if (!NamespaceFilter.IsEmpty() && Snapshot.Counts.CppObserved + Snapshot.Counts.AsObserved >= MaxApiCatalogObservations)
				{ Fail(TEXT("public SDK catalog exceeded the bounded plugin observation budget")); bObservationLimitReached = true; return; }
				if (!HasValidSymbolMetadata(Symbol))
				{
					Fail(IsApiCallableKind(Symbol.Kind)
						? TEXT("A callable symbol was observed without classified public SDK metadata")
						: TEXT("A non-callable symbol carried callable metadata"));
					return;
				}
				if (Snapshot.bApiTiersEnabled && Symbol.Tags.IsEmpty())
				{
					Symbol.Tags.Add(TEXT("unclassified"));
				}
				Symbol.Id = BuildStableSymbolId(Symbol);
				if (Symbol.Origin == EApiOrigin::Cpp)
				{
					++Snapshot.Counts.CppObserved;
				}
				else
				{
					++Snapshot.Counts.AsObserved;
				}
				const int32* ExistingIndex = ObservedIndices.Find(Symbol.Id);
				if (ExistingIndex != nullptr)
				{
					if (!AreApiSymbolValuesEqual(Snapshot.Symbols[*ExistingIndex], Symbol))
					{
						UE_LOG(LogTemp, Warning, TEXT("MCP_CATALOG_COLLISION id=%s; existing={%s}; incoming={%s}"),
							*Symbol.Id, *MakeSymbolValueCanonical(Snapshot.Symbols[*ExistingIndex]),
							*MakeSymbolValueCanonical(Symbol));
						Fail(FString::Printf(TEXT("Public SDK emitted colliding stable symbol ids with different immutable values: id=%s; existing={%s}; incoming={%s}"),
							*Symbol.Id, *MakeSymbolValueCanonical(Snapshot.Symbols[*ExistingIndex]),
							*MakeSymbolValueCanonical(Symbol)));
						return;
					}
					++Snapshot.Counts.DuplicateObservations;
					return;
				}
				ObservedIndices.Add(Symbol.Id, Snapshot.Symbols.Num());
				Snapshot.Symbols.Add(MoveTemp(Symbol));
			}

			void AppendFunction(
				asIScriptFunction* Function,
				EApiOrigin Origin,
				EApiSymbolKind Kind,
				const FString& Owner,
				const FString& ExplicitModule)
			{
				if (!NamespaceFilter.IsEmpty() && Function && FromAnsi(Function->GetNamespace()) != NamespaceFilter) return;
				if (Function == nullptr)
				{
					Fail(TEXT("A public SDK function enumeration entry was null"));
					return;
				}
				FApiSymbol Symbol;
				Symbol.Origin = Origin;
				Symbol.Kind = Kind;
				Symbol.Module = ExplicitModule.IsEmpty() ? FromAnsi(Function->GetModuleName()) : ExplicitModule;
				Symbol.Owner = Owner;
				Symbol.Namespace = FromAnsi(Function->GetNamespace());
				Symbol.Name = FromAnsi(Function->GetName());
				const char* Declaration = Function->GetDeclaration(true, true, false, true);
				if (Declaration == nullptr)
				{
					Fail(TEXT("A public SDK function declaration was null"));
					return;
				}
				Symbol.Declaration = FromAnsi(Declaration);
				if (!IsValidCallableDeclaration(Symbol.Declaration))
				{
					Fail(FString::Printf(TEXT("A public SDK function declaration was invalid: declaration=\"%s\""),
						*Symbol.Declaration));
					return;
				}
				FApiCallableMetadata CallableMetadata;
				FString CallableFailure;
				if (!ExtractCallableMetadata(Function, Engine, CallableMetadata, &CallableFailure))
				{
					Fail(FString::Printf(TEXT("A public SDK function callable shape could not be extracted: declaration=\"%s\"; %s"),
						*Symbol.Declaration, *CallableFailure));
					return;
				}
				Symbol.CallableMetadata = MoveTemp(CallableMetadata);
				Symbol.bAvailable = !Function->IsPrivate() && !Function->IsProtected();
				UFunction* CurrentReflection = Origin == EApiOrigin::Cpp
					? FAngelscriptDocs::LookupAngelscriptFunction(Function->GetId()) : nullptr;
				const bool bFunction = Kind == EApiSymbolKind::Method || Kind == EApiSymbolKind::GlobalFunction;
				bool bDynamic = false;
				if (bFunction && Origin == EApiOrigin::Cpp && TryGetCppFunctionIdentity(Function, Symbol.CppFunctionId, bDynamic))
				{
					Symbol.CppRegistration = bDynamic ? TEXT("autobind-dynamic") : TEXT("autobind-static");
				}
				else if (bFunction && IsValid(CurrentReflection) && CurrentReflection->HasAnyFunctionFlags(FUNC_Native)
					&& CurrentReflection->GetOutermost()->GetName().StartsWith(TEXT("/Script/")))
				{
					// UHT identifies reflected functions by owner and name, independently of the AS alias.
					Symbol.CppFunctionId = CurrentReflection->GetPathName();
					Symbol.CppRegistration = TEXT("reflection");
				}
				const FString NativeFunctionKey = Owner + TEXT("|") + Symbol.Declaration;
				UFunction* ReflectedFunction = ResolveNativeIdentity<UFunction>(NativeFunctionKey, [&]()
				{
					return CurrentReflection;
				});
				if (ReflectedFunction != nullptr)
				{
					Symbol.NativeReflectionPath = ReflectedFunction->GetPathName();
					Symbol.DeclaringModule = ReflectedFunction->GetOutermost()->GetName();
					Symbol.DeclaringModule.RemoveFromStart(TEXT("/Script/"));
					Symbol.Registered = true;
					Symbol.RegistrationSource = TEXT("reflection");
				}
				if (Origin == EApiOrigin::Cpp)
				{
					SetRuntimeDocumentation(Symbol, FAngelscriptDocs::GetUnrealDocumentation(Function->GetId()));
				}
				ApiTierPolicy.Apply(Symbol, ERegistrationObjectKind::Function,
					Function->GetId(), ReflectedFunction != nullptr);
				Observe(MoveTemp(Symbol));
			}

			void AppendEngineGlobalProperty(asUINT Index)
			{
				if (!NamespaceFilter.IsEmpty()) { const char* Scope = nullptr; Engine->GetGlobalPropertyByIndex(Index, nullptr, &Scope); if (FromAnsi(Scope) != NamespaceFilter) return; }
				const char* Name = nullptr;
				const char* Namespace = nullptr;
				int TypeId = -1;
				bool bIsConst = false;
				const int32 PropertyResult = Engine->GetGlobalPropertyByIndex(Index, &Name, &Namespace, &TypeId, &bIsConst);
				if (PropertyResult < 0)
				{
					Fail(TEXT("A public SDK global property enumeration entry could not be read"));
					return;
				}
				FApiSymbol Symbol;
				Symbol.Origin = EApiOrigin::Cpp;
				Symbol.Kind = EApiSymbolKind::GlobalProperty;
				Symbol.Namespace = FromAnsi(Namespace);
				Symbol.Name = FromAnsi(Name);
				const char* TypeDeclaration = TypeId >= 0 ? Engine->GetTypeDeclaration(TypeId, true) : nullptr;
				if (TypeDeclaration == nullptr || !IsValidCallableDeclaration(FromAnsi(TypeDeclaration)))
				{
					Fail(FString::Printf(TEXT("A public SDK global property type declaration was null or invalid: type_id=%d"), TypeId));
					return;
				}
				const FString Type = FromAnsi(TypeDeclaration);
				Symbol.Declaration = FString(bIsConst ? TEXT("const ") : TEXT("")) + Type + TEXT(" ") + Symbol.Name;
				int32 PropertyId = -1;
				if (!AngelscriptCoreExtensionPoints::TryGetRegisteredGlobalPropertyId(Engine, Index, PropertyId))
				{
					Fail(TEXT("A registered global property id could not be read"));
					return;
				}
				SetRuntimeDocumentation(Symbol,
					FAngelscriptDocs::GetDocumentationForGlobalVariable(PropertyId));
				ApiTierPolicy.Apply(Symbol, ERegistrationObjectKind::GlobalProperty,
					static_cast<int32>(Index), false);
				Observe(MoveTemp(Symbol));
			}

			void AppendType(
				asITypeInfo* Type,
				EApiOrigin Origin,
				EApiSymbolKind Kind,
				const FString& ExplicitModule,
				const FBlueprintWritablePropertyMap& BlueprintWritableProperties)
			{
				if (!NamespaceFilter.IsEmpty() && Type && FromAnsi(Type->GetNamespace()) != NamespaceFilter) return;
				if (Type == nullptr)
				{
					Fail(TEXT("A public SDK type enumeration entry was null"));
					return;
				}
				if (Kind == EApiSymbolKind::Type && (Type->GetFlags() & asOBJ_SCRIPT_OBJECT) != 0)
				{
					if (UASClass* ScriptClass = Cast<UASClass>(FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId()).GetClass()))
					{
						if (ScriptClass->ScriptTypePtr != Type
							|| ScriptClass->HasAnyClassFlags(CLASS_Hidden | CLASS_NewerVersionExists))
						{
							return;
						}
					}
				}
				const FString QualifiedName = GetQualifiedTypeName(Type);
				const FString Module = ExplicitModule.IsEmpty() ? GetTypeModuleName(Type) : ExplicitModule;
				FApiSymbol Symbol;
				Symbol.Origin = Origin;
				Symbol.Kind = Kind;
				Symbol.Module = Module;
				Symbol.Namespace = FromAnsi(Type->GetNamespace());
				Symbol.Name = FromAnsi(Type->GetName());
				Symbol.Declaration = GetTypeDeclaration(Engine, Type);
				if (Origin == EApiOrigin::Cpp && Kind == EApiSymbolKind::Type)
					Symbol.ScriptTemplateArity = (Type->GetFlags() & asOBJ_TEMPLATE) != 0
						? static_cast<int32>(Type->GetSubTypeCount()) : 0;
				if (Kind == EApiSymbolKind::Funcdef || Kind == EApiSymbolKind::ChildFuncdef)
				{
					asIScriptFunction* Signature = Type->GetFuncdefSignature();
					if (Signature == nullptr)
					{
						Fail(TEXT("A public SDK funcdef signature was null"));
						return;
					}
					const char* SignatureDeclaration = Signature->GetDeclaration(true, true, false, true);
					if (SignatureDeclaration == nullptr)
					{
						Fail(TEXT("A public SDK funcdef signature declaration was null"));
						return;
					}
					Symbol.Declaration = FromAnsi(SignatureDeclaration);
					if (!IsValidCallableDeclaration(Symbol.Declaration))
					{
						Fail(FString::Printf(TEXT("A public SDK funcdef signature declaration was invalid: declaration=\"%s\""),
							*Symbol.Declaration));
						return;
					}
					FApiCallableMetadata CallableMetadata;
					FString CallableFailure;
					if (!ExtractCallableMetadata(Signature, Engine, CallableMetadata, &CallableFailure))
					{
						Fail(FString::Printf(TEXT("A public SDK funcdef callable shape could not be extracted: declaration=\"%s\"; %s"),
							*Symbol.Declaration, *CallableFailure));
						return;
					}
					Symbol.CallableMetadata = MoveTemp(CallableMetadata);
				}
				if (Origin == EApiOrigin::Cpp)
				{
					SetRuntimeDocumentation(Symbol,
						FAngelscriptDocs::GetUnrealDocumentationForType(Type->GetTypeId()));
				}
				if (Origin == EApiOrigin::Cpp && Kind == EApiSymbolKind::Type
					&& (Type->GetFlags() & asOBJ_SCRIPT_OBJECT) == 0)
				{
					const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId());
					const FString NativeTypeKey = Module + TEXT("|") + QualifiedName;
					UStruct* NativeType = ResolveNativeIdentity<UStruct>(NativeTypeKey, [&]() -> UStruct*
					{
						UClass* NativeClass = Usage.GetClass();
						return NativeClass != nullptr ? static_cast<UStruct*>(NativeClass)
							: Cast<UScriptStruct>(Usage.GetUnrealStruct());
					});
					if (NativeType != nullptr && NativeType->GetOutermost()->GetName().StartsWith(TEXT("/Script/")))
					{
						Symbol.NativeReflectionPath = NativeType->GetPathName();
						UClass* NativeClass = Cast<UClass>(NativeType);
						Symbol.NativeReflectionKind = NativeClass != nullptr
							? (NativeClass->HasAnyClassFlags(CLASS_Interface) ? TEXT("UINTERFACE") : TEXT("UCLASS"))
							: TEXT("USTRUCT");
						Symbol.DeclaringModule = NativeType->GetOutermost()->GetName();
						Symbol.DeclaringModule.RemoveFromStart(TEXT("/Script/"));
						Symbol.Registered = true;
						Symbol.RegistrationSource = TEXT("runtime-native-type");
					}
				}
				ApiTierPolicy.Apply(Symbol, ERegistrationObjectKind::Type,
					Type->GetTypeId(), false);
				Observe(MoveTemp(Symbol));

				for (asUINT Index = 0; Index < Type->GetFactoryCount() && !bObservationLimitReached; ++Index)
				{
					AppendFunction(Type->GetFactoryByIndex(Index), Origin, EApiSymbolKind::Factory, QualifiedName, Module);
				}
				for (asUINT Index = 0; Index < Type->GetMethodCount() && !bObservationLimitReached; ++Index)
				{
					AppendFunction(Type->GetMethodByIndex(Index), Origin, EApiSymbolKind::Method, QualifiedName, Module);
				}
				for (asUINT Index = 0; Index < Type->GetBehaviourCount() && !bObservationLimitReached; ++Index)
				{
					asEBehaviours Behaviour = asBEHAVE_CONSTRUCT;
					AppendFunction(Type->GetBehaviourByIndex(Index, &Behaviour), Origin, EApiSymbolKind::Behaviour, QualifiedName, Module);
				}
				for (asUINT Index = 0; Index < Type->GetPropertyCount() && !bObservationLimitReached; ++Index)
				{
					AppendTypeProperty(Type, Origin, QualifiedName, Module, Index, BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Type->GetChildFuncdefCount() && !bObservationLimitReached; ++Index)
				{
					asITypeInfo* Child = Type->GetChildFuncdef(Index);
					AppendType(Child, Origin, EApiSymbolKind::ChildFuncdef, Module, BlueprintWritableProperties);
				}
				if (Kind == EApiSymbolKind::Enum)
				{
					AppendEnumValues(Type, Origin, QualifiedName, Module);
				}
			}

			void SetNativePropertyIdentity(FApiSymbol& Symbol, asITypeInfo* Type, asUINT Index, int Offset)
			{
				if (Symbol.Origin != EApiOrigin::Cpp || (Type->GetFlags() & asOBJ_SCRIPT_OBJECT) != 0) return;
				const FAngelscriptTypeUsage Usage = FAngelscriptTypeUsage::FromTypeId(Type->GetTypeId());
				const FString NativeTypeKey = GetTypeModuleName(Type) + TEXT("|") + GetQualifiedTypeName(Type);
				UStruct* NativeType = ResolveNativeIdentity<UStruct>(NativeTypeKey, [&]() -> UStruct*
				{
					UClass* NativeClass = Usage.GetClass();
					return NativeClass != nullptr ? static_cast<UStruct*>(NativeClass)
						: Cast<UScriptStruct>(Usage.GetUnrealStruct());
				});
				if (NativeType == nullptr || !NativeType->GetOutermost()->GetName().StartsWith(TEXT("/Script/"))) return;

				// These public producer records pair the actual native member with the declaration
				// passed to Binds.Property. Names/offsets alone do not establish this relationship.
				const FString Declaration = FromAnsi(Type->GetPropertyDeclaration(Index, false));
				const auto* Records = NativePropertyRecords.Find(FNativePropertyOwnerKey(NativeType->GetPathName(), GetQualifiedTypeName(Type)));
				if (Records == nullptr) return;
				const FDirectNativePropertyBind* Match = nullptr;
				int32 MatchCount = 0;
				for (const FDirectNativePropertyBind& Property : *Records)
				{
					// Accessors and custom BindProperty records do not identify a direct AS property.
					if (Property.PropertyName != Symbol.Name || Property.Declaration != Declaration) continue;
					Match = &Property;
					++MatchCount;
				}
				if (MatchCount != 1) return;

				FProperty* NativeProperty = nullptr;
				int32 NativeMatchCount = 0;
				for (TFieldIterator<FProperty> It(NativeType, EFieldIterationFlags::IncludeDeprecated); It; ++It)
				{
					if (It->GetName() == Match->UnrealPath)
					{
						NativeProperty = *It;
						++NativeMatchCount;
					}
				}
				if (NativeMatchCount != 1 || NativeProperty->GetOffset_ForUFunction() != Offset
					|| NativeProperty->HasAnyPropertyFlags(CPF_EditorOnly)) return;
				UStruct* DeclaringType = NativeProperty->GetOwnerStruct();
				if (DeclaringType == nullptr || !DeclaringType->GetOutermost()->GetName().StartsWith(TEXT("/Script/"))) return;
				Symbol.NativeReflectionPath = NativeProperty->GetPathName();
				Symbol.NativeReflectionKind = TEXT("UPROPERTY");
				Symbol.DeclaringModule = DeclaringType->GetOutermost()->GetName();
				Symbol.DeclaringModule.RemoveFromStart(TEXT("/Script/"));
				Symbol.Registered = true;
				Symbol.RegistrationSource = TEXT("runtime-native-property");
			}

			void AppendTypeProperty(
				asITypeInfo* Type,
				EApiOrigin Origin,
				const FString& Owner,
				const FString& Module,
				asUINT Index,
				const FBlueprintWritablePropertyMap& BlueprintWritableProperties)
			{
				const char* Name = nullptr;
				int TypeId = -1;
				bool bPrivate = false;
				bool bProtected = false;
				bool bIsReference = false;
				asDWORD AccessMask = 0;
				int Offset = 0;
				if (Type->GetProperty(Index, &Name, &TypeId, &bPrivate, &bProtected, &Offset,
					&bIsReference, &AccessMask) < 0)
				{
					Fail(TEXT("A public SDK type property enumeration entry could not be read"));
					return;
				}
				if (bPrivate && bProtected)
				{
					Fail(TEXT("A public SDK type property reported conflicting visibility flags"));
					return;
				}
				FApiSymbol Symbol;
				Symbol.Origin = Origin;
				Symbol.Kind = EApiSymbolKind::Property;
				Symbol.Module = Module;
				Symbol.Owner = Owner;
				Symbol.Name = FromAnsi(Name);
				Symbol.Declaration = FromAnsi(Type->GetPropertyDeclaration(Index, true));
				FApiPropertyMetadata Metadata;
				Metadata.Visibility = bPrivate ? EApiPropertyVisibility::Private
					: (bProtected ? EApiPropertyVisibility::Protected : EApiPropertyVisibility::Public);
				Metadata.bInherited = Type->IsPropertyInherited(Index);
				Metadata.bReference = bIsReference;
				Metadata.AccessMask = static_cast<uint32>(AccessMask);
				Metadata.bReadable = !bPrivate && !bProtected;
				if (Origin == EApiOrigin::As && !Metadata.bInherited)
				{
					const bool* bBlueprintWritable = BlueprintWritableProperties.Find(
						FBlueprintWritablePropertyKey(Type, Symbol.Name));
					if (bBlueprintWritable != nullptr)
					{
						Metadata.BlueprintWritability = *bBlueprintWritable
							? EApiBlueprintWritability::Writable
							: EApiBlueprintWritability::NotWritable;
					}
				}
				else if (Origin == EApiOrigin::As && Metadata.bInherited)
				{
					// Inherited SDK properties are not direct descriptor properties; preserve unavailable
					// instead of guessing through a possibly incorrect derived-class lookup.
					Metadata.BlueprintWritability = EApiBlueprintWritability::Unavailable;
				}
				Metadata.Writability = EApiPropertyWritability::Unknown;
				Symbol.PropertyMetadata = Metadata;
				SetNativePropertyIdentity(Symbol, Type, Index, Offset);
				Symbol.bAvailable = Metadata.bReadable;
				ApiTierPolicy.Apply(Symbol, ERegistrationObjectKind::Property,
					Type->GetTypeId(), false, Symbol.Name);
				if (Origin == EApiOrigin::Cpp)
				{
					SetRuntimeDocumentation(Symbol,
						FAngelscriptDocs::GetUnrealDocumentationForProperty(Type->GetTypeId(), Offset));
				}
				Observe(MoveTemp(Symbol));
			}

			void AppendEnumValues(
				asITypeInfo* Type,
				EApiOrigin Origin,
				const FString& Owner,
				const FString& Module)
			{
				for (asUINT Index = 0; Index < Type->GetEnumValueCount() && !bObservationLimitReached; ++Index)
				{
					int Value = 0;
					const char* Name = Type->GetEnumValueByIndex(Index, &Value);
					if (Name == nullptr)
					{
						Fail(TEXT("A public SDK enum value enumeration entry was null"));
						continue;
					}
					FApiSymbol Symbol;
					Symbol.Origin = Origin;
					Symbol.Kind = EApiSymbolKind::EnumValue;
					Symbol.Module = Module;
					Symbol.Owner = Owner;
					Symbol.Name = FromAnsi(Name);
					Symbol.Declaration = FString::Printf(TEXT("%s = %d"), *Symbol.Name, Value);
					ApiTierPolicy.Apply(Symbol, ERegistrationObjectKind::Type,
						Type->GetTypeId(), false);
					Observe(MoveTemp(Symbol));
				}
			}

			void AppendScriptModule(
				asIScriptModule* Module,
				const FBlueprintWritablePropertyMap& BlueprintWritableProperties)
			{
				if (Module == nullptr)
				{
					Fail(TEXT("A public SDK script module enumeration entry was null"));
					return;
				}
				const FString ModuleName = FromAnsi(Module->GetName());
				for (asUINT Index = 0; Index < Module->GetFunctionCount() && !bObservationLimitReached; ++Index)
				{
					AppendFunction(Module->GetFunctionByIndex(Index), EApiOrigin::As, EApiSymbolKind::GlobalFunction, FString(), ModuleName);
				}
				for (asUINT Index = 0; Index < Module->GetGlobalVarCount() && !bObservationLimitReached; ++Index)
				{
					AppendScriptGlobalProperty(Module, ModuleName, Index);
				}
				for (asUINT Index = 0; Index < Module->GetObjectTypeCount() && !bObservationLimitReached; ++Index)
				{
					AppendType(Module->GetObjectTypeByIndex(Index), EApiOrigin::As, EApiSymbolKind::Type, ModuleName, BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Module->GetEnumCount() && !bObservationLimitReached; ++Index)
				{
					AppendType(Module->GetEnumByIndex(Index), EApiOrigin::As, EApiSymbolKind::Enum, ModuleName, BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Module->GetTypedefCount() && !bObservationLimitReached; ++Index)
				{
					AppendType(Module->GetTypedefByIndex(Index), EApiOrigin::As, EApiSymbolKind::Typedef, ModuleName, BlueprintWritableProperties);
				}
				for (asUINT Index = 0; Index < Module->GetImportedFunctionCount() && !bObservationLimitReached; ++Index)
				{
					const char* Declaration = Module->GetImportedFunctionDeclaration(Index);
					const char* SourceModule = Module->GetImportedFunctionSourceModule(Index);
					if (Declaration == nullptr || SourceModule == nullptr)
					{
						Fail(TEXT("A public SDK imported function declaration or source module was null"));
						continue;
					}
					const FString SourceModuleName = FromAnsi(SourceModule);
					const FString ImportedDeclaration = FromAnsi(Declaration);
					if (SourceModuleName.IsEmpty())
					{
						Fail(TEXT("A public SDK imported function source module was empty"));
						continue;
					}
					if (!IsValidCallableDeclaration(ImportedDeclaration))
					{
						Fail(FString::Printf(TEXT("A public SDK imported function declaration was invalid: declaration=\"%s\""),
							*ImportedDeclaration));
						continue;
					}
					asIScriptModule* ResolvedSourceModule = Engine->GetModule(SourceModule, asGM_ONLY_IF_EXISTS);
					if (ResolvedSourceModule == nullptr)
					{
						Fail(TEXT("A public SDK imported function source module could not be resolved"));
						continue;
					}
					asIScriptFunction* SourceFunction = ResolvedSourceModule->GetFunctionByDecl(Declaration);
					if (SourceFunction == nullptr || SourceFunction->GetModule() != ResolvedSourceModule)
					{
						Fail(TEXT("A public SDK imported function source declaration could not be resolved conservatively"));
						continue;
					}
					const char* SourceFunctionDeclaration = SourceFunction->GetDeclaration(true, true, false, true);
					if (SourceFunctionDeclaration == nullptr
						|| !IsValidCallableDeclaration(FromAnsi(SourceFunctionDeclaration)))
					{
						Fail(TEXT("A public SDK imported function source declaration was null or invalid"));
						continue;
					}
					FApiCallableMetadata CallableMetadata;
					FString CallableFailure;
					if (!ExtractCallableMetadata(SourceFunction, Engine, CallableMetadata, &CallableFailure))
					{
						Fail(FString::Printf(TEXT("A public SDK imported function callable shape could not be extracted: module=\"%s\" declaration=\"%s\"; %s"),
							*SourceModuleName, *ImportedDeclaration, *CallableFailure));
						continue;
					}
					FApiSymbol Symbol;
					Symbol.Origin = EApiOrigin::As;
					Symbol.Kind = EApiSymbolKind::ImportedFunction;
					Symbol.Module = ModuleName;
					Symbol.Owner = SourceModuleName;
					Symbol.Declaration = ImportedDeclaration;
					Symbol.CallableMetadata = MoveTemp(CallableMetadata);
					Observe(MoveTemp(Symbol));
				}
			}

			void AppendScriptGlobalProperty(asIScriptModule* Module, const FString& ModuleName, asUINT Index)
			{
				if (!NamespaceFilter.IsEmpty()) { const char* Scope = nullptr; Module->GetGlobalVar(Index, nullptr, &Scope); if (FromAnsi(Scope) != NamespaceFilter) return; }
				const char* Name = nullptr;
				const char* Namespace = nullptr;
				int TypeId = -1;
				bool bIsConst = false;
				if (Module->GetGlobalVar(Index, &Name, &Namespace, &TypeId, &bIsConst) < 0)
				{
					Fail(TEXT("A public SDK script global property enumeration entry could not be read"));
					return;
				}
				FApiSymbol Symbol;
				Symbol.Origin = EApiOrigin::As;
				Symbol.Kind = EApiSymbolKind::GlobalProperty;
				Symbol.Module = ModuleName;
				Symbol.Namespace = FromAnsi(Namespace);
				Symbol.Name = FromAnsi(Name);
				Symbol.Declaration = FromAnsi(Module->GetGlobalVarDeclaration(Index, true));
				if (Symbol.Declaration.IsEmpty())
				{
					const char* TypeDeclaration = TypeId >= 0 ? Engine->GetTypeDeclaration(TypeId, true) : nullptr;
					if (TypeDeclaration == nullptr || !IsValidCallableDeclaration(FromAnsi(TypeDeclaration)))
					{
						Fail(FString::Printf(TEXT("A public SDK script global property type declaration was null or invalid: type_id=%d"), TypeId));
						return;
					}
					const FString Type = FromAnsi(TypeDeclaration);
					Symbol.Declaration = FString(bIsConst ? TEXT("const ") : TEXT("")) + Type + TEXT(" ") + Symbol.Name;
				}
				Observe(MoveTemp(Symbol));
			}

			FString NamespaceFilter;
			bool bObservationLimitReached = false;
			asIScriptEngine* Engine = nullptr;
			const FAngelscriptManager& Manager;
			FApiCatalogSnapshot Snapshot;
			FApiTierPolicy ApiTierPolicy;
			TMap<FString, int32> ObservedIndices;
			bool bComplete = true;
			FString Failure;
		};

		bool Matches(const FApiSymbol& Symbol, const FApiQuery& Query)
		{
			if (Query.Origin.IsSet() && Symbol.Origin != Query.Origin.GetValue())
			{
				return false;
			}
			if (Query.Kind.IsSet() && Symbol.Kind != Query.Kind.GetValue())
			{
				return false;
			}
			if (!Query.Module.IsEmpty() && !Symbol.Module.Equals(Query.Module, ESearchCase::IgnoreCase))
			{
				return false;
			}
			if (Query.Text.IsEmpty())
			{
				return true;
			}
			return Symbol.Id.Contains(Query.Text, ESearchCase::IgnoreCase)
				|| Symbol.Owner.Contains(Query.Text, ESearchCase::IgnoreCase)
				|| Symbol.Namespace.Contains(Query.Text, ESearchCase::IgnoreCase)
				|| Symbol.Name.Contains(Query.Text, ESearchCase::IgnoreCase)
				|| Symbol.Declaration.Contains(Query.Text, ESearchCase::IgnoreCase)
				|| Symbol.Documentation.Contains(Query.Text, ESearchCase::IgnoreCase);
		}

		bool MatchesTierAndTags(const FApiSymbol& Symbol, const FApiQuery& Query, bool bApiTiersEnabled)
		{
			if (!bApiTiersEnabled)
			{
				return true;
			}
			const EApiTier RequestedTier = Query.Tier.IsSet() ? Query.Tier.GetValue() : EApiTier::Core;
			if (!Query.bAllTiers && Symbol.Tier != RequestedTier)
			{
				return false;
			}
			for (const FString& RequiredTag : Query.Tags)
			{
				if (!Symbol.Tags.ContainsByPredicate([&](const FString& Tag)
					{ return Tag.Equals(RequiredTag, ESearchCase::IgnoreCase); }))
				{
					return false;
				}
			}
			for (const FString& ExcludedTag : Query.ExcludeTags)
			{
				if (Symbol.Tags.ContainsByPredicate([&](const FString& Tag)
					{ return Tag.Equals(ExcludedTag, ESearchCase::IgnoreCase); }))
				{
					return false;
				}
			}
			return true;
		}
	}

	bool IsApiCallableKind(EApiSymbolKind Kind)
	{
		switch (Kind)
		{
		case EApiSymbolKind::GlobalFunction:
		case EApiSymbolKind::Method:
		case EApiSymbolKind::Factory:
		case EApiSymbolKind::Behaviour:
		case EApiSymbolKind::Funcdef:
		case EApiSymbolKind::ChildFuncdef:
		case EApiSymbolKind::ImportedFunction:
			return true;
		default:
			return false;
		}
	}

	bool IsApiGenericReferenceParameterDeclaration(const FString& Declaration)
	{
		return IsGenericReferenceParameterDeclaration(Declaration, false);
	}

	bool HasCompleteApiCallableMetadata(const FApiSymbol& Symbol)
	{
		return IsApiCallableKind(Symbol.Kind)
			&& IsValidSymbolDeclaration(Symbol)
			&& Symbol.CallableMetadata.IsSet()
			&& IsCompleteCallableMetadata(Symbol.CallableMetadata.GetValue());
	}

	bool HasClassifiedApiCallableMetadata(const FApiSymbol& Symbol)
	{
		return IsApiCallableKind(Symbol.Kind)
			&& IsValidSymbolDeclaration(Symbol)
			&& Symbol.CallableMetadata.IsSet()
			&& IsClassifiedCallableMetadata(Symbol.CallableMetadata.GetValue());
	}

	class FApiCatalogProvider::FState final
	{
	public:
		FCriticalSection Lock;
		FString NamespaceFilter;
		FString StreamId;
		double RefreshMilliseconds = 0.0;
		FApiCatalogSnapshot Current;
		TArray<FApiCatalogSnapshot> SuccessfulHistory;
		bool bRefreshInFlight = false;
		bool bFailureRecordedForRefresh = false;
	#if WITH_DEV_AUTOMATION_TESTS
		FString PersistencePathOverride;
		bool bPersistenceWriteFailureForTesting = false;
		bool bPersistenceMoveFailureForTesting = false;
	#endif
		bool bPersistenceDiagnosticPending = false;
	};

	void FApiCatalogProvider::InitializeState()
	{
		State->StreamId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		State->Current.SnapshotId = TEXT("as-api-snapshot-v4:unavailable");
		State->Current.bApiTiersEnabled = AreApiTiersEnabled();
		State->Current.Diagnostic = TEXT("AngelScript catalog has not completed its first successful collection");
	}

	FString FApiCatalogProvider::GetPersistencePath() const
	{
	#if WITH_DEV_AUTOMATION_TESTS
		if (!State->PersistencePathOverride.IsEmpty())
		{
			return State->PersistencePathOverride;
		}
	#endif
		if (!State->NamespaceFilter.IsEmpty())
		{
			FTCHARToUTF8 Utf8(*State->NamespaceFilter); uint8 Digest[FSHA1::DigestSize];
			FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Digest);
			return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AngelscriptAutoBind/Mcp"),
				TEXT("incremental-") + BytesToHex(Digest, FSHA1::DigestSize).ToLower()
				+ (AreApiTiersEnabled() ? TEXT(".json") : TEXT("-tiers-off.json")));
		}
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AngelscriptAutoBind"), TEXT("Mcp"),
			AreApiTiersEnabled() ? TEXT("history-v3.json") : TEXT("history-v3-tiers-off.json"));
	}

	void FApiCatalogProvider::RecordPersistenceDiagnostic(const FString& Diagnostic)
	{
		State->bPersistenceDiagnosticPending = true;
		State->Current.Diagnostic = BoundPersistenceDiagnostic(Diagnostic);
		if (State->Current.SuccessGeneration != 0)
		{
			++State->Current.FailureGeneration;
			State->Current.bStaleAfterFailedReload = true;
		}
	}

	bool FApiCatalogProvider::PersistCurrentStateLocked(FString& OutFailureReason)
	{
		const FString Path = GetPersistencePath();
		FApiCatalogReadView View;
		View.StreamId = State->StreamId;
		View.RefreshMilliseconds = State->RefreshMilliseconds;
		View.Current = State->Current;
		View.SuccessfulHistory = State->SuccessfulHistory;
		if (!IsReadySuccessfulSnapshot(View.Current)
			|| !HasValidSymbolIds(View.Current)
			|| !HasClassifiedSnapshotMetadata(View.Current)
			|| BuildApiSnapshotId(View.Current) != View.Current.SnapshotId
			|| !HasValidCatalogCounts(View.Current)
			|| !View.Current.Counts.IsConserved()
			|| View.SuccessfulHistory.Num() > MaxApiCatalogHistoryEntries)
		{
			OutFailureReason = TEXT("current-snapshot-validation");
			return false;
		}
		for (int32 Index = 0; Index < View.SuccessfulHistory.Num(); ++Index)
		{
			const FApiCatalogSnapshot& Snapshot = View.SuccessfulHistory[Index];
			if (!IsReadySuccessfulSnapshot(Snapshot)
				|| !HasValidSymbolIds(Snapshot)
				|| !HasClassifiedSnapshotMetadata(Snapshot)
				|| BuildApiSnapshotId(Snapshot) != Snapshot.SnapshotId
				|| !HasValidCatalogCounts(Snapshot)
				|| !Snapshot.Counts.IsConserved()
				|| Snapshot.SnapshotId == View.Current.SnapshotId
				|| Snapshot.SuccessGeneration >= View.Current.SuccessGeneration
				|| (Index > 0 && Snapshot.SuccessGeneration >= View.SuccessfulHistory[Index - 1].SuccessGeneration))
			{
				OutFailureReason = TEXT("history-snapshot-validation");
				return false;
			}
		}
		const FString Directory = FPaths::GetPath(Path);
		if (Path.IsEmpty() || Directory.IsEmpty() || !IFileManager::Get().MakeDirectory(*Directory, true))
		{
			OutFailureReason = TEXT("persistence-directory");
			return false;
		}
	#if WITH_DEV_AUTOMATION_TESTS
		if (State->bPersistenceWriteFailureForTesting)
		{
			OutFailureReason = TEXT("test-write-failure");
			return false;
		}
	#endif
		FString Json;
		if (!SerializePersistedCatalog(View, Json))
		{
			OutFailureReason = TEXT("serialize-current-view");
			return false;
		}
		const FString TemporaryPath = MakePersistenceTemporaryPath(Path);
		if (static_cast<int64>(Json.Len()) * sizeof(TCHAR) > MaxPersistedCatalogBytes)
		{
			OutFailureReason = TEXT("serialized-catalog-exceeds-byte-limit");
			return false;
		}
		if (!FFileHelper::SaveStringToFile(Json, *TemporaryPath))
		{
			DeletePersistenceFile(TemporaryPath);
			OutFailureReason = TEXT("write-temporary-file");
			return false;
		}
		FApiCatalogReadView TemporaryView;
		FString TemporaryDiagnostic;
		if (!TryLoadPersistedView(TemporaryPath, TemporaryView, TemporaryDiagnostic))
		{
			DeletePersistenceFile(TemporaryPath);
			OutFailureReason = TEXT("verify-temporary-file:") + TemporaryDiagnostic;
			return false;
		}
		if (!ArePersistedViewsEqual(TemporaryView, View)
			|| BuildPersistedEnvelopeDigest(TemporaryView) != BuildPersistedEnvelopeDigest(View))
		{
			DeletePersistenceFile(TemporaryPath);
			OutFailureReason = TEXT("verify-temporary-file:value-projection-mismatch");
			return false;
		}
	#if WITH_DEV_AUTOMATION_TESTS
		if (State->bPersistenceMoveFailureForTesting)
		{
			DeletePersistenceFile(TemporaryPath);
			OutFailureReason = TEXT("test-replace-failure");
			return false;
		}
	#endif
		// This is a per-project cache, not cross-process history coordination: the
		// last completed verified full-file replacement wins.
		if (!IFileManager::Get().Move(*Path, *TemporaryPath, true, true))
		{
			DeletePersistenceFile(TemporaryPath);
			OutFailureReason = TEXT("atomic-replace");
			return false;
		}
		if (!DeletePersistenceFile(TemporaryPath))
		{
			OutFailureReason = TEXT("temporary-cleanup");
			return false;
		}
		OutFailureReason.Reset();
		return true;
	}

	bool FApiCatalogProvider::RestorePersistedState()
	{
		const FString Path = GetPersistencePath();
		if (Path.IsEmpty())
		{
			FScopeLock Scope(&State->Lock);
			RecordPersistenceDiagnostic(TEXT("Persisted MCP catalog path is unavailable"));
			return false;
		}
		FApiCatalogReadView LoadedView;
		if (!IFileManager::Get().FileExists(*Path))
		{
			FScopeLock Scope(&State->Lock);
			RecordPersistenceDiagnostic(TEXT("Persisted MCP catalog is not present yet; live collection will be used"));
			State->bPersistenceDiagnosticPending = false;
			return true;
		}
		FString LoadDiagnostic;
		if (!TryLoadPersistedView(Path, LoadedView, LoadDiagnostic))
		{
			const bool bDiscarded = DeletePersistenceFile(Path);
			FScopeLock Scope(&State->Lock);
			const TCHAR* Failure = bDiscarded
				? TEXT("Persisted MCP catalog was discarded because it is malformed, legacy, oversized, or has a mismatched envelope digest")
				: TEXT("Persisted MCP catalog is invalid and could not be discarded; live collection will be used");
			RecordPersistenceDiagnostic(FString::Printf(TEXT("%s; %s"), Failure, *LoadDiagnostic));
			return false;
		}

		FScopeLock Scope(&State->Lock);
		if (!LoadedView.StreamId.IsEmpty()) State->StreamId = LoadedView.StreamId;
		State->Current = MoveTemp(LoadedView.Current);
		State->Current.FailureGeneration = 0;
		State->Current.bStaleAfterFailedReload = false;
		State->Current.Diagnostic = TEXT("MCP catalog was restored from durable value history");
		State->SuccessfulHistory = MoveTemp(LoadedView.SuccessfulHistory);
		State->bPersistenceDiagnosticPending = false;
		State->bRefreshInFlight = false;
		State->bFailureRecordedForRefresh = false;
		return true;
	}

	FString GetApiOriginName(EApiOrigin Origin)
	{
		return Origin == EApiOrigin::Cpp ? TEXT("cpp") : TEXT("as");
	}

	FString GetApiTierName(EApiTier Tier)
	{
		switch (Tier)
		{
		case EApiTier::Core: return TEXT("core");
		case EApiTier::Extended: return TEXT("extended");
		case EApiTier::Internal: return TEXT("internal");
		default: return TEXT("core");
		}
	}

	FString GetApiSymbolKindName(EApiSymbolKind Kind)
	{
		switch (Kind)
		{
		case EApiSymbolKind::GlobalFunction: return TEXT("global_function");
		case EApiSymbolKind::GlobalProperty: return TEXT("global_property");
		case EApiSymbolKind::Type: return TEXT("type");
		case EApiSymbolKind::Method: return TEXT("method");
		case EApiSymbolKind::Property: return TEXT("property");
		case EApiSymbolKind::Factory: return TEXT("factory");
		case EApiSymbolKind::Behaviour: return TEXT("behaviour");
		case EApiSymbolKind::Enum: return TEXT("enum");
		case EApiSymbolKind::EnumValue: return TEXT("enum_value");
		case EApiSymbolKind::Funcdef: return TEXT("funcdef");
		case EApiSymbolKind::ChildFuncdef: return TEXT("child_funcdef");
		case EApiSymbolKind::Typedef: return TEXT("typedef");
		case EApiSymbolKind::ImportedFunction: return TEXT("imported_function");
		default: return TEXT("unknown");
		}
	}

	FString GetApiPropertyVisibilityName(EApiPropertyVisibility Visibility)
	{
		switch (Visibility)
		{
		case EApiPropertyVisibility::Public: return TEXT("public");
		case EApiPropertyVisibility::Protected: return TEXT("protected");
		case EApiPropertyVisibility::Private: return TEXT("private");
		default: return TEXT("unknown");
		}
	}

	FString GetApiPropertyWritabilityName(EApiPropertyWritability Writability)
	{
		switch (Writability)
		{
		case EApiPropertyWritability::Unknown: return TEXT("unknown");
		default: return TEXT("unknown");
		}
	}

	FString GetApiBlueprintWritabilityName(EApiBlueprintWritability Writability)
	{
		switch (Writability)
		{
		case EApiBlueprintWritability::Unavailable: return TEXT("unavailable");
		case EApiBlueprintWritability::NotWritable: return TEXT("false");
		case EApiBlueprintWritability::Writable: return TEXT("true");
		default: return TEXT("unavailable");
		}
	}

	FString GetApiCallableTypeKnownnessName(EApiCallableTypeKnownness Knownness)
	{
		switch (Knownness)
		{
		case EApiCallableTypeKnownness::Known: return TEXT("known");
		case EApiCallableTypeKnownness::Unknown: return TEXT("unknown");
		default: return TEXT("unknown");
		}
	}

	FString GetApiCallableTypeReasonName(EApiCallableTypeReason Reason)
	{
		switch (Reason)
		{
		case EApiCallableTypeReason::None: return TEXT("none");
		case EApiCallableTypeReason::GenericReferenceAbiUnproven: return TEXT("generic-reference-abi-unproven");
		default: return TEXT("unknown");
		}
	}

	FString GetApiDocumentationSourceName(EApiDocumentationSource Source)
	{
		switch (Source)
		{
		case EApiDocumentationSource::RuntimeDocumentationRegistry:
			return TEXT("runtime_documentation_registry");
		case EApiDocumentationSource::PublicSdkUnavailable:
			return TEXT("public_sdk_unavailable");
		default:
			return TEXT("unknown");
		}
	}

	FString GetApiDocumentationKnownnessName(EApiDocumentationKnownness Knownness)
	{
		switch (Knownness)
		{
		case EApiDocumentationKnownness::Present:
			return TEXT("present");
		case EApiDocumentationKnownness::ExplicitlyEmpty:
			return TEXT("explicitly_empty");
		case EApiDocumentationKnownness::Unavailable:
			return TEXT("unavailable");
		default:
			return TEXT("unknown");
		}
	}

	FString BuildStableSymbolId(const FApiSymbol& Symbol)
	{
		FString Canonical =
			MakeField(TEXT("origin"), GetApiOriginName(Symbol.Origin)) + TEXT("|") +
			MakeField(TEXT("kind"), GetApiSymbolKindName(Symbol.Kind)) + TEXT("|") +
			MakeField(TEXT("module"), Symbol.Module) + TEXT("|") +
			MakeField(TEXT("owner"), Symbol.Owner) + TEXT("|") +
			MakeField(TEXT("namespace"), Symbol.Namespace) + TEXT("|") +
			MakeField(TEXT("name"), Symbol.Name) + TEXT("|") +
			MakeField(TEXT("declaration"), Symbol.Declaration) + TEXT("|") +
			MakeField(TEXT("availability"), Symbol.bAvailable ? TEXT("true") : TEXT("false"));
		if (Symbol.Kind == EApiSymbolKind::GlobalFunction && Symbol.Declaration.EndsWith(TEXT(" mixin"))
			&& Symbol.CallableMetadata.IsSet() && Symbol.CallableMetadata->Parameters.Num() > 0)
		{
			const FApiCallableType& Receiver = Symbol.CallableMetadata->Parameters[0];
			Canonical += TEXT("|") + MakeField(TEXT("mixin_receiver"), Receiver.Declaration)
				+ TEXT("|") + MakeField(TEXT("mixin_receiver_flags"), LexToString(Receiver.Flags));
		}
		if (Symbol.Kind == EApiSymbolKind::Property)
		{
			if (Symbol.PropertyMetadata.IsSet())
			{
				const FApiPropertyMetadata& Metadata = Symbol.PropertyMetadata.GetValue();
				Canonical += TEXT("|") + MakeField(TEXT("property_visibility"),
					GetApiPropertyVisibilityName(Metadata.Visibility));
				Canonical += TEXT("|") + MakeField(TEXT("property_inherited"),
					Metadata.bInherited ? TEXT("true") : TEXT("false"));
				Canonical += TEXT("|") + MakeField(TEXT("property_reference"),
					Metadata.bReference ? TEXT("true") : TEXT("false"));
				Canonical += TEXT("|") + MakeField(TEXT("property_access_mask"),
					FString::Printf(TEXT("%u"), Metadata.AccessMask));
				Canonical += TEXT("|") + MakeField(TEXT("property_readable"),
					Metadata.bReadable ? TEXT("true") : TEXT("false"));
				Canonical += TEXT("|") + MakeField(TEXT("property_blueprint_writable"),
					GetApiBlueprintWritabilityName(Metadata.BlueprintWritability));
				Canonical += TEXT("|") + MakeField(TEXT("property_writable"),
					GetApiPropertyWritabilityName(Metadata.Writability));
			}
			else
			{
				Canonical += TEXT("|") + MakeField(TEXT("property_metadata"), TEXT("absent"));
			}
		}
		return MakeDigest(Canonical);
	}

	FString BuildApiSnapshotId(const FApiCatalogSnapshot& Snapshot)
	{
		TArray<FString> SymbolValues;
		SymbolValues.Reserve(Snapshot.Symbols.Num());
		for (const FApiSymbol& Symbol : Snapshot.Symbols)
		{
			SymbolValues.Add(MakeSymbolValueCanonical(Symbol));
		}
		SymbolValues.Sort();

		TArray<FString> BoundaryValues;
		BoundaryValues.Reserve(Snapshot.Boundaries.Num());
		for (const FApiCatalogBoundary& Boundary : Snapshot.Boundaries)
		{
			BoundaryValues.Add(MakeField(TEXT("code"), Boundary.Code) + TEXT("|")
				+ MakeField(TEXT("detail"), Boundary.Detail));
		}
		BoundaryValues.Sort();

		FString Canonical = FString::Printf(TEXT("catalog-value-v4|symbols=%d|boundaries=%d"),
			SymbolValues.Num(), BoundaryValues.Num());
		for (const FString& SymbolValue : SymbolValues)
		{
			Canonical += TEXT("\n") + MakeField(TEXT("symbol"), SymbolValue);
		}
		for (const FString& BoundaryValue : BoundaryValues)
		{
			Canonical += TEXT("\n") + MakeField(TEXT("boundary"), BoundaryValue);
		}
		return MakeSnapshotDigest(Canonical);
	}

	bool AreApiSymbolValuesEqual(const FApiSymbol& Left, const FApiSymbol& Right)
	{
		return Left.Id == Right.Id
			&& Left.Origin == Right.Origin
			&& Left.Kind == Right.Kind
			&& Left.Module == Right.Module
			&& Left.Owner == Right.Owner
			&& Left.Namespace == Right.Namespace
			&& Left.Name == Right.Name
			&& Left.Declaration == Right.Declaration
			&& Left.Tier == Right.Tier
			&& Left.Tags == Right.Tags
			&& Left.SourceModule == Right.SourceModule
			&& Left.CppFunctionId == Right.CppFunctionId
			&& Left.CppRegistration == Right.CppRegistration
			&& Left.NativeReflectionPath == Right.NativeReflectionPath
			&& Left.NativeReflectionKind == Right.NativeReflectionKind
			&& Left.ScriptTemplateArity == Right.ScriptTemplateArity
			&& Left.DeclaringModule == Right.DeclaringModule
			&& Left.RegistrationSource == Right.RegistrationSource
			&& Left.Registered == Right.Registered
			&& Left.Documentation == Right.Documentation
			&& Left.DocumentationMetadata.Source == Right.DocumentationMetadata.Source
			&& Left.DocumentationMetadata.Knownness == Right.DocumentationMetadata.Knownness
			&& Left.bAvailable == Right.bAvailable
			&& (Left.Kind != EApiSymbolKind::Property
				|| ArePropertyMetadataEqual(Left.PropertyMetadata, Right.PropertyMetadata))
			&& (!IsApiCallableKind(Left.Kind)
				|| MakeCallableMetadataCanonical(Left.CallableMetadata)
					== MakeCallableMetadataCanonical(Right.CallableMetadata));
	}

	FApiCatalogDelta BuildApiCatalogDelta(const FApiCatalogReadView& View, const FString& SinceSnapshotId)
	{
		FApiCatalogDelta Result;
		const FApiCatalogSnapshot& Current = View.Current;
		Result.FromSnapshotId = SinceSnapshotId;
		Result.ToSnapshotId = Current.SnapshotId;
		Result.ToSuccessGeneration = Current.SuccessGeneration;

		const bool bCurrentHasValidIdentity = !Current.bReady
			|| Current.SuccessGeneration == 0
			|| !Current.SnapshotId.IsEmpty();
		if (!bCurrentHasValidIdentity
			|| !HasValidSymbolIds(Current)
			|| !HasClassifiedSnapshotMetadata(Current))
		{
			Result.bResetRequired = true;
			Result.Reason = TEXT("invalid_snapshot");
			return Result;
		}
		for (const FApiCatalogSnapshot& Snapshot : View.SuccessfulHistory)
		{
			if (!IsReadySuccessfulSnapshot(Snapshot)
				|| !HasValidSymbolIds(Snapshot)
				|| !HasClassifiedSnapshotMetadata(Snapshot))
			{
				Result.bResetRequired = true;
				Result.Reason = TEXT("invalid_snapshot");
				return Result;
			}
		}

		const auto AddAvailableBaseline = [&Result](const FApiCatalogSnapshot& Snapshot)
		{
			if (IsReadySuccessfulSnapshot(Snapshot) && !Result.AvailableBaselines.Contains(Snapshot.SnapshotId))
			{
				Result.AvailableBaselines.Add(Snapshot.SnapshotId);
			}
		};
		AddAvailableBaseline(Current);
		for (const FApiCatalogSnapshot& Snapshot : View.SuccessfulHistory)
		{
			AddAvailableBaseline(Snapshot);
		}

		if (!Current.bReady || Current.SuccessGeneration == 0)
		{
			Result.bResetRequired = true;
			Result.Reason = TEXT("catalog_not_ready");
			return Result;
		}

		if (SinceSnapshotId == Current.SnapshotId)
		{
			Result.FromSuccessGeneration = Current.SuccessGeneration;
			Result.Reason = TEXT("current_baseline");
			return Result;
		}

		const FApiCatalogSnapshot* Previous = nullptr;
		for (const FApiCatalogSnapshot& Snapshot : View.SuccessfulHistory)
		{
			if (Snapshot.SnapshotId == SinceSnapshotId)
			{
				Previous = &Snapshot;
				break;
			}
		}
		if (Previous == nullptr)
		{
			Result.bResetRequired = true;
			Result.Reason = SinceSnapshotId.StartsWith(TEXT("as-api-v1:"))
				|| SinceSnapshotId.StartsWith(TEXT("as-api-snapshot-v2:"))
				|| SinceSnapshotId.StartsWith(TEXT("as-api-snapshot-v3:"))
				? TEXT("legacy_baseline") : TEXT("unknown_baseline");
			return Result;
		}

		Result.FromSuccessGeneration = Previous->SuccessGeneration;
		if (!AreCatalogBoundariesEqual(Previous->Boundaries, Current.Boundaries))
		{
			Result.bResetRequired = true;
			Result.Reason = TEXT("boundary_changed");
			return Result;
		}
		Result.Reason = TEXT("previous_successful_baseline");
		TArray<FApiSymbol> PreviousSymbols = Previous->Symbols;
		TArray<FApiSymbol> CurrentSymbols = Current.Symbols;
		PreviousSymbols.Sort([](const FApiSymbol& Left, const FApiSymbol& Right)
		{
			return Left.Id < Right.Id;
		});
		CurrentSymbols.Sort([](const FApiSymbol& Left, const FApiSymbol& Right)
		{
			return Left.Id < Right.Id;
		});
		int32 PreviousIndex = 0;
		int32 CurrentIndex = 0;
		while (PreviousIndex < PreviousSymbols.Num() || CurrentIndex < CurrentSymbols.Num())
		{
			if (PreviousIndex >= PreviousSymbols.Num())
			{
				Result.Added.Add(CurrentSymbols[CurrentIndex++]);
			}
			else if (CurrentIndex >= CurrentSymbols.Num())
			{
				Result.Removed.Add(PreviousSymbols[PreviousIndex++]);
			}
			else
			{
				const FApiSymbol& PreviousSymbol = PreviousSymbols[PreviousIndex];
				const FApiSymbol& CurrentSymbol = CurrentSymbols[CurrentIndex];
				if (PreviousSymbol.Id < CurrentSymbol.Id)
				{
					Result.Removed.Add(PreviousSymbol);
					++PreviousIndex;
				}
				else if (CurrentSymbol.Id < PreviousSymbol.Id)
				{
					Result.Added.Add(CurrentSymbol);
					++CurrentIndex;
				}
				else
				{
					if (!AreApiSymbolValuesEqual(PreviousSymbol, CurrentSymbol))
					{
						Result.Changed.Add(CurrentSymbol);
					}
					++PreviousIndex;
					++CurrentIndex;
				}
			}

			if (Result.Added.Num() + Result.Removed.Num() + Result.Changed.Num() > MaxApiCatalogDeltaEntries)
			{
				Result.Added.Reset();
				Result.Removed.Reset();
				Result.Changed.Reset();
				Result.bResetRequired = true;
				Result.Reason = TEXT("delta_too_large");
				break;
			}
		}
		Result.Counts.Added = Result.Added.Num();
		Result.Counts.Removed = Result.Removed.Num();
		Result.Counts.Changed = Result.Changed.Num();
		return Result;
	}

	namespace
	{
		TMap<FString, TSharedPtr<FApiCatalogProvider>>& IncrementalCatalogs()
		{
			static TMap<FString, TSharedPtr<FApiCatalogProvider>> Providers;
			return Providers;
		}
	}

	FApiCatalogProvider::FApiCatalogProvider(const FString& Namespace, bool)
		: State(MakeUnique<FState>())
	{
		State->NamespaceFilter = Namespace;
		InitializeState();
		RestorePersistedState();
	}

	FApiCatalogProvider* FApiCatalogProvider::GetIncremental(const FString& Namespace)
	{
		if (!IsInGameThread() || Namespace.IsEmpty() || Namespace.Len() > 128) return nullptr;
		for (TCHAR Character : Namespace)
			if (!FChar::IsAlnum(Character) && Character != TEXT('_') && Character != TEXT(':')) return nullptr;
		auto& Providers = IncrementalCatalogs();
		if (auto* Existing = Providers.Find(Namespace)) return Existing->Get();
		if (Providers.Num() >= 8) return nullptr;
		TSharedPtr<FApiCatalogProvider> Provider = MakeShareable(new FApiCatalogProvider(Namespace, true),
			[](FApiCatalogProvider* Value) { delete Value; });
		FApiCatalogProvider* Result = Provider.Get();
		Providers.Add(Namespace, MoveTemp(Provider));
		return Result;
	}

	bool FApiCatalogProvider::ReleaseIncremental(const FString& Namespace)
	{
		return IsInGameThread() && IncrementalCatalogs().Remove(Namespace) != 0;
	}

	void FApiCatalogProvider::RefreshIncrementalCatalogs()
	{
		if (!IsInGameThread()) return;
		for (const auto& Provider : IncrementalCatalogs()) Provider.Value->Refresh(true);
	}

	void FApiCatalogProvider::ShutdownIncrementalCatalogs()
	{
		if (IsInGameThread()) IncrementalCatalogs().Empty();
	}

	FApiCatalogProvider& FApiCatalogProvider::Get()
	{
		static FApiCatalogProvider Provider;
		return Provider;
	}

	FApiCatalogProvider::FApiCatalogProvider()
		: State(MakeUnique<FState>())
	{
		InitializeState();
		RestorePersistedState();
	}

#if WITH_DEV_AUTOMATION_TESTS
	FApiCatalogProvider::FApiCatalogProvider(const FString& PersistencePathForTesting)
		: State(MakeUnique<FState>())
	{
		{
			FScopeLock Scope(&State->Lock);
			State->PersistencePathOverride = PersistencePathForTesting;
			InitializeState();
		}
		RestorePersistedState();
	}
#endif

	FApiCatalogProvider::~FApiCatalogProvider() = default;

	void FApiCatalogProvider::BeginRefresh()
	{
		FScopeLock Scope(&State->Lock);
		State->bRefreshInFlight = true;
		State->bFailureRecordedForRefresh = false;
	}

	bool CollectNativeBootstrapSnapshot(FApiCatalogSnapshot& OutSnapshot)
	{
		OutSnapshot = {};
		if (!IsInGameThread() || !FAngelscriptManager::IsInitialized()
			|| FAngelscriptManager::bIsInitialCompileFinished) return false;
		auto& Manager = FAngelscriptManager::Get();
		auto* Engine = Manager.GetScriptEngine();
		// PreCompile runs after native binding registration and before script mutation.
		// Refuse retries which already contain partial script modules.
		if (!Engine || Engine->GetModuleCount() != 0) return false;
		FSnapshotBuilder Builder(Engine, Manager);
		const bool bComplete = Builder.Build();
		OutSnapshot = Builder.TakeSnapshot();
		return bComplete;
	}

	bool FApiCatalogProvider::NeedsRefresh() const
	{
		FScopeLock Scope(&State->Lock);
		return State->bRefreshInFlight;
	}

	bool FApiCatalogProvider::Refresh(bool bSkipUnchanged, bool bPersist)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (!FAngelscriptManager::IsInitialized())
		{
			FScopeLock Scope(&State->Lock);
			if (!State->bPersistenceDiagnosticPending)
			{
				State->Current.Diagnostic = TEXT("AngelScript manager is not initialized yet");
			}
			return false;
		}

		FAngelscriptManager& Manager = FAngelscriptManager::Get();
		if (!FAngelscriptManager::bIsInitialCompileFinished || Manager.bIsCompilingModules
			|| FAngelscriptManager::bIsHotReloading)
		{
			FScopeLock Scope(&State->Lock);
			if (!State->bPersistenceDiagnosticPending)
			{
				State->Current.Diagnostic = TEXT("AngelScript compilation has not reached a final public registry state");
			}
			return false;
		}
		if (!Manager.bDidInitialCompileSucceed || Manager.GetScriptEngine() == nullptr)
		{
			RecordFailedReload(TEXT("AngelScript did not publish a successful final engine after compilation"));
			return false;
		}

		const double Started = FPlatformTime::Seconds();
		FSnapshotBuilder Builder(Manager.GetScriptEngine(), Manager, State->NamespaceFilter);
		if (!Builder.Build())
		{
			RecordFailedReload(Builder.TakeSnapshot().Diagnostic);
			return false;
		}

		FApiCatalogSnapshot Candidate = Builder.TakeSnapshot();
		if (this == &Get())
		{
			TArray<FAutoBindApiMetadataEntry> Entries;
			if (Candidate.bApiTiersEnabled)
				for (const FApiSymbol& Symbol : Candidate.Symbols)
					if (!Symbol.Declaration.IsEmpty())
						Entries.Add({Symbol.Declaration, {GetApiTierName(Symbol.Tier), Symbol.SourceModule, Symbol.Tags}});
			FAutoBindApiMetadataRegistry::Register(this, Entries);
		}

		bool bNeedsCommit = true;
		{
			FScopeLock Scope(&State->Lock);
			bNeedsCommit = !bSkipUnchanged || State->Current.SnapshotId != Candidate.SnapshotId
				|| State->Current.bStaleAfterFailedReload || State->bPersistenceDiagnosticPending;
			if (!bNeedsCommit) { State->bRefreshInFlight = false; State->bFailureRecordedForRefresh = false; }
		}
		if (bNeedsCommit) CommitSuccessfulSnapshot(MoveTemp(Candidate), bPersist);
		{ FScopeLock Scope(&State->Lock); State->RefreshMilliseconds = (FPlatformTime::Seconds() - Started) * 1000.0; }
		return true;
	}

	void FApiCatalogProvider::CommitSuccessfulSnapshot(FApiCatalogSnapshot&& Candidate, bool bPersist)
	{
		FScopeLock Scope(&State->Lock);
		if (State->Current.SuccessGeneration >= 9007199254740991ull)
		{ State->Current.Diagnostic = TEXT("plugin incremental cursor exhausted"); return; }
		Candidate.SuccessGeneration = State->Current.SuccessGeneration + 1;
		Candidate.FailureGeneration = State->Current.FailureGeneration;
		Candidate.bStaleAfterFailedReload = false;
		RetainSuccessfulHistory(State->SuccessfulHistory, State->Current, Candidate);
		State->Current = MoveTemp(Candidate);

		State->bRefreshInFlight = false;
		State->bFailureRecordedForRefresh = false;
		if (bPersist)
		{
			FString PersistenceFailureReason;
			const bool bPersisted = PersistCurrentStateLocked(PersistenceFailureReason);
			State->bPersistenceDiagnosticPending = !bPersisted;
			if (!bPersisted)
			{
				++State->Current.FailureGeneration;
				State->Current.Diagnostic = FString::Printf(
					TEXT("MCP catalog is live but durable value history could not be written: %s"),
					*PersistenceFailureReason);
			}
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool FApiCatalogProvider::ReloadPersistenceForTesting()
	{
		return RestorePersistedState();
	}

	void FApiCatalogProvider::SetPersistenceWriteFailureForTesting(bool bShouldFail)
	{
		FScopeLock Scope(&State->Lock);
		State->bPersistenceWriteFailureForTesting = bShouldFail;
	}

	void FApiCatalogProvider::SetPersistenceMoveFailureForTesting(bool bShouldFail)
	{
		FScopeLock Scope(&State->Lock);
		State->bPersistenceMoveFailureForTesting = bShouldFail;
	}

#endif

	void FApiCatalogProvider::RecordFailedReload(const FString& Diagnostic)
	{
		FScopeLock Scope(&State->Lock);
		if (State->bFailureRecordedForRefresh)
		{
			return;
		}
		State->bFailureRecordedForRefresh = true;
		State->bRefreshInFlight = false;
		++State->Current.FailureGeneration;
		State->Current.bStaleAfterFailedReload = State->Current.SuccessGeneration != 0;
		if (!State->bPersistenceDiagnosticPending)
		{
			State->Current.Diagnostic = Diagnostic;
		}
	}

	FApiCatalogSnapshot FApiCatalogProvider::GetSnapshot() const
	{
		FScopeLock Scope(&State->Lock);
		return State->Current;
	}

	FApiCatalogReadView FApiCatalogProvider::GetReadView() const
	{
		FScopeLock Scope(&State->Lock);
		FApiCatalogReadView View;
		View.StreamId = State->StreamId;
		View.RefreshMilliseconds = State->RefreshMilliseconds;
		View.Current = State->Current;
		View.SuccessfulHistory = State->SuccessfulHistory;
		return View;
	}

	FApiQueryPage FApiCatalogProvider::Search(const FApiQuery& Query) const
	{
		return Search(Query, GetReadView());
	}

	FApiQueryPage FApiCatalogProvider::Search(const FApiQuery& Query, const FApiCatalogReadView& View) const
	{
		const FApiCatalogSnapshot& Snapshot = View.Current;
		FApiQueryPage Result;
		Result.SnapshotId = Snapshot.SnapshotId;
		const int32 Offset = FMath::Max(0, Query.Offset);
		const int32 Limit = FMath::Clamp(Query.Limit, 0, MaxApiCatalogPageEntries);
		for (const FApiSymbol& Symbol : Snapshot.Symbols)
		{
			if (!Matches(Symbol, Query))
			{
				continue;
			}
			if (!MatchesTierAndTags(Symbol, Query, Snapshot.bApiTiersEnabled))
			{
				++Result.HiddenCount;
				continue;
			}
			if (Result.TotalMatches >= Offset && Result.Symbols.Num() < Limit)
			{
				Result.Symbols.Add(Symbol);
			}
			++Result.TotalMatches;
		}
		return Result;
	}

	bool FApiCatalogProvider::GetById(const FString& Id, FApiSymbol& OutSymbol) const
	{
		return GetById(GetReadView(), Id, OutSymbol);
	}

	bool FApiCatalogProvider::GetById(const FApiCatalogReadView& View, const FString& Id, FApiSymbol& OutSymbol) const
	{
		const FApiCatalogSnapshot& Snapshot = View.Current;
		for (const FApiSymbol& Symbol : Snapshot.Symbols)
		{
			if (Symbol.Id == Id)
			{
				OutSymbol = Symbol;
				return true;
			}
		}
		OutSymbol = FApiSymbol();
		return false;
	}

	TArray<FString> FApiCatalogProvider::ListModules() const
	{
		return ListModules(GetReadView());
	}

	TArray<FString> FApiCatalogProvider::ListModules(const FApiCatalogReadView& View) const
	{
		const FApiCatalogSnapshot& Snapshot = View.Current;
		TSet<FString> UniqueModules;
		for (const FApiSymbol& Symbol : Snapshot.Symbols)
		{
			if (!Symbol.Module.IsEmpty())
			{
				UniqueModules.Add(Symbol.Module);
			}
		}
		TArray<FString> Modules = UniqueModules.Array();
		Modules.Sort();
		return Modules;
	}

	FString FApiCatalogProvider::Explain(const FString& Id) const
	{
		return Explain(GetReadView(), Id);
	}

	FString FApiCatalogProvider::Explain(const FApiCatalogReadView& View, const FString& Id) const
	{
		FApiSymbol Symbol;
		if (!GetById(View, Id, Symbol))
		{
			return TEXT("Symbol was not present in the current catalog snapshot");
		}
		return FString::Printf(TEXT("origin=%s kind=%s module=%s owner=%s available=%s declaration=%s"),
			*GetApiOriginName(Symbol.Origin), *GetApiSymbolKindName(Symbol.Kind), *Symbol.Module,
			*Symbol.Owner, Symbol.bAvailable ? TEXT("true") : TEXT("false"), *Symbol.Declaration);
	}

	FApiCatalogDelta FApiCatalogProvider::GetChanges(const FString& SinceSnapshotId) const
	{
		return GetChanges(GetReadView(), SinceSnapshotId);
	}

	FApiCatalogDelta FApiCatalogProvider::GetChanges(
		const FApiCatalogReadView& View,
		const FString& SinceSnapshotId) const
	{
		return BuildApiCatalogDelta(View, SinceSnapshotId);
	}
	FString BuildApiCursor(const FString& StreamId, const FApiCatalogSnapshot& Snapshot)
	{
		return FString::Printf(TEXT("as-api-cursor-v1|%s|%llu|%s"), *StreamId, Snapshot.SuccessGeneration, *Snapshot.SnapshotId);
	}

	FApiCatalogIncrement FApiCatalogProvider::GetIncrement(const FString& Cursor, bool bReset) const
	{
		const FApiCatalogReadView View = GetReadView();
		FApiCatalogIncrement Result;
		Result.Cursor = BuildApiCursor(View.StreamId, View.Current);
		Result.RefreshMilliseconds = View.RefreshMilliseconds;
		auto Reset = [&](const TCHAR* Reason)
		{
			Result.bResetRequired = true;
			Result.Reason = Reason;
			Result.FullSnapshot = View.Current;
			return Result;
		};
		if (!View.Current.bReady) return Reset(TEXT("catalog_not_ready"));
		if (bReset || Cursor.IsEmpty()) return Reset(TEXT("full_snapshot_requested"));
		if (Cursor.Len() > 256) return Reset(TEXT("cursor_too_long"));
		TArray<FString> Parts;
		Cursor.ParseIntoArray(Parts, TEXT("|"), false);
		uint64 Generation = 0;
		if (Parts.Num() != 4 || Parts[0] != TEXT("as-api-cursor-v1") || Parts[1] != View.StreamId
			|| !LexTryParseString(Generation, *Parts[2]) || LexToString(Generation) != Parts[2]
			|| Generation == 0 || Generation > View.Current.SuccessGeneration)
			return Reset(TEXT("cursor_identity_or_sequence_invalid"));
		Result.Delta = BuildApiCatalogDelta(View, Parts[3]);
		if (Result.Delta.bResetRequired) return Reset(*Result.Delta.Reason);
		if (Parts[3] != View.Current.SnapshotId && Generation != Result.Delta.FromSuccessGeneration)
			return Reset(TEXT("cursor_baseline_sequence_mismatch"));
		Result.Delta.FromSuccessGeneration = Generation;
		Result.Reason = TEXT("plugin_snapshot_diff");
		return Result;
	}

}


namespace
{
	struct FApiMetadataRecord
	{
		const void* Producer;
		FAutoBindApiMetadata Metadata;
	};
	struct FApiMetadataRegistryState
	{
		FCriticalSection Lock;
		TMap<FString, TArray<FApiMetadataRecord>> Records;
	};
	FApiMetadataRegistryState& ApiMetadataRegistryState()
	{
		static FApiMetadataRegistryState Value;
		return Value;
	}
	void RemoveMetadataProducer(FApiMetadataRegistryState& Value, const void* Producer)
	{
		for (auto It = Value.Records.CreateIterator(); It; ++It)
		{
			It.Value().RemoveAll([Producer](const FApiMetadataRecord& Record) { return Record.Producer == Producer; });
			if (It.Value().IsEmpty()) It.RemoveCurrent();
		}
	}
}

void FAutoBindApiMetadataRegistry::Register(const void* Producer, const TArray<FAutoBindApiMetadataEntry>& Entries)
{
	check(Producer);
	auto& Value = ApiMetadataRegistryState();
	FScopeLock Scope(&Value.Lock);
	RemoveMetadataProducer(Value, Producer);
	for (const auto& Entry : Entries)
	{
		FApiMetadataRecord Record{Producer, Entry.Metadata};
		Record.Metadata.Tags.Sort();
		for (int32 Index = Record.Metadata.Tags.Num() - 1; Index > 0; --Index)
			if (Record.Metadata.Tags[Index] == Record.Metadata.Tags[Index - 1]) Record.Metadata.Tags.RemoveAt(Index);
		Value.Records.FindOrAdd(Entry.Key).Add(MoveTemp(Record));
	}
}

void FAutoBindApiMetadataRegistry::Unregister(const void* Producer)
{
	auto& Value = ApiMetadataRegistryState();
	FScopeLock Scope(&Value.Lock);
	RemoveMetadataProducer(Value, Producer);
}

EAutoBindApiMetadataResult FAutoBindApiMetadataRegistry::Query(const FString& Key, FAutoBindApiMetadata& OutMetadata)
{
	OutMetadata = {};
	auto& Value = ApiMetadataRegistryState();
	FScopeLock Scope(&Value.Lock);
	const auto* Records = Value.Records.Find(Key);
	if (!Records) return EAutoBindApiMetadataResult::Missing;
	const auto& First = (*Records)[0].Metadata;
	for (const auto& Record : *Records)
		if (Record.Metadata.Tier != First.Tier || Record.Metadata.Module != First.Module || Record.Metadata.Tags != First.Tags)
			return EAutoBindApiMetadataResult::Conflict;
	OutMetadata = First;
	return EAutoBindApiMetadataResult::Found;
}

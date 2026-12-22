// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindMcpProviderProtocol.h"
#include "AngelscriptAutoBindApiTierPolicy.h"

#include "AngelscriptAutoBindMcpProvider.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace AngelscriptAutoBind::Mcp
{
	namespace
	{
		constexpr TCHAR JsonRpcVersion[] = TEXT("2.0");
		constexpr TCHAR ProtocolVersion[] = TEXT("2024-11-05");

		FString SerializeJson(const TSharedRef<FJsonObject>& Object)
		{
			FString Result;
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Result);
			FJsonSerializer::Serialize(Object, Writer);
			return Result;
		}

		enum class EJsonRpcRequestRoot
		{
			Invalid,
			Object,
			NonObject,
		};

		EJsonRpcRequestRoot ClassifyJsonRpcRequestRoot(const FString& Json)
		{
			// UE 5.7's object policy drops scalar roots, and its raw reader requires a
			// composite root. Put the input in an object value slot so the engine parser
			// can validate every JSON value and the complete stream in one pass.
			FString ProbeJson = TEXT("{\"__angelscript_autobind_root\":");
			ProbeJson += Json;
			ProbeJson += TEXT("}");
			TSharedPtr<FJsonObject> ProbeObject;
			const TSharedRef<TJsonReader<>> ProbeReader = TJsonReaderFactory<>::Create(ProbeJson);
			if (!FJsonSerializer::Deserialize(ProbeReader, ProbeObject)
				|| !ProbeObject.IsValid()
				|| !ProbeObject->Values.Contains(TEXT("__angelscript_autobind_root")))
			{
				return EJsonRpcRequestRoot::Invalid;
			}

			int32 RootIndex = 0;
			while (Json.IsValidIndex(RootIndex)
				&& (Json[RootIndex] == TEXT(' ') || Json[RootIndex] == TEXT('\t')
					|| Json[RootIndex] == TEXT('\r') || Json[RootIndex] == TEXT('\n')))
			{
				++RootIndex;
			}

			return Json.IsValidIndex(RootIndex) && Json[RootIndex] == TEXT('{')
				? EJsonRpcRequestRoot::Object
				: EJsonRpcRequestRoot::NonObject;
		}

		TSharedRef<FJsonObject> MakeSymbolObject(const FApiSymbol& Symbol, bool bApiTiersEnabled)
		{
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("id"), Symbol.Id);
			Result->SetStringField(TEXT("origin"), GetApiOriginName(Symbol.Origin));
			Result->SetStringField(TEXT("kind"), GetApiSymbolKindName(Symbol.Kind));
			Result->SetStringField(TEXT("module"), Symbol.Module);
			Result->SetStringField(TEXT("owner"), Symbol.Owner);
			Result->SetStringField(TEXT("namespace"), Symbol.Namespace);
			Result->SetStringField(TEXT("name"), Symbol.Name);
			Result->SetStringField(TEXT("declaration"), Symbol.Declaration);
			Result->SetStringField(TEXT("documentation"), Symbol.Documentation);
			if (bApiTiersEnabled)
			{
				Result->SetStringField(TEXT("tier"), GetApiTierName(Symbol.Tier));
				TArray<TSharedPtr<FJsonValue>> Tags;
				for (const FString& Tag : Symbol.Tags)
				{
					Tags.Add(MakeShared<FJsonValueString>(Tag));
				}
				Result->SetArrayField(TEXT("tags"), Tags);
				Result->SetStringField(TEXT("source_module"), Symbol.SourceModule);
			}
			const TSharedRef<FJsonObject> DocumentationMetadata = MakeShared<FJsonObject>();
			DocumentationMetadata->SetStringField(TEXT("source"),
				GetApiDocumentationSourceName(Symbol.DocumentationMetadata.Source));
			DocumentationMetadata->SetStringField(TEXT("knownness"),
				GetApiDocumentationKnownnessName(Symbol.DocumentationMetadata.Knownness));
			Result->SetObjectField(TEXT("documentation_metadata"), DocumentationMetadata);
			Result->SetBoolField(TEXT("available"), Symbol.bAvailable);
			if (!Symbol.CppFunctionId.IsEmpty())
			{
				Result->SetStringField(TEXT("cppFunctionId"), Symbol.CppFunctionId);
				Result->SetStringField(TEXT("cppRegistration"), Symbol.CppRegistration);
			}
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
				Result->SetObjectField(TEXT("property_metadata"), Property);
			}
			if (HasClassifiedApiCallableMetadata(Symbol))
			{
				const FApiCallableMetadata& Metadata = Symbol.CallableMetadata.GetValue();
				const auto MakeCallableTypeObject = [](const FApiCallableType& Type)
				{
					const TSharedRef<FJsonObject> TypeObject = MakeShared<FJsonObject>();
					TypeObject->SetStringField(TEXT("declaration"), Type.Declaration);
					TypeObject->SetNumberField(TEXT("type_id"), static_cast<double>(Type.TypeId));
					TypeObject->SetNumberField(TEXT("flags"), static_cast<double>(Type.Flags));
					TypeObject->SetStringField(TEXT("knownness"), GetApiCallableTypeKnownnessName(Type.Knownness));
					TypeObject->SetStringField(TEXT("reason"), GetApiCallableTypeReasonName(Type.Reason));
					return TypeObject;
				};
				const TSharedRef<FJsonObject> Callable = MakeShared<FJsonObject>();
				Callable->SetObjectField(TEXT("return_type"), MakeCallableTypeObject(Metadata.ReturnType));
				TArray<TSharedPtr<FJsonValue>> Parameters;
				for (const FApiCallableType& Parameter : Metadata.Parameters)
				{
					Parameters.Add(MakeShared<FJsonValueObject>(MakeCallableTypeObject(Parameter)));
				}
				Callable->SetArrayField(TEXT("parameters"), Parameters);
				Callable->SetBoolField(TEXT("read_only"), Metadata.bReadOnly);
				Callable->SetBoolField(TEXT("final"), Metadata.bFinal);
				Callable->SetBoolField(TEXT("override"), Metadata.bOverride);
				Callable->SetBoolField(TEXT("shared"), Metadata.bShared);
				Callable->SetBoolField(TEXT("property"), Metadata.bProperty);
				Result->SetObjectField(TEXT("callable_metadata"), Callable);
			}
			return Result;
		}

		TSharedRef<FJsonObject> MakeSnapshotObject(const FApiCatalogSnapshot& Snapshot)
		{
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("id"), Snapshot.SnapshotId);
			Result->SetNumberField(TEXT("success_generation"), static_cast<double>(Snapshot.SuccessGeneration));
			Result->SetNumberField(TEXT("failure_generation"), static_cast<double>(Snapshot.FailureGeneration));
			Result->SetBoolField(TEXT("ready"), Snapshot.bReady);
			Result->SetBoolField(TEXT("stale_after_failed_reload"), Snapshot.bStaleAfterFailedReload);
			Result->SetStringField(TEXT("diagnostic"), Snapshot.Diagnostic);

			const TSharedRef<FJsonObject> Counts = MakeShared<FJsonObject>();
			Counts->SetNumberField(TEXT("cpp_observed"), Snapshot.Counts.CppObserved);
			Counts->SetNumberField(TEXT("as_observed"), Snapshot.Counts.AsObserved);
			Counts->SetNumberField(TEXT("duplicate_observations"), Snapshot.Counts.DuplicateObservations);
			Counts->SetNumberField(TEXT("canonical_symbols"), Snapshot.Counts.CanonicalSymbols);
			Counts->SetNumberField(TEXT("indexed_symbols"), Snapshot.Counts.IndexedSymbols);
			Counts->SetBoolField(TEXT("conserved"), Snapshot.Counts.IsConserved());
			Result->SetObjectField(TEXT("counts"), Counts);

			TArray<TSharedPtr<FJsonValue>> Boundaries;
			for (const FApiCatalogBoundary& Boundary : Snapshot.Boundaries)
			{
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("code"), Boundary.Code);
				Entry->SetStringField(TEXT("detail"), Boundary.Detail);
				Boundaries.Add(MakeShared<FJsonValueObject>(Entry));
			}
			Result->SetArrayField(TEXT("boundaries"), Boundaries);
			return Result;
		}

		TSharedRef<FJsonObject> MakePageObject(const FApiQueryPage& Page, const FApiCatalogSnapshot& Snapshot)
		{
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetObjectField(TEXT("snapshot"), MakeSnapshotObject(Snapshot));
			Result->SetStringField(TEXT("snapshot_id"), Page.SnapshotId);
			Result->SetNumberField(TEXT("total_matches"), Page.TotalMatches);
			if (Snapshot.bApiTiersEnabled)
			{
				Result->SetNumberField(TEXT("hidden_count"), Page.HiddenCount);
			}
			TArray<TSharedPtr<FJsonValue>> Symbols;
			for (const FApiSymbol& Symbol : Page.Symbols)
			{
				Symbols.Add(MakeShared<FJsonValueObject>(MakeSymbolObject(Symbol, Snapshot.bApiTiersEnabled)));
			}
			Result->SetArrayField(TEXT("symbols"), Symbols);
			return Result;
		}

		TSharedRef<FJsonObject> MakeDeltaObject(const FApiCatalogDelta& Delta, bool bApiTiersEnabled)
		{
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("from_snapshot_id"), Delta.FromSnapshotId);
			Result->SetStringField(TEXT("to_snapshot_id"), Delta.ToSnapshotId);
			Result->SetNumberField(TEXT("from_success_generation"), static_cast<double>(Delta.FromSuccessGeneration));
			Result->SetNumberField(TEXT("to_success_generation"), static_cast<double>(Delta.ToSuccessGeneration));
			Result->SetBoolField(TEXT("reset_required"), Delta.bResetRequired);
			Result->SetStringField(TEXT("reason"), Delta.Reason);

			TArray<TSharedPtr<FJsonValue>> Added;
			for (const FApiSymbol& Symbol : Delta.Added)
			{
				Added.Add(MakeShared<FJsonValueObject>(MakeSymbolObject(Symbol, bApiTiersEnabled)));
			}
			Result->SetArrayField(TEXT("added"), Added);
			TArray<TSharedPtr<FJsonValue>> Removed;
			for (const FApiSymbol& Symbol : Delta.Removed)
			{
				Removed.Add(MakeShared<FJsonValueObject>(MakeSymbolObject(Symbol, bApiTiersEnabled)));
			}
			Result->SetArrayField(TEXT("removed"), Removed);
			TArray<TSharedPtr<FJsonValue>> Changed;
			for (const FApiSymbol& Symbol : Delta.Changed)
			{
				Changed.Add(MakeShared<FJsonValueObject>(MakeSymbolObject(Symbol, bApiTiersEnabled)));
			}
			Result->SetArrayField(TEXT("changed"), Changed);

			const TSharedRef<FJsonObject> Counts = MakeShared<FJsonObject>();
			Counts->SetNumberField(TEXT("added"), Delta.Counts.Added);
			Counts->SetNumberField(TEXT("removed"), Delta.Counts.Removed);
			Counts->SetNumberField(TEXT("changed"), Delta.Counts.Changed);
			Result->SetObjectField(TEXT("counts"), Counts);

			TArray<TSharedPtr<FJsonValue>> Baselines;
			for (const FString& Baseline : Delta.AvailableBaselines)
			{
				Baselines.Add(MakeShared<FJsonValueString>(Baseline));
			}
			Result->SetArrayField(TEXT("available_baselines"), Baselines);
			return Result;
		}

		TSharedRef<FJsonObject> MakeToolResult(const TSharedRef<FJsonObject>& StructuredContent, bool bIsError)
		{
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> ContentItem = MakeShared<FJsonObject>();
			ContentItem->SetStringField(TEXT("type"), TEXT("text"));
			ContentItem->SetStringField(TEXT("text"), SerializeJson(StructuredContent));
			TArray<TSharedPtr<FJsonValue>> Content;
			Content.Add(MakeShared<FJsonValueObject>(ContentItem));
			Result->SetArrayField(TEXT("content"), Content);
			Result->SetObjectField(TEXT("structuredContent"), StructuredContent);
			if (bIsError)
			{
				Result->SetBoolField(TEXT("isError"), true);
			}
			return Result;
		}

		TSharedRef<FJsonObject> MakeToolError(const FString& Message)
		{
			const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("error"), Message);
			return MakeToolResult(Payload, true);
		}

		TSharedRef<FJsonObject> MakeRpcResponse(
			const TSharedPtr<FJsonValue>& Id,
			const TSharedRef<FJsonObject>& Result)
		{
			const TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
			Response->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
			Response->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNull>());
			Response->SetObjectField(TEXT("result"), Result);
			return Response;
		}

		TSharedRef<FJsonObject> MakeRpcError(
			const TSharedPtr<FJsonValue>& Id,
			int32 Code,
			const FString& Message)
		{
			const TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetNumberField(TEXT("code"), Code);
			Error->SetStringField(TEXT("message"), Message);
			const TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
			Response->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
			Response->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNull>());
			Response->SetObjectField(TEXT("error"), Error);
			return Response;
		}

		bool ParseOrigin(const FString& Value, EApiOrigin& OutOrigin)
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

		bool ParseKind(const FString& Value, EApiSymbolKind& OutKind)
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

		bool ParseTier(const FString& Value, FApiQuery& Query)
		{
			if (Value.Equals(TEXT("all"), ESearchCase::IgnoreCase))
			{
				Query.bAllTiers = true;
				Query.Tier.Reset();
				return true;
			}
			for (uint8 Index = 0; Index <= static_cast<uint8>(EApiTier::Internal); ++Index)
			{
				const EApiTier Candidate = static_cast<EApiTier>(Index);
				if (GetApiTierName(Candidate).Equals(Value, ESearchCase::IgnoreCase))
				{
					Query.Tier = Candidate;
					Query.bAllTiers = false;
					return true;
				}
			}
			return false;
		}

		bool ParseTagArray(
			const TSharedPtr<FJsonObject>& Arguments,
			const TCHAR* FieldName,
			TArray<FString>& OutTags,
			FString& OutError)
		{
			const TSharedPtr<FJsonValue>* Value = Arguments->Values.Find(FieldName);
			if (Value == nullptr)
			{
				return true;
			}
			if (!Value->IsValid() || (*Value)->Type != EJson::Array)
			{
				OutError = FString::Printf(TEXT("%s must be an array of non-empty strings"), FieldName);
				return false;
			}
			TSet<FString> SeenTags;
			for (const TSharedPtr<FJsonValue>& TagValue : (*Value)->AsArray())
			{
				FString Tag;
				if (!TagValue.IsValid() || TagValue->Type != EJson::String
					|| !TagValue->TryGetString(Tag) || Tag.IsEmpty() || SeenTags.Contains(Tag))
				{
					OutError = FString::Printf(TEXT("%s must contain unique non-empty strings"), FieldName);
					return false;
				}
				SeenTags.Add(Tag);
				OutTags.Add(MoveTemp(Tag));
			}
			return true;
		}

		bool ApplyQueryArguments(
			const TSharedPtr<FJsonObject>& Arguments,
			FApiQuery& OutQuery,
			FString& OutError,
			bool bAllowView = false)
		{
			OutQuery = FApiQuery();
			if (!Arguments.IsValid())
			{
				return true;
			}
			const bool bApiTiersEnabled = AreApiTiersEnabled();

			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Arguments->Values)
			{
				const bool bAllowed = Entry.Key == TEXT("query") || Entry.Key == TEXT("text")
					|| Entry.Key == TEXT("module") || Entry.Key == TEXT("origin") || Entry.Key == TEXT("kind")
					|| Entry.Key == TEXT("offset") || Entry.Key == TEXT("limit")
					|| (bApiTiersEnabled && (Entry.Key == TEXT("tier") || Entry.Key == TEXT("tags") || Entry.Key == TEXT("exclude_tags")))
					|| (bAllowView && Entry.Key == TEXT("view"));
				if (!bAllowed)
				{
					OutError = FString::Printf(TEXT("unknown argument: %s"), *Entry.Key);
					return false;
				}
			}

			const TSharedPtr<FJsonValue>* QueryValue = Arguments->Values.Find(TEXT("query"));
			const TSharedPtr<FJsonValue>* TextValue = Arguments->Values.Find(TEXT("text"));
			if ((QueryValue != nullptr && (!QueryValue->IsValid() || (*QueryValue)->Type != EJson::String))
				|| (TextValue != nullptr && (!TextValue->IsValid() || (*TextValue)->Type != EJson::String)))
			{
				OutError = TEXT("query/text must be strings");
				return false;
			}
			FString QueryText;
			FString TextText;
			const bool bHasQuery = QueryValue != nullptr && (*QueryValue)->TryGetString(QueryText);
			const bool bHasText = TextValue != nullptr && (*TextValue)->TryGetString(TextText);
			if (bHasQuery && !QueryText.IsEmpty())
			{
				OutQuery.Text = QueryText;
			}
			else if (bHasText)
			{
				OutQuery.Text = TextText;
			}
			else if (bHasQuery)
			{
				OutQuery.Text = QueryText;
			}
			const TSharedPtr<FJsonValue>* ModuleValue = Arguments->Values.Find(TEXT("module"));
			if (ModuleValue != nullptr && (!ModuleValue->IsValid() || (*ModuleValue)->Type != EJson::String))
			{
				OutError = TEXT("module must be a string");
				return false;
			}
			Arguments->TryGetStringField(TEXT("module"), OutQuery.Module);
			if (bApiTiersEnabled)
			{
				FString Tier;
				const TSharedPtr<FJsonValue>* TierValue = Arguments->Values.Find(TEXT("tier"));
				if (TierValue != nullptr && (!TierValue->IsValid() || (*TierValue)->Type != EJson::String))
				{
					OutError = TEXT("tier must be a string");
					return false;
				}
				if (Arguments->TryGetStringField(TEXT("tier"), Tier) && !ParseTier(Tier, OutQuery))
				{
					OutError = TEXT("tier must be core, extended, internal, or all");
					return false;
				}
				if (!ParseTagArray(Arguments, TEXT("tags"), OutQuery.Tags, OutError)
					|| !ParseTagArray(Arguments, TEXT("exclude_tags"), OutQuery.ExcludeTags, OutError))
				{
					return false;
				}
			}

			for (const TCHAR* FieldName : {TEXT("offset"), TEXT("limit")})
			{
				const int32 Maximum = FCString::Strcmp(FieldName, TEXT("limit")) == 0
					? MaxApiCatalogPageEntries
					: MAX_int32;
				const TSharedPtr<FJsonValue>* Value = Arguments->Values.Find(FieldName);
				if (Value == nullptr)
				{
					continue;
				}
				if (!Value->IsValid() || (*Value)->Type != EJson::Number)
				{
					OutError = FString::Printf(TEXT("%s must be a non-negative integer no greater than %d"), FieldName, Maximum);
					return false;
				}
				double Number = 0.0;
				if (!(*Value)->TryGetNumber(Number))
				{
					OutError = FString::Printf(TEXT("%s must be a non-negative integer no greater than %d"), FieldName, Maximum);
					return false;
				}
				if (!FMath::IsFinite(Number) || FMath::FloorToDouble(Number) != Number
					|| Number < 0.0 || Number > static_cast<double>(Maximum))
				{
					OutError = FString::Printf(TEXT("%s must be a non-negative integer no greater than %d"), FieldName, Maximum);
					return false;
				}
			}
			double Number = 0.0;
			if (Arguments->TryGetNumberField(TEXT("offset"), Number))
			{
				OutQuery.Offset = static_cast<int32>(Number);
			}
			if (Arguments->TryGetNumberField(TEXT("limit"), Number))
			{
				OutQuery.Limit = static_cast<int32>(Number);
			}

			FString Origin;
			const TSharedPtr<FJsonValue>* OriginValue = Arguments->Values.Find(TEXT("origin"));
			if (OriginValue != nullptr && (!OriginValue->IsValid() || (*OriginValue)->Type != EJson::String))
			{
				OutError = TEXT("origin must be a string");
				return false;
			}
			if (Arguments->TryGetStringField(TEXT("origin"), Origin))
			{
				EApiOrigin ParsedOrigin;
				if (!ParseOrigin(Origin, ParsedOrigin))
				{
					OutError = TEXT("origin must be cpp or as");
					return false;
				}
				OutQuery.Origin = ParsedOrigin;
			}

			FString Kind;
			const TSharedPtr<FJsonValue>* KindValue = Arguments->Values.Find(TEXT("kind"));
			if (KindValue != nullptr && (!KindValue->IsValid() || (*KindValue)->Type != EJson::String))
			{
				OutError = TEXT("kind must be a string");
				return false;
			}
			if (Arguments->TryGetStringField(TEXT("kind"), Kind))
			{
				EApiSymbolKind ParsedKind;
				if (!ParseKind(Kind, ParsedKind))
				{
					OutError = TEXT("kind is not a supported public API symbol kind");
					return false;
				}
				OutQuery.Kind = ParsedKind;
			}
			if (bAllowView)
			{
				const TSharedPtr<FJsonValue>* ViewValue = Arguments->Values.Find(TEXT("view"));
				if (ViewValue != nullptr && (!ViewValue->IsValid() || (*ViewValue)->Type != EJson::String))
				{
					OutError = TEXT("view must be a string");
					return false;
				}
			}
			return true;
		}

		bool ValidateSimpleArguments(
			const TSharedPtr<FJsonObject>& Arguments,
			const TCHAR* AllowedField,
			FString& OutError)
		{
			if (!Arguments.IsValid())
			{
				return true;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Arguments->Values)
			{
				if (Entry.Key != AllowedField)
				{
					OutError = FString::Printf(TEXT("unknown argument: %s"), *Entry.Key);
					return false;
				}
				if (!Entry.Value.IsValid() || Entry.Value->Type != EJson::String)
				{
					OutError = FString::Printf(TEXT("%s must be a string"), AllowedField);
					return false;
				}
			}
			return true;
		}

		TSharedRef<FJsonObject> MakeToolDefinition(
			const FString& Name,
			const FString& Description,
			const TArray<FString>& Properties,
			bool bStrict = false,
			TArray<FString> RequiredProperties = TArray<FString>())
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("object"));
			const TSharedRef<FJsonObject> SchemaProperties = MakeShared<FJsonObject>();
			for (const FString& Property : Properties)
			{
				const TSharedRef<FJsonObject> PropertySchema = MakeShared<FJsonObject>();
				PropertySchema->SetStringField(
					TEXT("type"),
					(Property == TEXT("offset") || Property == TEXT("limit")) ? TEXT("integer") : TEXT("string"));
				if (Property == TEXT("view"))
				{
					TArray<TSharedPtr<FJsonValue>> ViewValues;
					ViewValues.Add(MakeShared<FJsonValueString>(TEXT("modules")));
					ViewValues.Add(MakeShared<FJsonValueString>(TEXT("symbols")));
					ViewValues.Add(MakeShared<FJsonValueString>(TEXT("types")));
					PropertySchema->SetArrayField(TEXT("enum"), ViewValues);
				}
				else if (Property == TEXT("origin"))
				{
					TArray<TSharedPtr<FJsonValue>> OriginValues;
					OriginValues.Add(MakeShared<FJsonValueString>(TEXT("cpp")));
					OriginValues.Add(MakeShared<FJsonValueString>(TEXT("as")));
					PropertySchema->SetArrayField(TEXT("enum"), OriginValues);
				}
				else if (Property == TEXT("kind"))
				{
					TArray<TSharedPtr<FJsonValue>> KindValues;
					for (uint8 Index = 0; Index <= static_cast<uint8>(EApiSymbolKind::ImportedFunction); ++Index)
					{
						KindValues.Add(MakeShared<FJsonValueString>(GetApiSymbolKindName(static_cast<EApiSymbolKind>(Index))));
					}
					PropertySchema->SetArrayField(TEXT("enum"), KindValues);
				}
				else if (Property == TEXT("tier"))
				{
					TArray<TSharedPtr<FJsonValue>> TierValues;
					TierValues.Add(MakeShared<FJsonValueString>(TEXT("core")));
					TierValues.Add(MakeShared<FJsonValueString>(TEXT("extended")));
					TierValues.Add(MakeShared<FJsonValueString>(TEXT("internal")));
					TierValues.Add(MakeShared<FJsonValueString>(TEXT("all")));
					PropertySchema->SetArrayField(TEXT("enum"), TierValues);
					PropertySchema->SetStringField(TEXT("default"), TEXT("core"));
				}
				else if (Property == TEXT("tags") || Property == TEXT("exclude_tags"))
				{
					PropertySchema->SetStringField(TEXT("type"), TEXT("array"));
					const TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
					Items->SetStringField(TEXT("type"), TEXT("string"));
					Items->SetNumberField(TEXT("minLength"), 1.0);
					PropertySchema->SetObjectField(TEXT("items"), Items);
					PropertySchema->SetBoolField(TEXT("uniqueItems"), true);
				}
				else if (Property == TEXT("id") || Property == TEXT("since_snapshot_id"))
				{
					PropertySchema->SetNumberField(TEXT("minLength"), 1.0);
				}
				else if (Property == TEXT("offset"))
				{
					PropertySchema->SetNumberField(TEXT("minimum"), 0.0);
					PropertySchema->SetNumberField(TEXT("maximum"), static_cast<double>(MAX_int32));
				}
				else if (Property == TEXT("limit"))
				{
					PropertySchema->SetNumberField(TEXT("minimum"), 0.0);
					PropertySchema->SetNumberField(TEXT("maximum"), static_cast<double>(MaxApiCatalogPageEntries));
				}
				if ((Property == TEXT("reset") || Property == TEXT("release"))) PropertySchema->SetStringField(TEXT("type"), TEXT("boolean"));
				SchemaProperties->SetObjectField(Property, PropertySchema);
			}
			Schema->SetObjectField(TEXT("properties"), SchemaProperties);
			if (bStrict)
			{
				Schema->SetBoolField(TEXT("additionalProperties"), false);
				TArray<TSharedPtr<FJsonValue>> Required;
				for (const FString& Property : RequiredProperties)
				{
					Required.Add(MakeShared<FJsonValueString>(Property));
				}
				Schema->SetArrayField(TEXT("required"), Required);
			}
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("name"), Name);
			Result->SetStringField(TEXT("description"), Description);
			Result->SetObjectField(TEXT("inputSchema"), Schema);
			return Result;
		}

		TSharedRef<FJsonObject> MakeToolsList()
		{
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			TArray<TSharedPtr<FJsonValue>> Tools;
			TArray<FString> SearchProperties = {
				TEXT("query"), TEXT("text"), TEXT("module"), TEXT("origin"), TEXT("kind"), TEXT("offset"), TEXT("limit")};
			if (AreApiTiersEnabled())
			{
				SearchProperties.Add(TEXT("tier"));
				SearchProperties.Add(TEXT("tags"));
				SearchProperties.Add(TEXT("exclude_tags"));
			}
			TArray<FString> ListProperties = {TEXT("view")};
			ListProperties.Append(SearchProperties);
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolDefinition(
				TEXT("as_api_search"),
				TEXT("Search the final AngelScript API catalog with stable pagination."),
				SearchProperties, true)));
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolDefinition(
				TEXT("as_api_get"),
				TEXT("Get one final AngelScript API symbol by stable catalog id."),
				{TEXT("id")}, true, {TEXT("id")})));
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolDefinition(
				TEXT("as_api_list"),
				TEXT("List catalog modules or paginated final AngelScript API symbols."),
				ListProperties, true)));
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolDefinition(
				TEXT("as_api_explain"),
				TEXT("Explain provenance and availability for a final AngelScript API symbol."),
				{TEXT("id")}, true, {TEXT("id")})));
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolDefinition(
				TEXT("as_api_incremental"),
				TEXT("Plugin snapshot increments: cursor or reset=true. Reset pages accept offset/limit; restart paging if the cursor changes; source is not SDK-native."),
				{TEXT("namespace"), TEXT("cursor"), TEXT("reset"), TEXT("release"), TEXT("offset"), TEXT("limit")}, true, {TEXT("namespace")})));
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolDefinition(
				TEXT("as_api_changes"),
				TEXT("Return the complete value delta from the previous successful AngelScript API snapshot."),
				{TEXT("since_snapshot_id")}, true, {TEXT("since_snapshot_id")})));
			Result->SetArrayField(TEXT("tools"), Tools);
			return Result;
		}

		bool EnsureCatalogReady(FApiCatalogProvider& Provider, FString& OutError)
		{
			FApiCatalogSnapshot Snapshot = Provider.GetSnapshot();
			if ((!Snapshot.bReady || Provider.NeedsRefresh()) && IsInGameThread())
			{
				Provider.Refresh();
				Snapshot = Provider.GetSnapshot();
			}
			if (!Snapshot.bReady)
			{
				OutError = FString::Printf(TEXT("catalog is not ready: %s"), *Snapshot.Diagnostic);
				return false;
			}
			return true;
		}

		TSharedRef<FJsonObject> InvokeTool(
			const FString& Name,
			const TSharedPtr<FJsonObject>& Arguments,
			bool bArgumentsProvided,
			bool bArgumentsObject)
		{
			if (bArgumentsProvided && !bArgumentsObject)
			{
				return MakeToolError(TEXT("arguments must be an object"));
			}
			FApiCatalogProvider& Provider = FApiCatalogProvider::Get();
			if (Name == TEXT("as_api_search"))
			{
				FApiQuery Query;
				FString Error;
				if (!ApplyQueryArguments(Arguments, Query, Error))
				{
					return MakeToolError(Error);
				}
				if (!EnsureCatalogReady(Provider, Error))
				{
					return MakeToolError(Error);
				}
				const FApiCatalogReadView View = Provider.GetReadView();
				return MakeToolResult(MakePageObject(Provider.Search(Query, View), View.Current), false);
			}
			if (Name == TEXT("as_api_incremental"))
			{
				FString Cursor, Error, Namespace;
				bool bReset = false;
				if (Arguments.IsValid())
				{
					for (const auto& Field : Arguments->Values)
						if (Field.Key != TEXT("cursor") && Field.Key != TEXT("reset") && Field.Key != TEXT("namespace") && Field.Key != TEXT("release") && Field.Key != TEXT("offset") && Field.Key != TEXT("limit")) return MakeToolError(TEXT("unknown incremental argument"));
					if (Arguments->Values.Contains(TEXT("cursor")) && !Arguments->TryGetStringField(TEXT("cursor"), Cursor)) return MakeToolError(TEXT("cursor must be a string"));
					if (Arguments->Values.Contains(TEXT("reset")) && !Arguments->TryGetBoolField(TEXT("reset"), bReset)) return MakeToolError(TEXT("reset must be a boolean"));
				}
				if (!Arguments.IsValid() || !Arguments->TryGetStringField(TEXT("namespace"), Namespace)) return MakeToolError(TEXT("namespace is required"));
				const TSharedPtr<FJsonObject> Paging = MakeShared<FJsonObject>();
				for (const TCHAR* Field : {TEXT("offset"), TEXT("limit")})
					if (const auto* Value = Arguments->Values.Find(Field)) Paging->Values.Add(Field, *Value);
				FApiQuery Query;
				if (!ApplyQueryArguments(Paging, Query, Error)) return MakeToolError(Error);
				bool bRelease = false;
				if (Arguments->Values.Contains(TEXT("release")) && !Arguments->TryGetBoolField(TEXT("release"), bRelease)) return MakeToolError(TEXT("release must be boolean"));
				if (bRelease)
				{
					const TSharedRef<FJsonObject> Released = MakeShared<FJsonObject>();
					Released->SetBoolField(TEXT("released"), FApiCatalogProvider::ReleaseIncremental(Namespace));
					return MakeToolResult(Released, false);
				}
				FApiCatalogProvider* Scoped = FApiCatalogProvider::GetIncremental(Namespace);
				if (!Scoped) return MakeToolError(TEXT("invalid namespace or incremental subscription capacity exceeded"));
				if (!EnsureCatalogReady(*Scoped, Error)) return MakeToolError(Error);
				const FApiCatalogIncrement Increment = Scoped->GetIncrement(Cursor, bReset);
				const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
				Result->SetStringField(TEXT("source"), TEXT("plugin_snapshot_diff"));
				Result->SetStringField(TEXT("cursor"), Increment.Cursor);
				Result->SetBoolField(TEXT("reset_required"), Increment.bResetRequired);
				Result->SetStringField(TEXT("reason"), Increment.Reason);
				Result->SetNumberField(TEXT("refresh_ms"), Increment.RefreshMilliseconds);
				if (Increment.bResetRequired)
				{
					FApiCatalogReadView FullView; FullView.Current = Increment.FullSnapshot;
					Query.bAllTiers = true;
					Query.Tier.Reset();
					Result->SetObjectField(TEXT("full_snapshot"), MakePageObject(Scoped->Search(Query, FullView), FullView.Current));
					Result->SetBoolField(TEXT("full_snapshot_paginated"), Increment.FullSnapshot.Symbols.Num() > Query.Limit);
				}
				else Result->SetObjectField(TEXT("delta"), MakeDeltaObject(Increment.Delta, Scoped->GetSnapshot().bApiTiersEnabled));
				return MakeToolResult(Result, false);
			}
			if (Name == TEXT("as_api_changes"))
			{
				FString Error;
				if (!ValidateSimpleArguments(Arguments, TEXT("since_snapshot_id"), Error))
				{
					return MakeToolError(Error);
				}
				FString SinceSnapshotId;
				const TSharedPtr<FJsonValue>* SinceValue = Arguments.IsValid()
					? Arguments->Values.Find(TEXT("since_snapshot_id"))
					: nullptr;
				if (!Arguments.IsValid()
					|| Arguments->Values.Num() != 1
					|| SinceValue == nullptr
					|| !SinceValue->IsValid()
					|| (*SinceValue)->Type != EJson::String
					|| !Arguments->TryGetStringField(TEXT("since_snapshot_id"), SinceSnapshotId)
					|| SinceSnapshotId.IsEmpty())
				{
					return MakeToolError(TEXT("since_snapshot_id is required and must be a non-empty string"));
				}
				const FApiCatalogReadView View = Provider.GetReadView();
				const FApiCatalogDelta Delta = Provider.GetChanges(View, SinceSnapshotId);
				const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
				Result->SetObjectField(TEXT("snapshot"), MakeSnapshotObject(View.Current));
				Result->SetObjectField(TEXT("delta"), MakeDeltaObject(Delta, View.Current.bApiTiersEnabled));
				return MakeToolResult(Result, false);
			}
			if (Name == TEXT("as_api_get") || Name == TEXT("as_api_explain"))
			{
				FString Error;
				if (!ValidateSimpleArguments(Arguments, TEXT("id"), Error))
				{
					return MakeToolError(Error);
				}
				FString Id;
				if (!Arguments.IsValid() || !Arguments->TryGetStringField(TEXT("id"), Id) || Id.IsEmpty())
				{
					return MakeToolError(TEXT("id is required"));
				}
				if (!EnsureCatalogReady(Provider, Error))
				{
					return MakeToolError(Error);
				}
				const FApiCatalogReadView View = Provider.GetReadView();
				FApiSymbol Symbol;
				if (!Provider.GetById(View, Id, Symbol))
				{
					return MakeToolError(TEXT("symbol was not present in the current catalog snapshot"));
				}
				const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
				Result->SetObjectField(TEXT("snapshot"), MakeSnapshotObject(View.Current));
				Result->SetObjectField(TEXT("symbol"), MakeSymbolObject(Symbol, View.Current.bApiTiersEnabled));
				if (Name == TEXT("as_api_explain"))
				{
					Result->SetStringField(TEXT("explanation"), Provider.Explain(View, Id));
				}
				return MakeToolResult(Result, false);
			}
			if (Name == TEXT("as_api_list"))
			{
				FApiQuery ValidatedQuery;
				FString ValidationError;
				if (!ApplyQueryArguments(Arguments, ValidatedQuery, ValidationError, true))
				{
					return MakeToolError(ValidationError);
				}
				FString ViewName = TEXT("modules");
				if (Arguments.IsValid())
				{
					Arguments->TryGetStringField(TEXT("view"), ViewName);
				}
				if (ViewName == TEXT("modules"))
				{
					if (!EnsureCatalogReady(Provider, ValidationError))
					{
						return MakeToolError(ValidationError);
					}
					const FApiCatalogReadView View = Provider.GetReadView();
					const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
					Result->SetObjectField(TEXT("snapshot"), MakeSnapshotObject(View.Current));
					FApiQuery ModuleQuery = ValidatedQuery;
					ModuleQuery.Offset = 0;
					ModuleQuery.Limit = MaxApiCatalogPageEntries;
					int32 Offset = 0;
					int32 HiddenCount = 0;
					TSet<FString> UniqueModules;
					while (true)
					{
						ModuleQuery.Offset = Offset;
						const FApiQueryPage Page = Provider.Search(ModuleQuery, View);
						if (Offset == 0)
						{
							HiddenCount = Page.HiddenCount;
						}
						for (const FApiSymbol& Symbol : Page.Symbols)
						{
							if (!Symbol.Module.IsEmpty())
							{
								UniqueModules.Add(Symbol.Module);
							}
						}
						if (Page.Symbols.IsEmpty() || Offset + Page.Symbols.Num() >= Page.TotalMatches)
						{
							break;
						}
						Offset += Page.Symbols.Num();
					}
					TArray<FString> SortedModules;
				for (const FString& Module : UniqueModules)
				{
					SortedModules.Add(Module);
				}
				SortedModules.Sort();
					TArray<TSharedPtr<FJsonValue>> Modules;
					for (const FString& Module : SortedModules)
					{
						Modules.Add(MakeShared<FJsonValueString>(Module));
					}
					Result->SetArrayField(TEXT("modules"), Modules);
					if (View.Current.bApiTiersEnabled)
					{
						Result->SetNumberField(TEXT("hidden_count"), HiddenCount);
					}
					return MakeToolResult(Result, false);
				}
				if (ViewName == TEXT("symbols") || ViewName == TEXT("types"))
				{
					FApiQuery Query;
					FString Error;
					if (!ApplyQueryArguments(Arguments, Query, Error, true))
					{
						return MakeToolError(Error);
					}
					if (ViewName == TEXT("types") && !Query.Kind.IsSet())
					{
						Query.Kind = EApiSymbolKind::Type;
					}
					if (!EnsureCatalogReady(Provider, Error))
					{
						return MakeToolError(Error);
					}
					const FApiCatalogReadView View = Provider.GetReadView();
					return MakeToolResult(MakePageObject(Provider.Search(Query, View), View.Current), false);
				}
				return MakeToolError(TEXT("view must be modules, symbols, or types"));
			}
			return MakeToolError(TEXT("unknown MCP tool name"));
		}
	}

	bool HandleMcpJsonRpcRequest(const FString& RequestJson, FString& OutResponseJson)
	{
		OutResponseJson.Reset();
		const EJsonRpcRequestRoot Root = ClassifyJsonRpcRequestRoot(RequestJson);
		if (Root == EJsonRpcRequestRoot::Invalid)
		{
			OutResponseJson = SerializeJson(MakeRpcError(nullptr, -32700, TEXT("parse error")));
			return false;
		}
		if (Root != EJsonRpcRequestRoot::Object)
		{
			OutResponseJson = SerializeJson(MakeRpcError(nullptr, -32600, TEXT("invalid request")));
			return false;
		}

		TSharedPtr<FJsonObject> Request;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RequestJson);
		if (!FJsonSerializer::Deserialize(Reader, Request) || !Request.IsValid())
		{
			OutResponseJson = SerializeJson(MakeRpcError(nullptr, -32700, TEXT("parse error")));
			return false;
		}

		const TSharedPtr<FJsonValue>* FoundId = Request->Values.Find(TEXT("id"));
		const TSharedPtr<FJsonValue> Id = FoundId != nullptr ? *FoundId : nullptr;
		const bool bNotification = FoundId == nullptr;
		const bool bValidRequestId = bNotification || (Id.IsValid()
			&& (Id->Type == EJson::String || Id->Type == EJson::Number || Id->Type == EJson::Null));
		if (!bValidRequestId)
		{
			OutResponseJson = SerializeJson(MakeRpcError(nullptr, -32600, TEXT("invalid request")));
			return false;
		}
		FString Version;
		FString Method;
		if (!Request->TryGetStringField(TEXT("jsonrpc"), Version) || Version != JsonRpcVersion
			|| !Request->TryGetStringField(TEXT("method"), Method) || Method.IsEmpty())
		{
			OutResponseJson = SerializeJson(MakeRpcError(Id, -32600, TEXT("invalid request")));
			return false;
		}

		const TSharedPtr<FJsonValue>* ParamsValue = Request->Values.Find(TEXT("params"));
		TSharedPtr<FJsonObject> Params;
		if (ParamsValue != nullptr)
		{
			const TSharedPtr<FJsonObject>* ParamsPointer = nullptr;
			if (!ParamsValue->IsValid() || (*ParamsValue)->Type != EJson::Object
				|| !Request->TryGetObjectField(TEXT("params"), ParamsPointer)
				|| ParamsPointer == nullptr || !(*ParamsPointer).IsValid())
			{
				OutResponseJson = SerializeJson(MakeRpcError(Id, -32602, TEXT("invalid params")));
				return false;
			}
			Params = *ParamsPointer;
		}
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		if (Method == TEXT("initialize"))
		{
			Result->SetStringField(TEXT("protocolVersion"), ProtocolVersion);
			const TSharedRef<FJsonObject> ServerInfo = MakeShared<FJsonObject>();
			ServerInfo->SetStringField(TEXT("name"), TEXT("angelscript-autobind-api"));
			ServerInfo->SetStringField(TEXT("version"), TEXT("0.1.0"));
			Result->SetObjectField(TEXT("serverInfo"), ServerInfo);
			const TSharedRef<FJsonObject> Capabilities = MakeShared<FJsonObject>();
			Capabilities->SetObjectField(TEXT("tools"), MakeShared<FJsonObject>());
			Result->SetObjectField(TEXT("capabilities"), Capabilities);
		}
		else if (Method == TEXT("tools/list"))
		{
			Result = MakeToolsList();
		}
		else if (Method == TEXT("tools/call"))
		{
			FString Name;
			const TSharedPtr<FJsonObject>* ArgumentsPointer = nullptr;
			TSharedPtr<FJsonObject> Arguments;
			bool bArgumentsProvided = false;
			bool bArgumentsObject = false;
			if (Params.IsValid())
			{
				Params->TryGetStringField(TEXT("name"), Name);
				const TSharedPtr<FJsonValue>* ArgumentsValue = Params->Values.Find(TEXT("arguments"));
				bArgumentsProvided = ArgumentsValue != nullptr;
				bArgumentsObject = bArgumentsProvided && (*ArgumentsValue).IsValid()
					&& (*ArgumentsValue)->Type == EJson::Object;
				if (bArgumentsObject
					&& Params->TryGetObjectField(TEXT("arguments"), ArgumentsPointer)
					&& ArgumentsPointer != nullptr)
				{
					Arguments = *ArgumentsPointer;
				}
			}
			if (Name.IsEmpty())
			{
				if (!bNotification)
				{
					OutResponseJson = SerializeJson(MakeRpcError(Id, -32602, TEXT("tools/call requires a tool name")));
				}
				return false;
			}
			Result = InvokeTool(Name, Arguments, bArgumentsProvided, bArgumentsObject);
		}
		else if (Method == TEXT("notifications/initialized"))
		{
			// Notifications without an id are handled by the common response
			// suppression below; an id makes this a normal JSON-RPC request.
		}
		else
		{
			if (!bNotification)
			{
				OutResponseJson = SerializeJson(MakeRpcError(Id, -32601, TEXT("method not found")));
			}
			return false;
		}

		if (!bNotification)
		{
			OutResponseJson = SerializeJson(MakeRpcResponse(Id, Result));
		}
		return true;
	}
}

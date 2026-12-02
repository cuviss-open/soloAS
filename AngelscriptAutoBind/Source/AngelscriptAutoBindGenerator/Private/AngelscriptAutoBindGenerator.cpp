// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindGenerator.h"

#include "Containers/StringConv.h"
#include "Misc/SecureHash.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Field.h"
#include "UObject/UnrealType.h"

namespace AngelscriptAutoBind
{
	namespace
	{
		constexpr int32 MaxScriptIdentityPartLength = 4096;
		constexpr int32 MaxRegistrationKeyLength = 512;

		FString MakeIdentity(const FSymbolDescription& Symbol)
		{
			const FString BaseIdentity = FString::Printf(
				TEXT("v1|module=%d:%s|name=%d:%s|signature=%d:%s|kind=%u"),
				Symbol.TargetModule.Len(),
				*Symbol.TargetModule,
				Symbol.QualifiedName.Len(),
				*Symbol.QualifiedName,
				Symbol.Signature.Len(),
				*Symbol.Signature,
				static_cast<uint32>(Symbol.Kind)
			);
			// P0/P1 binding identities are emitted by the tracked templates.
			// DeclaringModule is report provenance, not an AS registration identity.
			return BaseIdentity;
		}

		bool NormalizeScriptIdentityPart(const FString& Input, FString& Out)
		{
			Out = Input;
			Out.TrimStartAndEndInline();
			if (Out.IsEmpty() || Out.Len() > MaxScriptIdentityPartLength)
			{
				Out.Reset();
				return false;
			}

			FString Normalized;
			Normalized.Reserve(Out.Len());
			bool bPendingSpace = false;
			for (const TCHAR Character : Out)
			{
				if (Character < 0x20)
				{
					Out.Reset();
					return false;
				}
				if (FChar::IsWhitespace(Character))
				{
					bPendingSpace = true;
					continue;
				}
				if (bPendingSpace && !Normalized.IsEmpty())
				{
					Normalized.AppendChar(TEXT(' '));
				}
				bPendingSpace = false;
				Normalized.AppendChar(Character);
			}
			Out = MoveTemp(Normalized);
			return !Out.IsEmpty();
		}

		bool MakeScriptIdentity(const FSymbolDescription& Symbol, FString& OutIdentity)
		{
			FString Module;
			FString Name;
			FString Signature;
			if (!NormalizeScriptIdentityPart(Symbol.ScriptModule, Module)
				|| !NormalizeScriptIdentityPart(Symbol.ScriptQualifiedName, Name)
				|| !NormalizeScriptIdentityPart(Symbol.ScriptSignature, Signature))
			{
				OutIdentity.Reset();
				return false;
			}
			OutIdentity = FString::Printf(
				TEXT("v1|module=%d:%s|name=%d:%s|signature=%d:%s"),
				Module.Len(), *Module,
				Name.Len(), *Name,
				Signature.Len(), *Signature);
			return true;
		}

		FString MakeBoundedRegistrationKey(const FString& Identity)
		{
			const FString Prefix = TEXT("ASAB.Registration.");
			const FString FullKey = Prefix + Identity;
			if (FullKey.Len() <= MaxRegistrationKeyLength)
			{
				return FullKey;
			}

			FTCHARToUTF8 Utf8(*Identity);
			uint8 Digest[FSHA1::DigestSize];
			FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Digest);
			return Prefix + TEXT("sha1=") + BytesToHex(Digest, FSHA1::DigestSize).ToLower();
		}

		EAutoBindBindingKind GetBindingKind(ESymbolKind Kind)
		{
			switch (Kind)
			{
			case ESymbolKind::Type:
				return EAutoBindBindingKind::TypeDeclaration;
			case ESymbolKind::Function:
			case ESymbolKind::Method:
				return EAutoBindBindingKind::Function;
			case ESymbolKind::DataMember:
				return EAutoBindBindingKind::DataMember;
			default:
				return EAutoBindBindingKind::Unclassified;
			}
		}

		FString BoolToken(bool bValue)
		{
			return bValue ? TEXT("1") : TEXT("0");
		}

		UScriptStruct* FindGameplayTagsStruct(const TCHAR* StructName)
		{
			FString ReflectionName = StructName;
			ReflectionName.RemoveFromStart(TEXT("F"));
			const FString Path = FString::Printf(TEXT("/Script/GameplayTags.%s"), *ReflectionName);
			return FindObject<UScriptStruct>(nullptr, *Path);
		}

		FSymbolDescription MakeReflectedTypeSymbol(UScriptStruct* Struct)
		{
			FSymbolDescription Symbol;
			Symbol.TargetModule = TEXT("GameplayTags");
			Symbol.QualifiedName = FString(Struct->GetPrefixCPP()) + Struct->GetName();
			Symbol.Signature = TEXT("type");
			Symbol.ScriptModule = TEXT("GameplayTags");
			Symbol.ScriptQualifiedName = Symbol.QualifiedName;
			Symbol.ScriptSignature = TEXT("type");
			Symbol.Kind = ESymbolKind::Type;
			Symbol.Ownership = ESymbolOwnership::Value;
			Symbol.bPublic = true;
			Symbol.SourceDocumentation = Struct->GetToolTipText().ToString();
			Symbol.Reason = TEXT("retained as reflected evidence; registration remains with the curated GameplayTags bindings");
			Symbol.Disposition = ESymbolDisposition::Curated;
			if (Symbol.SourceDocumentation.IsEmpty())
			{
				Symbol.SourceDocumentation = FString::Printf(TEXT("Reflected GameplayTags type %s."), *Symbol.QualifiedName);
			}
			return Symbol;
		}

		void AddReflectedProperty(UScriptStruct* Struct, FReflectionInventory& Inventory, FProperty* Property)
		{
			FInventoryEntry Entry;
			const FString CppStructName = FString(Struct->GetPrefixCPP()) + Struct->GetName();
			Entry.Symbol.TargetModule = TEXT("GameplayTags");
			Entry.Symbol.QualifiedName = CppStructName + TEXT("::") + Property->GetName();
			Entry.Symbol.Signature = Property->GetCPPType();
			Entry.Symbol.ScriptModule = TEXT("GameplayTags");
			Entry.Symbol.ScriptQualifiedName = Entry.Symbol.QualifiedName;
			Entry.Symbol.ScriptSignature = Entry.Symbol.Signature;
			Entry.Symbol.Kind = ESymbolKind::DataMember;
			Entry.Symbol.Ownership = ESymbolOwnership::Value;
			Entry.Symbol.bPublic = false;
			Entry.Symbol.bBlueprintAccessible = Property->HasAnyPropertyFlags(CPF_BlueprintVisible);
			Entry.Symbol.bRead = true;
			Entry.Symbol.bWrite = !Property->HasAnyPropertyFlags(CPF_BlueprintReadOnly);
			Entry.Symbol.bConst = !Entry.Symbol.bWrite;
			Entry.Symbol.bArray = Property->IsA<FArrayProperty>();
			Entry.Symbol.bAlreadyReflected = true;
			Entry.Symbol.SourceDocumentation = Property->GetMetaData(TEXT("ToolTip"));
			if (Entry.Symbol.SourceDocumentation.IsEmpty())
			{
				Entry.Symbol.SourceDocumentation = FString::Printf(TEXT("Reflected property %s."), *Entry.Symbol.QualifiedName);
			}
			Entry.ReflectionPath = Struct->GetPathName() + TEXT(".") + Property->GetName();

			const FString PropertyName = Property->GetName();
			if (CppStructName == TEXT("FGameplayTag") && PropertyName == TEXT("TagName"))
			{
				Entry.Classification = EInventoryClassification::ExistingAccessor;
				Entry.Symbol.Disposition = ESymbolDisposition::Curated;
				Entry.Symbol.Reason = TEXT("existing accessor GetTagName covers this protected reflected member");
			}
			else if (CppStructName == TEXT("FGameplayTagContainer") && PropertyName == TEXT("GameplayTags"))
			{
				Entry.Classification = EInventoryClassification::Reflected;
				Entry.Symbol.Disposition = ESymbolDisposition::Curated;
				Entry.Symbol.Reason = TEXT("BlueprintReadWrite reflected property; C++ public access is not proven");
			}
			else if (CppStructName == TEXT("FGameplayTagContainer") && PropertyName == TEXT("ParentTags"))
			{
				Entry.Classification = EInventoryClassification::Unsupported;
				Entry.Symbol.Disposition = ESymbolDisposition::Unsupported;
				Entry.Symbol.Reason = TEXT("internal parent storage is not a public bindable member");
			}
			else if (CppStructName == TEXT("FGameplayTagQuery"))
			{
				Entry.Classification = EInventoryClassification::Unsupported;
				Entry.Symbol.Disposition = ESymbolDisposition::Unsupported;
				Entry.Symbol.Reason = TEXT("private query storage is implementation detail, not a public bindable member");
			}
			else
			{
				Entry.Classification = EInventoryClassification::Reflected;
				Entry.Symbol.Disposition = ESymbolDisposition::Curated;
				Entry.Symbol.Reason = TEXT("reflection proves metadata but not a C++ public access contract");
			}

			Inventory.Entries.Add(MoveTemp(Entry));
		}

		void AddReflectedType(UScriptStruct* Struct, FReflectionInventory& Inventory)
		{
			FInventoryEntry TypeEntry;
			TypeEntry.Symbol = MakeReflectedTypeSymbol(Struct);
			TypeEntry.Classification = EInventoryClassification::Reflected;
			TypeEntry.ReflectionPath = Struct->GetPathName();
			Inventory.Entries.Add(MoveTemp(TypeEntry));

			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				AddReflectedProperty(Struct, Inventory, *It);
			}
		}

		FString TypeBindingId(const FReflectionInventory& Inventory, const TCHAR* TypeName)
		{
			for (const FInventoryEntry& Entry : Inventory.Entries)
			{
				if (Entry.Symbol.Kind == ESymbolKind::Type && Entry.Symbol.QualifiedName == TypeName)
				{
					return MakeBindingId(Entry.Symbol);
				}
			}
			return FString();
		}

		void AddGameplayTagsCandidate(
			FReflectionInventory& Inventory,
			const TCHAR* TypeName,
			const TCHAR* MethodName,
			const TCHAR* Signature,
			const TCHAR* Documentation)
		{
			const FString TypeId = TypeBindingId(Inventory, TypeName);

			FInventoryEntry Entry;
			Entry.Symbol.TargetModule = TEXT("GameplayTags");
			Entry.Symbol.QualifiedName = FString(TypeName) + TEXT("::") + MethodName;
			Entry.Symbol.Signature = Signature;
			Entry.Symbol.ScriptModule = TEXT("GameplayTags");
			Entry.Symbol.ScriptQualifiedName = Entry.Symbol.QualifiedName;
			Entry.Symbol.ScriptSignature = Signature;
			Entry.Symbol.Kind = ESymbolKind::Method;
			Entry.Symbol.AdapterKind = TEXT("GameplayTagsMethod");
			Entry.Symbol.Ownership = ESymbolOwnership::Value;
			Entry.Symbol.bPublic = true;
			Entry.Symbol.bBlueprintAccessible = false;
			Entry.Symbol.bScriptOverrideable = false;
			Entry.Symbol.bConst = true;
			Entry.Symbol.SourceDocumentation = Documentation;
			Entry.ReflectionPath = FString::Printf(TEXT("GameplayTags public header: %s"), *Entry.Symbol.QualifiedName);
			if (!TypeId.IsEmpty())
			{
				Entry.Requires.Add(TypeId);
			}
			TArray<FString> MissingTypes;
			if (TypeId.IsEmpty())
			{
				MissingTypes.Add(FString::Printf(TEXT("required reflected owner type %s is unavailable"), TypeName));
			}
			if (FString(MethodName) == TEXT("GetByIndex"))
			{
				const FString ReturnTypeId = TypeBindingId(Inventory, TEXT("FGameplayTag"));
				if (!ReturnTypeId.IsEmpty())
				{
					Entry.Requires.Add(ReturnTypeId);
				}
				else
				{
					MissingTypes.Add(TEXT("required reflected return type FGameplayTag is unavailable"));
				}
			}
			if (!MissingTypes.IsEmpty())
			{
				Entry.Classification = EInventoryClassification::Unsupported;
				Entry.Symbol.Disposition = ESymbolDisposition::Unsupported;
				Entry.Symbol.Reason = FString::Join(MissingTypes, TEXT("; "));
				Inventory.bComplete = false;
				if (Inventory.Reason.IsEmpty())
				{
					Inventory.Reason = Entry.Symbol.Reason;
				}
			}
			else
			{
				Entry.Classification = EInventoryClassification::GeneratedCandidate;
				Entry.Symbol.Disposition = ESymbolDisposition::AutoBind;
				Entry.Symbol.Reason = TEXT("curated public C++ method candidate; reflection cannot enumerate methods");
			}
			Inventory.Entries.Add(MoveTemp(Entry));
		}
	}

	bool FAutoBindCanonicalCallSignature::IsValid(FString* OutReason) const
	{
		auto Fail = [OutReason](const TCHAR* Reason)
		{
			if (OutReason != nullptr)
			{
				*OutReason = Reason;
			}
			return false;
		};
		if (ReturnType.IsEmpty() || ReturnType == TEXT("unknown"))
		{
			return Fail(TEXT("unknown-return-type"));
		}
		if (Shape != EAutoBindCallShape::FreeFunction
			&& Shape != EAutoBindCallShape::Method
			&& Shape != EAutoBindCallShape::Event)
		{
			return Fail(TEXT("unknown-call-shape"));
		}
		if (CanonicalSignatureProfile != CanonicalSignatureProfileVersion
			|| HiddenCallTransformProfile != HiddenCallTransformProfileVersion)
		{
			return Fail(TEXT("unknown-name-transform-profile"));
		}
		auto IsCanonicalToken = [](const FString& Value)
		{
			if (Value.IsEmpty() || Value.TrimStartAndEnd() != Value || Value.Contains(TEXT("\n")) || Value.Contains(TEXT("\r")))
			{
				return false;
			}
			bool bPreviousWhitespace = false;
			for (const TCHAR Character : Value)
			{
				if (FChar::IsControl(Character) || (FChar::IsWhitespace(Character) && bPreviousWhitespace))
				{
					return false;
				}
				bPreviousWhitespace = FChar::IsWhitespace(Character);
			}
			return !Value.Equals(TEXT("unknown"), ESearchCase::IgnoreCase);
		};
		if (!IsCanonicalToken(ReturnType))
		{
			return Fail(TEXT("invalid-return-type"));
		}
		for (const FAutoBindCanonicalParameter& Parameter : Parameters)
		{
			if (!IsCanonicalToken(Parameter.Type))
			{
				return Fail(TEXT("unknown-parameter-type"));
			}
			if (Parameter.Direction != TEXT("in")
				&& Parameter.Direction != TEXT("out")
				&& Parameter.Direction != TEXT("inout"))
			{
				return Fail(TEXT("unknown-parameter-direction"));
			}
		}
		if (OutReason != nullptr)
		{
			OutReason->Reset();
		}
		return true;
	}

	FString FAutoBindCanonicalCallSignature::StableKey() const
	{
		FString Result = FString::Printf(
			TEXT("canonical-profile=%d:%s|hidden-transform=%d:%s|shape=%u|const=%u|return=%d:%s|params=%d"),
			CanonicalSignatureProfile.Len(), *CanonicalSignatureProfile,
			HiddenCallTransformProfile.Len(), *HiddenCallTransformProfile,
			static_cast<uint32>(Shape), bConst ? 1u : 0u,
			ReturnType.Len(), *ReturnType, Parameters.Num());
		for (const FAutoBindCanonicalParameter& Parameter : Parameters)
		{
			Result += FString::Printf(
				TEXT("|param=%d:%s|direction=%d:%s"),
				Parameter.Type.Len(), *Parameter.Type,
				Parameter.Direction.Len(), *Parameter.Direction);
		}
		return Result;
	}

	namespace
	{
		const TCHAR* NameDecisionToken(EAutoBindNameArbitrationDecision Decision)
		{
			switch (Decision)
			{
			case EAutoBindNameArbitrationDecision::GeneratedDirect: return TEXT("generated-direct");
			case EAutoBindNameArbitrationDecision::ReflectedFallback: return TEXT("reflected-fallback");
			case EAutoBindNameArbitrationDecision::OverloadCoexistence: return TEXT("overload-coexistence");
			case EAutoBindNameArbitrationDecision::GeneratedNativeSuffix: return TEXT("generated-native-suffix");
			case EAutoBindNameArbitrationDecision::Curated: return TEXT("curated");
			case EAutoBindNameArbitrationDecision::Unsupported: return TEXT("unsupported");
			default: return TEXT("unsupported");
			}
		}

		const TCHAR* NameSourceToken(ERuntimeScriptNameSource Source)
		{
			switch (Source)
			{
			case ERuntimeScriptNameSource::ScriptNameAlias: return TEXT("script-name-alias");
			case ERuntimeScriptNameSource::ScriptMethodAlias: return TEXT("script-method-alias");
			case ERuntimeScriptNameSource::PrefixStripped: return TEXT("prefix-stripped");
			case ERuntimeScriptNameSource::RuntimeOriginalFallback: return TEXT("runtime-original-fallback");
			default: return TEXT("original");
			}
		}

		bool IsEventOnly(const FAutoBindReflectedSurface& Surface)
		{
			return Surface.bFactsKnown && Surface.NameInput.bBlueprintEvent
				&& !Surface.bBlueprintCallable && !Surface.bBlueprintPure
				&& !Surface.bScriptCallable;
		}

		FString MakeArbitrationFingerprint(const FAutoBindNameArbitrationEntry& Entry)
		{
			const FString Data = FString::Printf(
				TEXT("v2|binding=%d:%s|cpp=%d:%s|owner=%d:%s|original=%d:%s|generated=%d:%s|final=%d:%s|reflected=%d:%s|name-source=%d:%s|signature=%d:%s|decision=%d:%s|reason=%d:%s|fallback=%u|event=%u|facts=%u|callable=%u|pure=%u|reflected-event=%u|script-callable=%u|executable=%u"),
				Entry.BindingId.Len(), *Entry.BindingId,
				Entry.CppQualifiedName.Len(), *Entry.CppQualifiedName,
				Entry.OwnerIdentity.Len(), *Entry.OwnerIdentity,
				Entry.OriginalName.Len(), *Entry.OriginalName,
				Entry.GeneratedName.Len(), *Entry.GeneratedName,
				Entry.FinalName.Len(), *Entry.FinalName,
				Entry.ReflectedName.Len(), *Entry.ReflectedName,
				Entry.NameSource.Len(), *Entry.NameSource,
				Entry.CanonicalSignature.Len(), *Entry.CanonicalSignature,
				static_cast<uint32>(Entry.Decision), NameDecisionToken(Entry.Decision),
				Entry.Reason.Len(), *Entry.Reason,
				Entry.bNameFallback ? 1u : 0u,
				Entry.bEventCollision ? 1u : 0u,
				Entry.bReflectedFactsKnown ? 1u : 0u,
				Entry.bReflectedBlueprintCallable ? 1u : 0u,
				Entry.bReflectedBlueprintPure ? 1u : 0u,
				Entry.bReflectedBlueprintEvent ? 1u : 0u,
				Entry.bReflectedScriptCallable ? 1u : 0u,
				Entry.bExecutable ? 1u : 0u);
			FTCHARToUTF8 Utf8(*Data);
			uint8 Digest[FSHA1::DigestSize];
			FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Digest);
			return FString(TEXT("ASAB.NameFingerprint.v1.sha1=")) + BytesToHex(Digest, FSHA1::DigestSize).ToLower();
		}

		bool IsSameGeneratedSurfaceKey(const FAutoBindGeneratedSurface& Left, const FAutoBindGeneratedSurface& Right)
		{
			return Left.OwnerIdentity == Right.OwnerIdentity
				&& Left.GeneratedName == Right.GeneratedName
				&& Left.Signature.StableKey() == Right.Signature.StableKey();
		}

		void AddDiagnostic(TArray<FString>* OutDiagnostics, const FString& Diagnostic)
		{
			if (OutDiagnostics != nullptr)
			{
				OutDiagnostics->Add(Diagnostic);
			}
		}
	}

	bool ResolveRuntimeScriptName(
		const FRuntimeScriptNameInput& Input,
		FRuntimeScriptNameResult& OutResult)
	{
		OutResult = FRuntimeScriptNameResult{};
		if (Input.OriginalName.IsEmpty())
		{
			return false;
		}
		for (const TCHAR Character : Input.OriginalName)
		{
			if (FChar::IsControl(Character))
			{
				return false;
			}
		}

		FString Name = Input.OriginalName;
		const bool bScriptNamePointerSelected = Input.bHasScriptNameMetadata;
		const bool bScriptMethodPointerSelected = !bScriptNamePointerSelected && Input.bHasScriptMethodMetadata;
		const FString& Alias = bScriptNamePointerSelected
			? Input.ScriptNameMetadata
			: Input.ScriptMethodMetadata;
		if ((bScriptNamePointerSelected || bScriptMethodPointerSelected) && !Alias.IsEmpty())
		{
			for (const TCHAR Character : Alias)
			{
					if (FChar::IsControl(Character))
				{
					OutResult.FinalName.Reset();
					return false;
				}
			}
			int32 SemicolonIndex = INDEX_NONE;
			if (Alias.FindChar(TEXT(';'), SemicolonIndex))
			{
				Name = Alias.Left(SemicolonIndex);
			}
			else
			{
				Name = Alias;
			}
			OutResult.Source = bScriptNamePointerSelected
				? ERuntimeScriptNameSource::ScriptNameAlias
				: ERuntimeScriptNameSource::ScriptMethodAlias;
			OutResult.FinalName = Name;
			return !Name.IsEmpty();
		}

		bool bChangedName = false;
		bChangedName |= Name.RemoveFromStart(TEXT("K2_"));
		bChangedName |= Name.RemoveFromStart(TEXT("BP_"));
		bChangedName |= Name.RemoveFromStart(TEXT("AS_"));
		if (Input.bBlueprintEvent)
		{
			bChangedName |= Name.RemoveFromStart(TEXT("Received_"));
			bChangedName |= Name.RemoveFromStart(TEXT("Receive"));
		}
		if (Name.IsEmpty())
		{
			return false;
		}
		OutResult.bPrefixOrEventPrefixRemoved = bChangedName;
		OutResult.Source = bChangedName
			? ERuntimeScriptNameSource::PrefixStripped
			: ERuntimeScriptNameSource::Original;
		bool bHasCallablePeerMatch = false;
		if (bChangedName)
		{
			for (const FRuntimeScriptNameInput::FPeer& Peer : Input.OwnerPeers)
			{
				if (Peer.RawName != Name)
				{
					continue;
				}
				if (Input.FunctionIdentity.IsEmpty() || Peer.FunctionIdentity.IsEmpty())
				{
					return false;
				}
				if (Peer.FunctionIdentity == Input.FunctionIdentity)
				{
					continue;
				}
				if (!Peer.bFactsKnown)
				{
					return false;
				}
				bHasCallablePeerMatch |= Peer.bBlueprintCallable
					|| Peer.bBlueprintPure || Peer.bBlueprintEvent || Peer.bScriptCallable;
			}
		}
		if (bChangedName && bHasCallablePeerMatch)
		{
			Name = Input.OriginalName;
			OutResult.Source = ERuntimeScriptNameSource::RuntimeOriginalFallback;
			OutResult.bUsedRuntimeOriginalFallback = true;
		}
		OutResult.FinalName = Name;
		return !Name.IsEmpty();
	}

	bool BuildNameArbitration(
		const TArray<FAutoBindReflectedSurface>& ReflectedSurfaces,
		const TArray<FAutoBindGeneratedSurface>& GeneratedSurfaces,
		TArray<FAutoBindNameArbitrationEntry>& OutEntries,
		TArray<FString>* OutDiagnostics)
	{
		OutEntries.Reset();
		bool bValid = true;
		TArray<FAutoBindReflectedSurface> Reflected = ReflectedSurfaces;
		for (FAutoBindReflectedSurface& Surface : Reflected)
		{
			FString SignatureReason;
			const bool bSignatureValid = Surface.Signature.IsValid(&SignatureReason);
			const bool bNameValid = ResolveRuntimeScriptName(Surface.NameInput, Surface.ResolvedName);
			if (Surface.OwnerIdentity.IsEmpty() || !Surface.bFactsKnown || !bSignatureValid || !bNameValid)
			{
				FString Diagnostic = TEXT("unknown-reflected-surface");
				if (!Surface.bFactsKnown)
				{
					Diagnostic = TEXT("unknown-reflected-facts");
				}
				else if (!bSignatureValid && !SignatureReason.IsEmpty())
				{
					Diagnostic = SignatureReason;
				}
				else if (!bNameValid)
				{
					Diagnostic = TEXT("invalid-reflected-script-name");
				}
				AddDiagnostic(OutDiagnostics, Diagnostic);
				bValid = false;
			}
		}
		Reflected.Sort([](const FAutoBindReflectedSurface& Left, const FAutoBindReflectedSurface& Right)
		{
			if (Left.OwnerIdentity != Right.OwnerIdentity) return Left.OwnerIdentity < Right.OwnerIdentity;
			if (Left.ResolvedName.FinalName != Right.ResolvedName.FinalName) return Left.ResolvedName.FinalName < Right.ResolvedName.FinalName;
			if (Left.Signature.StableKey() != Right.Signature.StableKey()) return Left.Signature.StableKey() < Right.Signature.StableKey();
		if (Left.CppQualifiedName != Right.CppQualifiedName) return Left.CppQualifiedName < Right.CppQualifiedName;
		return Left.NameInput.FunctionIdentity < Right.NameInput.FunctionIdentity;
		});

		TArray<FAutoBindGeneratedSurface> SortedGenerated = GeneratedSurfaces;
		SortedGenerated.Sort([](const FAutoBindGeneratedSurface& Left, const FAutoBindGeneratedSurface& Right)
		{
			if (Left.OwnerIdentity != Right.OwnerIdentity) return Left.OwnerIdentity < Right.OwnerIdentity;
			if (Left.GeneratedName != Right.GeneratedName) return Left.GeneratedName < Right.GeneratedName;
			if (Left.Signature.StableKey() != Right.Signature.StableKey()) return Left.Signature.StableKey() < Right.Signature.StableKey();
			return Left.BindingId < Right.BindingId;
		});

		for (int32 Index = 0; Index < SortedGenerated.Num(); ++Index)
		{
			const FAutoBindGeneratedSurface& Candidate = SortedGenerated[Index];
			FAutoBindNameArbitrationEntry Entry;
			Entry.BindingId = Candidate.BindingId;
			Entry.OwnerIdentity = Candidate.OwnerIdentity;
			Entry.CppQualifiedName = Candidate.CppQualifiedName;
			Entry.OriginalName = Candidate.OriginalName;
			Entry.GeneratedName = Candidate.GeneratedName;
			Entry.FinalName = Candidate.GeneratedName;
			Entry.NameSource = TEXT("generated-candidate");
			Entry.CanonicalSignature = Candidate.Signature.StableKey();
			Entry.Decision = EAutoBindNameArbitrationDecision::GeneratedDirect;
			Entry.Reason = TEXT("no-name-collision");
			Entry.bExecutable = true;
			FString SignatureReason;
			const bool bSignatureValid = Candidate.Signature.IsValid(&SignatureReason);

			if (Candidate.BindingId.IsEmpty() || Candidate.OwnerIdentity.IsEmpty()
				|| Candidate.CppQualifiedName.IsEmpty() || Candidate.GeneratedName.IsEmpty()
				|| !Candidate.bFinalNameKnown
				|| Candidate.NameTransformProfile != RuntimeScriptNameProfile
				|| !bSignatureValid)
			{
				Entry.Decision = EAutoBindNameArbitrationDecision::Unsupported;
				if (!Candidate.bFinalNameKnown)
				{
					Entry.Reason = TEXT("unknown-final-script-name");
				}
				else if (Candidate.NameTransformProfile != RuntimeScriptNameProfile)
				{
					Entry.Reason = TEXT("unknown-name-transform-profile");
				}
				else if (!bSignatureValid && !SignatureReason.IsEmpty())
				{
					Entry.Reason = SignatureReason;
				}
				else
				{
					Entry.Reason = TEXT("unknown-generated-surface");
				}
				Entry.bExecutable = false;
				AddDiagnostic(OutDiagnostics, Entry.Reason);
				bValid = false;
			}
			else if (!bValid && Reflected.Num() > 0)
			{
				Entry.Decision = EAutoBindNameArbitrationDecision::Unsupported;
				Entry.Reason = TEXT("unknown-reflected-surface");
				Entry.bExecutable = false;
			}
			else
			{
				bool bDuplicateGenerated = false;
				for (int32 OtherIndex = 0; OtherIndex < SortedGenerated.Num(); ++OtherIndex)
				{
					if (OtherIndex != Index && IsSameGeneratedSurfaceKey(Candidate, SortedGenerated[OtherIndex]))
					{
						bDuplicateGenerated = true;
						break;
					}
				}
				if (bDuplicateGenerated)
				{
					Entry.Decision = EAutoBindNameArbitrationDecision::Curated;
					Entry.Reason = TEXT("duplicate-generated-surface");
					Entry.bExecutable = false;
				}
				else
				{
					bool bSameSignatureCollision = false;
					bool bEventOnlyCollision = false;
					bool bNonEventSameSignatureCollision = false;
					bool bOverloadCollision = false;
					for (const FAutoBindReflectedSurface& Surface : Reflected)
					{
						if (Surface.OwnerIdentity != Candidate.OwnerIdentity
							|| Surface.ResolvedName.FinalName != Candidate.GeneratedName)
						{
							continue;
						}
						if (Surface.Signature == Candidate.Signature)
						{
							// Reflected evidence belongs to the same-signature arbitration
							// path.  A different-signature peer is only an overload and
							// must not alter the generated candidate's fingerprint.
							Entry.bReflectedFactsKnown = Surface.bFactsKnown;
							Entry.bReflectedBlueprintCallable = Surface.bBlueprintCallable;
							Entry.bReflectedBlueprintPure = Surface.bBlueprintPure;
							Entry.bReflectedBlueprintEvent = Surface.NameInput.bBlueprintEvent;
							Entry.bReflectedScriptCallable = Surface.bScriptCallable;
							bSameSignatureCollision = true;
							if (IsEventOnly(Surface))
							{
								bEventOnlyCollision = true;
							}
							else
							{
								bNonEventSameSignatureCollision = true;
							}
							Entry.ReflectedName = Surface.ResolvedName.FinalName;
							Entry.NameSource = NameSourceToken(Surface.ResolvedName.Source);
							Entry.bNameFallback |= Surface.ResolvedName.bUsedRuntimeOriginalFallback;
						}
						else
						{
							bOverloadCollision = true;
						}
					}

					if (bSameSignatureCollision && bEventOnlyCollision && !bNonEventSameSignatureCollision)
					{
						if (Candidate.OriginalName.EndsWith(TEXT("_Native")))
						{
							Entry.Decision = EAutoBindNameArbitrationDecision::Curated;
							Entry.Reason = TEXT("native-name-collision");
							Entry.bExecutable = false;
							Entry.bEventCollision = true;
						}
						else
						{
						const FString NativeName = Candidate.OriginalName.IsEmpty()
							? Candidate.GeneratedName + TEXT("_Native")
							: Candidate.OriginalName + TEXT("_Native");
						bool bNativeNameOccupied = false;
						for (const FAutoBindReflectedSurface& Surface : Reflected)
						{
							bNativeNameOccupied |= Surface.OwnerIdentity == Candidate.OwnerIdentity
								&& Surface.ResolvedName.FinalName == NativeName;
						}
						for (int32 OtherIndex = 0; OtherIndex < SortedGenerated.Num(); ++OtherIndex)
						{
							bNativeNameOccupied |= OtherIndex != Index
								&& SortedGenerated[OtherIndex].OwnerIdentity == Candidate.OwnerIdentity
								&& SortedGenerated[OtherIndex].GeneratedName == NativeName;
						}
						if (bNativeNameOccupied)
						{
							Entry.Decision = EAutoBindNameArbitrationDecision::Curated;
							Entry.Reason = TEXT("native-name-collision");
							Entry.bExecutable = false;
							Entry.bEventCollision = true;
						}
						else
						{
							Entry.Decision = EAutoBindNameArbitrationDecision::GeneratedNativeSuffix;
							Entry.Reason = TEXT("event-collision-native-suffix");
							Entry.FinalName = NativeName;
							Entry.NameSource = TEXT("generated-native-suffix");
							Entry.bEventCollision = true;
						}
						}
					}
					else if (bSameSignatureCollision)
					{
						Entry.Decision = EAutoBindNameArbitrationDecision::ReflectedFallback;
						Entry.Reason = TEXT("name-collision-with-reflected");
						Entry.bExecutable = false;
					}
					else if (bOverloadCollision)
					{
						Entry.Decision = EAutoBindNameArbitrationDecision::OverloadCoexistence;
						Entry.Reason = TEXT("name-collision-overload-coexistence");
					}
				}
			}
			OutEntries.Add(MoveTemp(Entry));
		}

		// A final name is a registration identity: no two generated entries may
		// claim it with the same signature, and native suffix collisions are
		// rejected as a group rather than choosing a winner.
		for (int32 LeftIndex = 0; LeftIndex < OutEntries.Num(); ++LeftIndex)
		{
			for (int32 RightIndex = LeftIndex + 1; RightIndex < OutEntries.Num(); ++RightIndex)
			{
				FAutoBindNameArbitrationEntry& Left = OutEntries[LeftIndex];
				FAutoBindNameArbitrationEntry& Right = OutEntries[RightIndex];
				const bool bSameFinalIdentity = Left.OwnerIdentity == Right.OwnerIdentity
					&& Left.FinalName == Right.FinalName
					&& Left.CanonicalSignature == Right.CanonicalSignature;
				const bool bNativeFinalCollision = Left.OwnerIdentity == Right.OwnerIdentity
					&& Left.FinalName == Right.FinalName
					&& Left.Decision == EAutoBindNameArbitrationDecision::GeneratedNativeSuffix
					&& Right.Decision == EAutoBindNameArbitrationDecision::GeneratedNativeSuffix;
				if (bSameFinalIdentity || bNativeFinalCollision)
				{
					Left.Decision = EAutoBindNameArbitrationDecision::Curated;
					Left.Reason = bNativeFinalCollision ? TEXT("native-name-collision") : TEXT("duplicate-generated-surface");
					Left.bExecutable = false;
					Right.Decision = EAutoBindNameArbitrationDecision::Curated;
					Right.Reason = Left.Reason;
					Right.bExecutable = false;
				}
			}
		}

		for (FAutoBindNameArbitrationEntry& Entry : OutEntries)
		{
			Entry.Fingerprint = MakeArbitrationFingerprint(Entry);
		}
		if (OutDiagnostics != nullptr)
		{
			OutDiagnostics->Sort();
		}
		return bValid;
	}

	void FAutoBindNameManifest::SortDeterministically()
	{
		Entries.Sort([](const FAutoBindNameArbitrationEntry& Left, const FAutoBindNameArbitrationEntry& Right)
		{
			if (Left.OwnerIdentity != Right.OwnerIdentity) return Left.OwnerIdentity < Right.OwnerIdentity;
			if (Left.CppQualifiedName != Right.CppQualifiedName) return Left.CppQualifiedName < Right.CppQualifiedName;
			if (Left.CanonicalSignature != Right.CanonicalSignature) return Left.CanonicalSignature < Right.CanonicalSignature;
			return Left.BindingId < Right.BindingId;
		});
		Diagnostics.Sort();
	}

	bool FAutoBindNameManifest::Validate(TArray<FString>* OutDiagnostics, bool bRequireCurrentProfile) const
	{
		if (!bValid)
		{
			AddDiagnostic(OutDiagnostics, TEXT("manifest-not-valid"));
			return false;
		}
		if (SchemaVersion != 2)
		{
			AddDiagnostic(OutDiagnostics, TEXT("unknown-manifest-schema"));
			return false;
		}
		if (Profile.IsEmpty() || (bRequireCurrentProfile && Profile != RuntimeScriptNameProfile)
			|| (!bRequireCurrentProfile && (!Profile.StartsWith(TEXT("haze-")) || !Profile.EndsWith(TEXT("-v1")))))
		{
			AddDiagnostic(OutDiagnostics, TEXT("unknown-name-transform-profile"));
			return false;
		}
		TSet<FString> Identities;
		FAutoBindNameManifestCounts RecomputedCounts;
		for (const FAutoBindNameArbitrationEntry& Entry : Entries)
		{
			if (Entry.BindingId.IsEmpty() || Entry.OwnerIdentity.IsEmpty() || Entry.CppQualifiedName.IsEmpty()
				|| Entry.OriginalName.IsEmpty() || Entry.GeneratedName.IsEmpty() || Entry.FinalName.IsEmpty()
				|| Entry.NameSource.IsEmpty()
				|| Entry.CanonicalSignature.IsEmpty() || Entry.Fingerprint.IsEmpty())
			{
				AddDiagnostic(OutDiagnostics, TEXT("invalid-manifest-entry"));
				return false;
			}
			if (Entry.Fingerprint != MakeArbitrationFingerprint(Entry))
			{
				AddDiagnostic(OutDiagnostics, TEXT("manifest-fingerprint-mismatch"));
				return false;
			}
			if (Identities.Contains(Entry.BindingId))
			{
				AddDiagnostic(OutDiagnostics, TEXT("duplicate-manifest-binding-id"));
				return false;
			}
			Identities.Add(Entry.BindingId);
			switch (Entry.Decision)
			{
			case EAutoBindNameArbitrationDecision::GeneratedDirect:
				++RecomputedCounts.GeneratedDirect;
				if (!Entry.bExecutable || Entry.FinalName != Entry.GeneratedName || Entry.NameSource != TEXT("generated-candidate")
					|| !Entry.ReflectedName.IsEmpty() || Entry.bEventCollision || Entry.bNameFallback)
				{
					AddDiagnostic(OutDiagnostics, TEXT("invalid-generated-direct-entry"));
					return false;
				}
				break;
			case EAutoBindNameArbitrationDecision::ReflectedFallback:
				++RecomputedCounts.ReflectedFallback;
				// bNameFallback records only Runtime's original-name fallback; it is
				// orthogonal to reflection priority for a same-signature collision.
				if (Entry.bExecutable || Entry.FinalName != Entry.GeneratedName || Entry.ReflectedName.IsEmpty()
					|| Entry.Reason != TEXT("name-collision-with-reflected"))
				{
					AddDiagnostic(OutDiagnostics, TEXT("invalid-reflected-fallback-entry"));
					return false;
				}
				break;
			case EAutoBindNameArbitrationDecision::OverloadCoexistence:
				++RecomputedCounts.OverloadCoexistence;
				if (!Entry.bExecutable || Entry.FinalName != Entry.GeneratedName || Entry.NameSource != TEXT("generated-candidate")
					|| Entry.Reason != TEXT("name-collision-overload-coexistence"))
				{
					AddDiagnostic(OutDiagnostics, TEXT("invalid-overload-entry"));
					return false;
				}
				break;
			case EAutoBindNameArbitrationDecision::GeneratedNativeSuffix:
				++RecomputedCounts.GeneratedNativeSuffix;
				if (!Entry.bExecutable || !Entry.bEventCollision || Entry.NameSource != TEXT("generated-native-suffix")
					|| Entry.OriginalName.EndsWith(TEXT("_Native"))
					|| Entry.FinalName != Entry.OriginalName + TEXT("_Native") || Entry.Reason != TEXT("event-collision-native-suffix"))
				{
					AddDiagnostic(OutDiagnostics, TEXT("invalid-native-suffix-entry"));
					return false;
				}
				break;
			case EAutoBindNameArbitrationDecision::Curated:
				++RecomputedCounts.Curated;
				if (Entry.bExecutable || (Entry.Reason != TEXT("duplicate-generated-surface") && Entry.Reason != TEXT("native-name-collision")))
				{
					AddDiagnostic(OutDiagnostics, TEXT("invalid-curated-entry"));
					return false;
				}
				break;
			case EAutoBindNameArbitrationDecision::Unsupported:
				++RecomputedCounts.Unsupported;
				if (Entry.bExecutable)
				{
					AddDiagnostic(OutDiagnostics, TEXT("invalid-unsupported-entry"));
					return false;
				}
				break;
			default:
				AddDiagnostic(OutDiagnostics, TEXT("unknown-manifest-decision"));
				return false;
			}
		}
		if (RecomputedCounts.GeneratedDirect != Counts.GeneratedDirect
			|| RecomputedCounts.ReflectedFallback != Counts.ReflectedFallback
			|| RecomputedCounts.OverloadCoexistence != Counts.OverloadCoexistence
			|| RecomputedCounts.GeneratedNativeSuffix != Counts.GeneratedNativeSuffix
			|| RecomputedCounts.Curated != Counts.Curated
			|| RecomputedCounts.Unsupported != Counts.Unsupported
			|| !RecomputedCounts.IsConserved(Entries.Num()))
		{
			AddDiagnostic(OutDiagnostics, TEXT("manifest-bucket-not-conserved"));
			return false;
		}
		return true;
	}

	FString FAutoBindNameManifest::Serialize() const
	{
		TArray<FString> ValidationDiagnostics;
		if (!bValid || !Validate(&ValidationDiagnostics, !bHasBaseline))
		{
			return FString();
		}
		FAutoBindNameManifest Sorted = *this;
		Sorted.SortDeterministically();
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetNumberField(TEXT("schemaVersion"), Sorted.SchemaVersion);
		Root->SetStringField(TEXT("profile"), Sorted.Profile);
		Root->SetBoolField(TEXT("valid"), Sorted.bValid);
		Root->SetBoolField(TEXT("hasBaseline"), Sorted.bHasBaseline);
		Root->SetStringField(TEXT("reason"), Sorted.Reason);

		TArray<TSharedPtr<FJsonValue>> DiagnosticValues;
		for (const FString& Diagnostic : Sorted.Diagnostics)
		{
			DiagnosticValues.Add(MakeShared<FJsonValueString>(Diagnostic));
		}
		Root->SetArrayField(TEXT("diagnostics"), DiagnosticValues);

		TSharedRef<FJsonObject> JsonCountObject = MakeShared<FJsonObject>();
		JsonCountObject->SetNumberField(TEXT("generatedDirect"), Sorted.Counts.GeneratedDirect);
		JsonCountObject->SetNumberField(TEXT("reflectedFallback"), Sorted.Counts.ReflectedFallback);
		JsonCountObject->SetNumberField(TEXT("overloadCoexistence"), Sorted.Counts.OverloadCoexistence);
		JsonCountObject->SetNumberField(TEXT("generatedNativeSuffix"), Sorted.Counts.GeneratedNativeSuffix);
		JsonCountObject->SetNumberField(TEXT("curated"), Sorted.Counts.Curated);
		JsonCountObject->SetNumberField(TEXT("unsupported"), Sorted.Counts.Unsupported);
		Root->SetObjectField(TEXT("counts"), JsonCountObject);

		TArray<TSharedPtr<FJsonValue>> EntryValues;
		for (const FAutoBindNameArbitrationEntry& Entry : Sorted.Entries)
		{
			TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
			Value->SetStringField(TEXT("bindingId"), Entry.BindingId);
			Value->SetStringField(TEXT("ownerIdentity"), Entry.OwnerIdentity);
			Value->SetStringField(TEXT("cppQualifiedName"), Entry.CppQualifiedName);
			Value->SetStringField(TEXT("originalName"), Entry.OriginalName);
			Value->SetStringField(TEXT("generatedName"), Entry.GeneratedName);
			Value->SetStringField(TEXT("finalName"), Entry.FinalName);
			Value->SetStringField(TEXT("reflectedName"), Entry.ReflectedName);
			Value->SetStringField(TEXT("nameSource"), Entry.NameSource);
			Value->SetStringField(TEXT("canonicalSignature"), Entry.CanonicalSignature);
			Value->SetNumberField(TEXT("decision"), static_cast<uint8>(Entry.Decision));
			Value->SetStringField(TEXT("reason"), Entry.Reason);
			Value->SetStringField(TEXT("fingerprint"), Entry.Fingerprint);
			Value->SetBoolField(TEXT("nameFallback"), Entry.bNameFallback);
			Value->SetBoolField(TEXT("eventCollision"), Entry.bEventCollision);
			Value->SetBoolField(TEXT("reflectedFactsKnown"), Entry.bReflectedFactsKnown);
			Value->SetBoolField(TEXT("reflectedBlueprintCallable"), Entry.bReflectedBlueprintCallable);
			Value->SetBoolField(TEXT("reflectedBlueprintPure"), Entry.bReflectedBlueprintPure);
			Value->SetBoolField(TEXT("reflectedBlueprintEvent"), Entry.bReflectedBlueprintEvent);
			Value->SetBoolField(TEXT("reflectedScriptCallable"), Entry.bReflectedScriptCallable);
			Value->SetBoolField(TEXT("executable"), Entry.bExecutable);
			EntryValues.Add(MakeShared<FJsonValueObject>(Value));
		}
		Root->SetArrayField(TEXT("entries"), EntryValues);

		FString JsonText;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonText);
		return FJsonSerializer::Serialize(Root, Writer) ? JsonText : FString();
	}

	bool FAutoBindNameManifest::Deserialize(
		const FString& JsonText,
		FAutoBindNameManifest& OutManifest,
		TArray<FString>* OutDiagnostics)
	{
		OutManifest = FAutoBindNameManifest{};
		TArray<FString> Diagnostics;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			AddDiagnostic(OutDiagnostics, TEXT("manifest-json-parse-failed"));
			return false;
		}
		auto RequireString = [&Diagnostics](const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, FString& Out)
		{
			if (!Object.IsValid() || !Object->TryGetStringField(Name, Out))
			{
				Diagnostics.Add(FString::Printf(TEXT("manifest-missing-string:%s"), Name));
				return false;
			}
			return true;
		};
		auto RequireBool = [&Diagnostics](const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, bool& Out)
		{
			if (!Object.IsValid() || !Object->TryGetBoolField(Name, Out))
			{
				Diagnostics.Add(FString::Printf(TEXT("manifest-missing-bool:%s"), Name));
				return false;
			}
			return true;
		};
		auto RequireNumber = [&Diagnostics](const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, int32& Out)
		{
			double Number = 0.0;
			if (!Object.IsValid() || !Object->TryGetNumberField(Name, Number)
				|| !FMath::IsFinite(Number) || FMath::FloorToDouble(Number) != Number
				|| Number < 0.0 || Number > static_cast<double>(MAX_int32))
			{
				Diagnostics.Add(FString::Printf(TEXT("manifest-missing-number:%s"), Name));
				return false;
			}
			Out = static_cast<int32>(Number);
			return true;
		};

		int32 SchemaVersion = 0;
		bool bValid = false;
		bool bOk = RequireNumber(Root, TEXT("schemaVersion"), SchemaVersion);
		bOk &= RequireString(Root, TEXT("profile"), OutManifest.Profile);
		bOk &= RequireBool(Root, TEXT("valid"), bValid);
		bOk &= RequireBool(Root, TEXT("hasBaseline"), OutManifest.bHasBaseline);
		bOk &= RequireString(Root, TEXT("reason"), OutManifest.Reason);
		OutManifest.SchemaVersion = SchemaVersion;
		OutManifest.bValid = bValid;
		if (!bOk || SchemaVersion != 2 || !bValid)
		{
			Diagnostics.Add(SchemaVersion != 2 ? TEXT("unknown-manifest-schema") : TEXT("manifest-is-not-valid"));
		}

		const TArray<TSharedPtr<FJsonValue>>* DiagnosticValues = nullptr;
		if (!Root->TryGetArrayField(TEXT("diagnostics"), DiagnosticValues) || DiagnosticValues == nullptr)
		{
			Diagnostics.Add(TEXT("manifest-missing-diagnostics"));
			bOk = false;
		}
		else
		{
			for (const TSharedPtr<FJsonValue>& Value : *DiagnosticValues)
			{
				if (!Value.IsValid() || Value->Type != EJson::String)
				{
					Diagnostics.Add(TEXT("manifest-invalid-diagnostics"));
					bOk = false;
					break;
				}
				OutManifest.Diagnostics.Add(Value->AsString());
			}
		}

		const TSharedPtr<FJsonObject>* CountsObject = nullptr;
		if (!Root->TryGetObjectField(TEXT("counts"), CountsObject) || CountsObject == nullptr || !CountsObject->IsValid())
		{
			Diagnostics.Add(TEXT("manifest-missing-counts"));
			bOk = false;
		}
		else
		{
			bOk &= RequireNumber(*CountsObject, TEXT("generatedDirect"), OutManifest.Counts.GeneratedDirect);
			bOk &= RequireNumber(*CountsObject, TEXT("reflectedFallback"), OutManifest.Counts.ReflectedFallback);
			bOk &= RequireNumber(*CountsObject, TEXT("overloadCoexistence"), OutManifest.Counts.OverloadCoexistence);
			bOk &= RequireNumber(*CountsObject, TEXT("generatedNativeSuffix"), OutManifest.Counts.GeneratedNativeSuffix);
			bOk &= RequireNumber(*CountsObject, TEXT("curated"), OutManifest.Counts.Curated);
			bOk &= RequireNumber(*CountsObject, TEXT("unsupported"), OutManifest.Counts.Unsupported);
		}

		const TArray<TSharedPtr<FJsonValue>>* EntryValues = nullptr;
		if (!Root->TryGetArrayField(TEXT("entries"), EntryValues) || EntryValues == nullptr)
		{
			Diagnostics.Add(TEXT("manifest-missing-entries"));
			bOk = false;
		}
		else
		{
			for (const TSharedPtr<FJsonValue>& EntryValue : *EntryValues)
			{
				const TSharedPtr<FJsonObject> EntryObject = EntryValue.IsValid() ? EntryValue->AsObject() : nullptr;
				if (!EntryObject.IsValid())
				{
					Diagnostics.Add(TEXT("manifest-invalid-entry-object"));
					bOk = false;
					continue;
				}
				FAutoBindNameArbitrationEntry Entry;
				int32 Decision = 0;
				bool EntryOk = RequireString(EntryObject, TEXT("bindingId"), Entry.BindingId);
				EntryOk &= RequireString(EntryObject, TEXT("ownerIdentity"), Entry.OwnerIdentity);
				EntryOk &= RequireString(EntryObject, TEXT("cppQualifiedName"), Entry.CppQualifiedName);
				EntryOk &= RequireString(EntryObject, TEXT("originalName"), Entry.OriginalName);
				EntryOk &= RequireString(EntryObject, TEXT("generatedName"), Entry.GeneratedName);
				EntryOk &= RequireString(EntryObject, TEXT("finalName"), Entry.FinalName);
				EntryOk &= RequireString(EntryObject, TEXT("reflectedName"), Entry.ReflectedName);
				EntryOk &= RequireString(EntryObject, TEXT("nameSource"), Entry.NameSource);
				EntryOk &= RequireString(EntryObject, TEXT("canonicalSignature"), Entry.CanonicalSignature);
				EntryOk &= RequireNumber(EntryObject, TEXT("decision"), Decision);
				EntryOk &= RequireString(EntryObject, TEXT("reason"), Entry.Reason);
				EntryOk &= RequireString(EntryObject, TEXT("fingerprint"), Entry.Fingerprint);
				EntryOk &= RequireBool(EntryObject, TEXT("nameFallback"), Entry.bNameFallback);
				EntryOk &= RequireBool(EntryObject, TEXT("eventCollision"), Entry.bEventCollision);
				EntryOk &= RequireBool(EntryObject, TEXT("reflectedFactsKnown"), Entry.bReflectedFactsKnown);
				EntryOk &= RequireBool(EntryObject, TEXT("reflectedBlueprintCallable"), Entry.bReflectedBlueprintCallable);
				EntryOk &= RequireBool(EntryObject, TEXT("reflectedBlueprintPure"), Entry.bReflectedBlueprintPure);
				EntryOk &= RequireBool(EntryObject, TEXT("reflectedBlueprintEvent"), Entry.bReflectedBlueprintEvent);
				EntryOk &= RequireBool(EntryObject, TEXT("reflectedScriptCallable"), Entry.bReflectedScriptCallable);
				EntryOk &= RequireBool(EntryObject, TEXT("executable"), Entry.bExecutable);
				if (Decision > static_cast<int32>(EAutoBindNameArbitrationDecision::Unsupported))
				{
					Diagnostics.Add(TEXT("manifest-invalid-decision"));
					EntryOk = false;
				}
				Entry.Decision = static_cast<EAutoBindNameArbitrationDecision>(Decision);
				if (EntryOk)
				{
					OutManifest.Entries.Add(MoveTemp(Entry));
				}
				bOk &= EntryOk;
			}
		}
		OutManifest.SortDeterministically();
		if (bOk && OutManifest.Validate(&Diagnostics, false))
		{
			if (OutDiagnostics != nullptr)
			{
				OutDiagnostics->Append(Diagnostics);
			}
			return true;
		}
		if (OutDiagnostics != nullptr)
		{
			OutDiagnostics->Append(Diagnostics);
		}
		return false;
	}

	FAutoBindNameManifest BuildNameManifest(
		const TArray<FAutoBindReflectedSurface>& ReflectedSurfaces,
		const TArray<FAutoBindGeneratedSurface>& GeneratedSurfaces)
	{
		FAutoBindNameManifest Manifest;
		TArray<FString> Diagnostics;
		Manifest.bValid = BuildNameArbitration(ReflectedSurfaces, GeneratedSurfaces, Manifest.Entries, &Diagnostics);
		Diagnostics.Sort();
		Manifest.Diagnostics = Diagnostics;
		Manifest.Reason = Diagnostics.Num() > 0 ? Diagnostics[0] : FString();
		for (const FAutoBindNameArbitrationEntry& Entry : Manifest.Entries)
		{
			switch (Entry.Decision)
			{
			case EAutoBindNameArbitrationDecision::GeneratedDirect: ++Manifest.Counts.GeneratedDirect; break;
			case EAutoBindNameArbitrationDecision::ReflectedFallback: ++Manifest.Counts.ReflectedFallback; break;
			case EAutoBindNameArbitrationDecision::OverloadCoexistence: ++Manifest.Counts.OverloadCoexistence; break;
			case EAutoBindNameArbitrationDecision::GeneratedNativeSuffix: ++Manifest.Counts.GeneratedNativeSuffix; break;
			case EAutoBindNameArbitrationDecision::Curated: ++Manifest.Counts.Curated; break;
			case EAutoBindNameArbitrationDecision::Unsupported: ++Manifest.Counts.Unsupported; break;
			default: ++Manifest.Counts.Unsupported; break;
			}
		}
		Manifest.SortDeterministically();
		if (!Manifest.bValid)
		{
			Manifest.Reason = Manifest.Reason.IsEmpty() ? TEXT("name-arbitration-input-invalid") : Manifest.Reason;
		}
		else if (!Manifest.Validate(&Diagnostics))
		{
			Manifest.bValid = false;
			Manifest.Reason = Diagnostics.Num() > 0 ? Diagnostics[0] : TEXT("invalid-name-manifest");
			Manifest.Diagnostics = Diagnostics;
		}
		return Manifest;
	}

	FAutoBindNameManifestComparison CompareNameManifests(
		const FAutoBindNameManifest& Previous,
		const FAutoBindNameManifest& Current,
		bool bConfirmChanges)
	{
		FAutoBindNameManifestComparison Result;
		Result.bValid = Current.bValid && Current.Validate(&Result.Diagnostics);
		if (!Result.bValid)
		{
			Result.Diagnostics.Add(TEXT("current-name-manifest-invalid"));
			return Result;
		}
		if (Previous.bHasBaseline && !Previous.Validate(&Result.Diagnostics, false))
		{
			Result.bValid = false;
			Result.Diagnostics.Add(TEXT("previous-name-manifest-invalid"));
			return Result;
		}

		Result.bFirstAdoption = !Previous.bHasBaseline;
		Result.bRequiresConfirmation = Result.bFirstAdoption || Previous.Profile != Current.Profile;
		if (Result.bFirstAdoption)
		{
			Result.Diagnostics.Add(TEXT("name-manifest-first-adoption"));
		}
		if (Previous.Profile != Current.Profile)
		{
			Result.Diagnostics.Add(TEXT("name-manifest-profile-changed"));
		}

		for (const FAutoBindNameArbitrationEntry& Entry : Current.Entries)
		{
			const FAutoBindNameArbitrationEntry* Old = Previous.Entries.FindByPredicate(
				[&Entry](const FAutoBindNameArbitrationEntry& Candidate)
				{
					return Candidate.BindingId == Entry.BindingId;
				});
			if (Old == nullptr)
			{
				if (!Result.bFirstAdoption)
				{
					Result.bRequiresConfirmation = true;
					Result.Diagnostics.Add(TEXT("name-manifest-symbol-added"));
				}
				continue;
			}
			if (Old->Fingerprint != Entry.Fingerprint || Old->Decision != Entry.Decision
				|| Old->FinalName != Entry.FinalName || Old->CanonicalSignature != Entry.CanonicalSignature)
			{
				Result.bRequiresConfirmation = true;
				Result.Diagnostics.Add(FString::Printf(TEXT("name-manifest-decision-changed:%s"), *Entry.BindingId));
			}
		}
		for (const FAutoBindNameArbitrationEntry& Entry : Previous.Entries)
		{
			if (!Current.Entries.ContainsByPredicate([&Entry](const FAutoBindNameArbitrationEntry& Candidate)
				{
					return Candidate.BindingId == Entry.BindingId;
				}))
			{
				Result.bRequiresConfirmation = true;
				Result.Diagnostics.Add(FString::Printf(TEXT("name-manifest-symbol-removed:%s"), *Entry.BindingId));
			}
		}
		Result.bPublishAllowed = !Result.bRequiresConfirmation || bConfirmChanges;
		return Result;
	}

	bool IsValidGeneratedCommentTag(const FString& Tag)
	{
		if (Tag.IsEmpty() || Tag.TrimStartAndEnd().IsEmpty())
		{
			return false;
		}
		if (Tag.Contains(TEXT("\n")) || Tag.Contains(TEXT("\r")) || Tag.Contains(TEXT("\\")))
		{
			return false;
		}
		return !Tag.Contains(TEXT("/*")) && !Tag.Contains(TEXT("*/")) && !Tag.Contains(TEXT("//"));
	}

	FString EmitGeneratedComment(const FString& Tag, const FString& SourceDocumentation)
	{
		if (!IsValidGeneratedCommentTag(Tag)
			|| SourceDocumentation.Contains(TEXT("\n"))
			|| SourceDocumentation.Contains(TEXT("\r")))
		{
			return FString();
		}

		FString Body = SourceDocumentation;
		Body.TrimStartAndEndInline();
		return FString::Printf(TEXT("// %s: %s"), *Tag, *Body);
	}

	FString EmitGameplayTagsSourceHeader(const FString& Tag)
	{
		return EmitGeneratedComment(Tag, TEXT("origin=cpp | module=GameplayTags"));
	}

	FString EmitGameplayTagsSourceFromTemplate(const FString& TemplateText, const FString& Tag)
	{
		static const FString Placeholder = TEXT("__ASAB_GENERATED_COMMENT_TAG__");
		if (!IsValidGeneratedCommentTag(Tag) || TemplateText.IsEmpty() || !TemplateText.Contains(Placeholder))
		{
			return FString();
		}

		FString Output = TemplateText;
		Output.ReplaceInline(*Placeholder, *Tag, ESearchCase::CaseSensitive);
		return Output.Contains(Placeholder) ? FString() : Output;
	}

	FString EmitAssetRegistrySourceFromTemplate(const FString& TemplateText, const FString& Tag)
	{
		static const FString Placeholder = TEXT("__ASAB_GENERATED_COMMENT_TAG__");
		if (!IsValidGeneratedCommentTag(Tag) || TemplateText.IsEmpty() || !TemplateText.Contains(Placeholder))
		{
			return FString();
		}

		FString Output = TemplateText;
		Output.ReplaceInline(*Placeholder, *Tag, ESearchCase::CaseSensitive);
		return Output.Contains(Placeholder) ? FString() : Output;
	}

	FString EmitEnhancedInputSourceFromTemplate(const FString& TemplateText, const FString& Tag)
	{
		static const FString Placeholder = TEXT("__ASAB_GENERATED_COMMENT_TAG__");
		if (!IsValidGeneratedCommentTag(Tag) || TemplateText.IsEmpty() || !TemplateText.Contains(Placeholder))
		{
			return FString();
		}
		FString Output = TemplateText;
		Output.ReplaceInline(*Placeholder, *Tag, ESearchCase::CaseSensitive);
		return Output.Contains(Placeholder) ? FString() : Output;
	}

	FAutoBindPolymorphicCandidateClassification ClassifyPolymorphicCandidate(
		const FAutoBindPolymorphicCandidateFacts& Facts)
	{
		FAutoBindPolymorphicCandidateClassification Result;
		Result.bNativePathPreserved = Facts.bNativePathPreserved;

		auto Reject = [&Result](const TCHAR* Reason)
		{
			Result.Disposition = ESymbolDisposition::Unsupported;
			Result.Reason = Reason;
			Result.bGenerateCarrier = false;
			Result.bGenerateDirect = false;
		};

		auto HasText = [](const FString& Value)
		{
			FString Trimmed = Value;
			Trimmed.TrimStartAndEndInline();
			return !Trimmed.IsEmpty();
		};

		// Keep this priority stable so incomplete evidence cannot be masked by a
		// later policy check or by the order in which a collector reports facts.
		if (!HasText(Facts.CandidateId)
			|| !HasText(Facts.TargetModule)
			|| !HasText(Facts.QualifiedName)
			|| Facts.Ownership != ESymbolOwnership::Shared
			|| !Facts.bPolymorphic
			|| Facts.CallSites.IsEmpty())
		{
			Reject(TEXT("invalid-candidate-facts"));
			return Result;
		}

		TSet<FString> SeenCallSites;
		for (const FAutoBindCandidateCallSiteFact& CallSite : Facts.CallSites)
		{
			FString Identity = CallSite.Identity;
			Identity.TrimStartAndEndInline();
			if (Identity.IsEmpty() || SeenCallSites.Contains(Identity))
			{
				Reject(TEXT("invalid-candidate-facts"));
				return Result;
			}
			SeenCallSites.Add(MoveTemp(Identity));
		}

		bool bUnknownThreadDomain = false;
		bool bIncompatibleThreadDomain = false;
		for (const FAutoBindCandidateCallSiteFact& CallSite : Facts.CallSites)
		{
			switch (CallSite.ThreadDomain)
			{
			case EAutoBindThreadDomain::Unknown:
				bUnknownThreadDomain = true;
				break;
			case EAutoBindThreadDomain::AudioThread:
			case EAutoBindThreadDomain::WorkerThread:
			case EAutoBindThreadDomain::AnyThread:
				bIncompatibleThreadDomain = true;
				break;
			case EAutoBindThreadDomain::GameThread:
				break;
			default:
				bUnknownThreadDomain = true;
				break;
			}
		}
		if (bUnknownThreadDomain)
		{
			Reject(TEXT("thread-domain-unknown"));
			return Result;
		}
		if (bIncompatibleThreadDomain)
		{
			Reject(TEXT("thread-incompatible"));
			return Result;
		}

		if (!Facts.bNativePathPreserved)
		{
			Reject(TEXT("native-path-not-preserved"));
			return Result;
		}
		if (!Facts.bPublic)
		{
			Reject(TEXT("candidate-not-public"));
			return Result;
		}
		if (!Facts.bExported)
		{
			Reject(TEXT("candidate-not-exported"));
			return Result;
		}
		if (!Facts.bCallable)
		{
			Reject(TEXT("candidate-not-callable"));
			return Result;
		}
		if (!Facts.bAbiSafe)
		{
			Reject(TEXT("candidate-abi-unsafe"));
			return Result;
		}

		Result.Disposition = ESymbolDisposition::AutoBind;
		Result.Reason = TEXT("candidate-eligible-game-thread");
		// These flags only describe the future emission lane. This pure function
		// never materializes either surface; polymorphic candidates require a carrier.
		Result.bGenerateCarrier = true;
		Result.bGenerateDirect = false;
		return Result;
	}

	FDataMemberClassification ClassifyDataMember(const FSymbolDescription& Symbol)
	{
		FDataMemberClassification Result;
		if (Symbol.Kind != ESymbolKind::DataMember)
		{
			Result.Reason = TEXT("symbol is not a data member");
			return Result;
		}
		if (!Symbol.bPublic)
		{
			Result.Reason = TEXT("data member is not public");
			return Result;
		}
		if (Symbol.bBitfield)
		{
			Result.Reason = TEXT("bitfield layout is unsupported");
			return Result;
		}
		if (Symbol.bStatic)
		{
			Result.Reason = TEXT("static data member is unsupported");
			return Result;
		}
		if (Symbol.bArray)
		{
			Result.Reason = TEXT("array data member is unsupported");
			return Result;
		}
		if (Symbol.bAlreadyReflected)
		{
			Result.Reason = TEXT("data member is already reflected");
			return Result;
		}
		if (Symbol.Ownership == ESymbolOwnership::Unknown)
		{
			Result.Reason = TEXT("ownership is unknown");
			return Result;
		}
		if (Symbol.Ownership != ESymbolOwnership::Value)
		{
			Result.Reason = TEXT("data member ownership requires a curated path");
			return Result;
		}

		Result.Disposition = ESymbolDisposition::AutoBind;
		Result.bRead = true;
		Result.bWrite = !Symbol.bConst;
		Result.Reason = Symbol.bConst ? TEXT("public const value data member is read-only") : TEXT("public value data member is readable and writable");
		return Result;
	}

	FReflectionInventory BuildGameplayTagsInventory()
	{
		FReflectionInventory Inventory;
		Inventory.TargetModule = TEXT("GameplayTags");
		Inventory.bComplete = true;

		const TCHAR* StructNames[] = {
			TEXT("FGameplayTag"),
			TEXT("FGameplayTagContainer"),
			TEXT("FGameplayTagQuery")
		};
		for (const TCHAR* StructName : StructNames)
		{
			if (UScriptStruct* Struct = FindGameplayTagsStruct(StructName))
			{
				AddReflectedType(Struct, Inventory);
			}
		}

		AddGameplayTagsCandidate(
			Inventory,
			TEXT("FGameplayTagContainer"),
			TEXT("IsValidIndex"),
			TEXT("bool(int32) const"),
			TEXT("Returns whether the container has a tag at the requested index."));
		AddGameplayTagsCandidate(
			Inventory,
			TEXT("FGameplayTagContainer"),
			TEXT("GetByIndex"),
			TEXT("FGameplayTag(int32) const"),
			TEXT("Returns the tag at the requested index or an empty tag."));

		Inventory.SortDeterministically();
		for (const TCHAR* StructName : StructNames)
		{
			if (!Inventory.Entries.ContainsByPredicate([StructName](const FInventoryEntry& Entry)
			{
				return Entry.Symbol.Kind == ESymbolKind::Type && Entry.Symbol.QualifiedName == StructName;
			}))
			{
				Inventory.bComplete = false;
			}
		}
		if (!Inventory.bComplete)
		{
			if (Inventory.Reason.IsEmpty())
			{
				Inventory.Reason = TEXT("one or more /Script/GameplayTags public reflected structs were unavailable");
			}
		}
		return Inventory;
	}

	TArray<FAutoBindPlanEntry> MakeGameplayTagsPlanEntries(const FString& GeneratedCommentTagReference)
	{
		TArray<FAutoBindPlanEntry> Result;
		if (!IsValidGeneratedCommentTag(GeneratedCommentTagReference))
		{
			return Result;
		}
		const FReflectionInventory Inventory = BuildGameplayTagsInventory();
		if (!Inventory.bComplete)
		{
			return Result;
		}
		// Existing reflected types are explicit prerequisites.  They are claims,
		// not executable operations, so the scheduler can satisfy method edges
		// without allowing a duplicate type registration.
		for (const FInventoryEntry& Entry : Inventory.Entries)
		{
			if (Entry.Classification == EInventoryClassification::Reflected
				&& Entry.Symbol.Kind == ESymbolKind::Type
				&& (Entry.Symbol.QualifiedName == TEXT("FGameplayTag")
					|| Entry.Symbol.QualifiedName == TEXT("FGameplayTagContainer")))
			{
				FBindingClaimEvidence Existing;
				Existing.bPresent = true;
				Existing.bHasFingerprint = true;
				Existing.Source = EAutoBindSource::Manual;
				Existing.Fingerprint = MakeFingerprint(Entry.Symbol);
				Result.Add(MakePlanEntry(
					Entry.Symbol,
					EAutoBindStage::TypeDeclaration,
					TArray<FString>(),
					GeneratedCommentTagReference,
					Existing));
			}
		}
		for (const FInventoryEntry& Entry : Inventory.Entries)
		{
			if (Entry.Classification == EInventoryClassification::GeneratedCandidate)
			{
				Result.Add(MakePlanEntry(
					Entry.Symbol,
					EAutoBindStage::Function,
					Entry.Requires,
					GeneratedCommentTagReference));
			}
		}
		Result.Sort([](const FAutoBindPlanEntry& Left, const FAutoBindPlanEntry& Right)
		{
			return Left.BindingId < Right.BindingId;
		});
		return Result;
	}

	namespace
	{
		constexpr TCHAR EnhancedInputModule[] = TEXT("EnhancedInput");
		constexpr TCHAR EnhancedInputOwner[] = TEXT("UEnhancedPlayerMappableKeyProfile");
		constexpr TCHAR EnhancedInputHeader[] = TEXT("Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/UserSettings/EnhancedInputUserSettings.h");
		constexpr TCHAR EnhancedInputHeaderSha256[] = TEXT("6e0fd6a449740a3b1599e35508aff6893c73bdc5c1b7bfec31da6edce1a52459");
		constexpr TCHAR EnhancedInputScriptName[] = TEXT("FindKeyMapping");

		FString EnhancedInputNativeCanonicalSignature()
		{
			FAutoBindCanonicalCallSignature Signature;
			Signature.ReturnType = TEXT("TRawPtr<FPlayerKeyMapping>");
			Signature.Shape = EAutoBindCallShape::Method;
			Signature.bConst = true;
			Signature.CanonicalSignatureProfile = CanonicalSignatureProfileVersion;
			Signature.HiddenCallTransformProfile = HiddenCallTransformProfileVersion;
			FAutoBindCanonicalParameter Parameter;
			Parameter.Type = TEXT("FMapPlayerKeyArgs");
			Parameter.Direction = TEXT("in");
			Signature.Parameters.Add(MoveTemp(Parameter));
			return Signature.StableKey();
		}

		FString EnhancedInputK2CanonicalSignature()
		{
			FAutoBindCanonicalCallSignature Signature;
			Signature.ReturnType = TEXT("void");
			Signature.Shape = EAutoBindCallShape::Method;
			Signature.bConst = true;
			Signature.CanonicalSignatureProfile = CanonicalSignatureProfileVersion;
			Signature.HiddenCallTransformProfile = HiddenCallTransformProfileVersion;
			FAutoBindCanonicalParameter OutParameter;
			OutParameter.Type = TEXT("FPlayerKeyMapping");
			OutParameter.Direction = TEXT("out");
			Signature.Parameters.Add(MoveTemp(OutParameter));
			FAutoBindCanonicalParameter InParameter;
			InParameter.Type = TEXT("FMapPlayerKeyArgs");
			InParameter.Direction = TEXT("in");
			Signature.Parameters.Add(MoveTemp(InParameter));
			return Signature.StableKey();
		}

		FSymbolDescription MakeEnhancedInputMethodSymbol(const TCHAR* CppName, const TCHAR* CppSignature, const FString& ScriptSignature, ESymbolOwnership Ownership)
		{
			FSymbolDescription Symbol;
			Symbol.TargetModule = EnhancedInputModule;
			Symbol.QualifiedName = FString::Printf(TEXT("%s::%s"), EnhancedInputOwner, CppName);
			Symbol.Signature = CppSignature;
			Symbol.DeclaringModule = EnhancedInputModule;
			Symbol.HeaderPath = EnhancedInputHeader;
			Symbol.ScriptModule = EnhancedInputModule;
			Symbol.ScriptQualifiedName = FString::Printf(TEXT("%s::%s"), EnhancedInputOwner, EnhancedInputScriptName);
			Symbol.ScriptSignature = ScriptSignature;
			Symbol.AdapterKind = TEXT("EnhancedInputMethod");
			Symbol.Kind = ESymbolKind::Method;
			Symbol.Ownership = Ownership;
			Symbol.bPublic = true;
			Symbol.bConst = true;
			Symbol.Disposition = ESymbolDisposition::AutoBind;
			return Symbol;
		}

		const TCHAR* EnhancedInputDecisionToken(EAutoBindNameArbitrationDecision Decision)
		{
			switch (Decision)
			{
			case EAutoBindNameArbitrationDecision::GeneratedDirect: return TEXT("generated-direct");
			case EAutoBindNameArbitrationDecision::ReflectedFallback: return TEXT("reflected-fallback");
			case EAutoBindNameArbitrationDecision::OverloadCoexistence: return TEXT("overload-coexistence");
			case EAutoBindNameArbitrationDecision::GeneratedNativeSuffix: return TEXT("generated-native-suffix");
			case EAutoBindNameArbitrationDecision::Curated: return TEXT("curated");
			default: return TEXT("unsupported");
			}
		}

		FString MakeEnhancedInputFingerprint(const FAutoBindNameArbitrationEntry& NameEntry, const FEnhancedInputAuditInput& Audit)
		{
			return FString::Printf(
				TEXT("ASAB.EnhancedInputFingerprint.v2|name-arbitration=%d:%s|decision=%d:%s|final-name=%d:%s|canonical-signature=%d:%s|reason=%d:%s|header-sha256=%d:%s|virtual=1|as-overrideable=0|no-as-override"),
				NameEntry.Fingerprint.Len(), *NameEntry.Fingerprint,
				static_cast<uint32>(NameEntry.Decision), EnhancedInputDecisionToken(NameEntry.Decision),
				NameEntry.FinalName.Len(), *NameEntry.FinalName,
				NameEntry.CanonicalSignature.Len(), *NameEntry.CanonicalSignature,
				NameEntry.Reason.Len(), *NameEntry.Reason,
				Audit.HeaderSha256.Len(), *Audit.HeaderSha256);
		}

		FString MakeEnhancedInputTypeFingerprint(const FString& TypeName, const FString& HeaderSha256)
		{
			return FString::Printf(TEXT("ASAB.EnhancedInputTypeFingerprint.v1|module=13:EnhancedInput|type=%d:%s|header-sha256=%d:%s|evidence=existing-reflected-type"), TypeName.Len(), *TypeName, HeaderSha256.Len(), *HeaderSha256);
		}

		FAutoBindPlanEntry MakeEnhancedInputTypeEvidence(const TCHAR* TypeName, const FString& HeaderSha256, const FString& Tag)
		{
			FSymbolDescription Symbol;
			Symbol.TargetModule = EnhancedInputModule;
			Symbol.QualifiedName = TypeName;
			Symbol.Signature = TEXT("type");
			Symbol.ScriptModule = EnhancedInputModule;
			Symbol.ScriptQualifiedName = TypeName;
			Symbol.ScriptSignature = TEXT("type");
			Symbol.Kind = ESymbolKind::Type;
			Symbol.Ownership = ESymbolOwnership::NotApplicable;
			FAutoBindPlanEntry Entry;
			Entry.BindingId = MakeBindingId(Symbol);
			Entry.RegistrationKey = MakeRegistrationKey(Symbol);
			Entry.Fingerprint = MakeEnhancedInputTypeFingerprint(TypeName, HeaderSha256);
			Entry.Module = FName(EnhancedInputModule);
			Entry.ScriptModule = EnhancedInputModule;
			Entry.ScriptQualifiedName = TypeName;
			Entry.ScriptSignature = TEXT("type");
			Entry.AdapterKind = TEXT("TypeEvidence");
			Entry.Kind = EAutoBindBindingKind::TypeDeclaration;
			Entry.Stage = EAutoBindStage::TypeDeclaration;
			Entry.Source = EAutoBindSource::Manual;
			Entry.Disposition = EAutoBindDisposition::Suppressed;
			Entry.bEnabled = true;
			Entry.bExecutable = false;
			Entry.SourceDocumentation = FString::Printf(TEXT("origin=cpp | target-module=EnhancedInput | declaring-module=EnhancedInput | symbol=%s | purpose=existing reflected type prerequisite | evidence=header-audited"), TypeName);
			Entry.GeneratedCommentTagReference = Tag;
			Entry.ClaimGroup = TypeName;
			return Entry;
		}

		void AppendEnhancedInputManifestEntry(const FAutoBindEnhancedInputManifestEntry& ManifestEntry, const FString& Tag, TArray<FAutoBindPlanEntry>& OutEntries)
		{
			FAutoBindPlanEntry Entry;
			Entry.BindingId = ManifestEntry.BindingId;
			Entry.RegistrationKey = ManifestEntry.RegistrationKey;
			Entry.Fingerprint = ManifestEntry.Fingerprint;
			Entry.Module = FName(EnhancedInputModule);
			Entry.ScriptModule = EnhancedInputModule;
			Entry.ScriptQualifiedName = FString::Printf(TEXT("%s::%s"), EnhancedInputOwner, EnhancedInputScriptName);
			Entry.ScriptSignature = ManifestEntry.CanonicalSignature;
			Entry.AdapterKind = TEXT("EnhancedInputMethod");
			Entry.Kind = EAutoBindBindingKind::Function;
			Entry.Stage = EAutoBindStage::Function;
			Entry.Source = ManifestEntry.Decision == EAutoBindNameArbitrationDecision::ReflectedFallback
				? EAutoBindSource::Reflected : EAutoBindSource::GeneratedDirect;
			Entry.Disposition = ManifestEntry.bExecutable ? EAutoBindDisposition::Executable : EAutoBindDisposition::Curated;
			Entry.bEnabled = true;
			Entry.bExecutable = ManifestEntry.bExecutable;
			Entry.SourceDocumentation = ManifestEntry.Provenance + TEXT(" | reason=") + ManifestEntry.Reason;
			Entry.GeneratedCommentTagReference = Tag;
			Entry.ClaimGroup = ManifestEntry.FinalName;
			Entry.FallbackFor = ManifestEntry.Decision == EAutoBindNameArbitrationDecision::ReflectedFallback ? TEXT("reflected-k2") : FString();
			OutEntries.Add(MoveTemp(Entry));
		}
	}

	FEnhancedInputAuditInput MakeEnhancedInputAuditInput()
	{
		FEnhancedInputAuditInput Audit;
		Audit.TargetModule = EnhancedInputModule;
		Audit.DeclaringModule = EnhancedInputModule;
		Audit.OwnerIdentity = EnhancedInputOwner;
		Audit.HeaderPath = EnhancedInputHeader;
		Audit.HeaderSha256 = EnhancedInputHeaderSha256;
		Audit.NativeName = TEXT("FindKeyMapping");
		Audit.NativeCppSignature = TEXT("FPlayerKeyMapping*(const FMapPlayerKeyArgs&) const");
		Audit.NativeReturnType = TEXT("FPlayerKeyMapping*");
		Audit.NativeParameterType = TEXT("const FMapPlayerKeyArgs&");
		Audit.ReflectedName = TEXT("K2_FindKeyMapping");
		Audit.ReflectedCppSignature = TEXT("void(FPlayerKeyMapping&,const FMapPlayerKeyArgs&) const");
		Audit.ReflectedDisplayName = TEXT("Find Key Mapping");
		Audit.bNativeVirtual = true;
		Audit.bNativeConst = true;
		Audit.bNativeExported = true;
		Audit.bReflectedBlueprintCallable = true;
		Audit.bReflectedConst = true;
		Audit.bHeaderDigestVerified = true;
		return Audit;
	}

	bool ValidateEnhancedInputAudit(const FEnhancedInputAuditInput& Audit, FString* OutReason)
	{
		auto Fail = [OutReason](const TCHAR* Reason)
		{
			if (OutReason != nullptr) *OutReason = Reason;
			return false;
		};
		const FEnhancedInputAuditInput Expected = MakeEnhancedInputAuditInput();
		if (Audit.TargetModule != Expected.TargetModule || Audit.DeclaringModule != Expected.DeclaringModule || Audit.OwnerIdentity != Expected.OwnerIdentity)
			return Fail(TEXT("enhanced-input-owner-mismatch"));
		if (Audit.HeaderPath != Expected.HeaderPath || Audit.HeaderSha256 != Expected.HeaderSha256 || !Audit.bHeaderDigestVerified)
			return Fail(TEXT("enhanced-input-header-digest-mismatch"));
		if (Audit.NativeName != Expected.NativeName || Audit.NativeCppSignature != Expected.NativeCppSignature || Audit.NativeReturnType != Expected.NativeReturnType || Audit.NativeParameterType != Expected.NativeParameterType)
			return Fail(TEXT("enhanced-input-native-signature-mismatch"));
		if (!Audit.bNativeVirtual || !Audit.bNativeConst || !Audit.bNativeExported)
			return Fail(TEXT("enhanced-input-native-api-facts-mismatch"));
		if (Audit.ReflectedName != Expected.ReflectedName || Audit.ReflectedCppSignature != Expected.ReflectedCppSignature || Audit.ReflectedDisplayName != Expected.ReflectedDisplayName || !Audit.bReflectedBlueprintCallable || !Audit.bReflectedConst)
			return Fail(TEXT("enhanced-input-reflected-signature-mismatch"));
		if (OutReason != nullptr) OutReason->Reset();
		return true;
	}

	void FAutoBindEnhancedInputManifest::SortDeterministically()
	{
		Entries.Sort([](const FAutoBindEnhancedInputManifestEntry& Left, const FAutoBindEnhancedInputManifestEntry& Right)
		{
			if (Left.BindingId != Right.BindingId) return Left.BindingId < Right.BindingId;
			return Left.RegistrationKey < Right.RegistrationKey;
		});
	}

	FAutoBindEnhancedInputManifest BuildEnhancedInputManifest(const FEnhancedInputAuditInput& Audit)
	{
		FAutoBindEnhancedInputManifest Manifest;
		Manifest.HeaderSha256 = Audit.HeaderSha256;
		FString AuditReason;
		Manifest.bAuditAccepted = ValidateEnhancedInputAudit(Audit, &AuditReason);

		const FString NativeCanonical = EnhancedInputNativeCanonicalSignature();
		const FString K2Canonical = EnhancedInputK2CanonicalSignature();
		FSymbolDescription NativeSymbol = MakeEnhancedInputMethodSymbol(*Audit.NativeName, *Audit.NativeCppSignature, NativeCanonical, ESymbolOwnership::Borrowed);
		FSymbolDescription K2Symbol = MakeEnhancedInputMethodSymbol(*Audit.ReflectedName, *Audit.ReflectedCppSignature, K2Canonical, ESymbolOwnership::Value);
		NativeSymbol.ScriptQualifiedName = FString::Printf(TEXT("%s::%s"), EnhancedInputOwner, EnhancedInputScriptName);
		K2Symbol.ScriptQualifiedName = NativeSymbol.ScriptQualifiedName;

		FAutoBindReflectedSurface Reflected;
		Reflected.OwnerIdentity = Audit.OwnerIdentity;
		Reflected.CppQualifiedName = FString::Printf(TEXT("%s::%s"), *Audit.OwnerIdentity, *Audit.ReflectedName);
		Reflected.NameInput.OriginalName = Audit.ReflectedName;
		Reflected.NameInput.FunctionIdentity = Reflected.CppQualifiedName;
		Reflected.NameInput.bBlueprintEvent = false;
		Reflected.Signature = FAutoBindCanonicalCallSignature{};
		Reflected.Signature.ReturnType = TEXT("void");
		Reflected.Signature.Shape = EAutoBindCallShape::Method;
		Reflected.Signature.bConst = true;
		Reflected.Signature.CanonicalSignatureProfile = CanonicalSignatureProfileVersion;
		Reflected.Signature.HiddenCallTransformProfile = HiddenCallTransformProfileVersion;
		FAutoBindCanonicalParameter OutParam;
		OutParam.Type = TEXT("FPlayerKeyMapping"); OutParam.Direction = TEXT("out"); Reflected.Signature.Parameters.Add(OutParam);
		FAutoBindCanonicalParameter InParam;
		InParam.Type = TEXT("FMapPlayerKeyArgs"); InParam.Direction = TEXT("in"); Reflected.Signature.Parameters.Add(InParam);
		Reflected.bFactsKnown = true; Reflected.bBlueprintCallable = true;

		TArray<FAutoBindReflectedSurface> ReflectedSurfaces; ReflectedSurfaces.Add(Reflected);
		TArray<FAutoBindGeneratedSurface> GeneratedSurfaces;
		for (const FSymbolDescription* Symbol : {&NativeSymbol, &K2Symbol})
		{
			FAutoBindGeneratedSurface Generated;
			Generated.BindingId = MakeBindingId(*Symbol);
			Generated.OwnerIdentity = Audit.OwnerIdentity;
			Generated.CppQualifiedName = Symbol->QualifiedName;
			Generated.OriginalName = Symbol == &NativeSymbol ? Audit.NativeName : Audit.ReflectedName;
			Generated.GeneratedName = EnhancedInputScriptName;
			Generated.bFinalNameKnown = true;
			Generated.NameTransformProfile = RuntimeScriptNameProfile;
			Generated.Signature = Symbol == &NativeSymbol
				? [&]() { FAutoBindCanonicalCallSignature S; S.ReturnType = TEXT("TRawPtr<FPlayerKeyMapping>"); S.Shape = EAutoBindCallShape::Method; S.bConst = true; S.CanonicalSignatureProfile = CanonicalSignatureProfileVersion; S.HiddenCallTransformProfile = HiddenCallTransformProfileVersion; FAutoBindCanonicalParameter P; P.Type = TEXT("FMapPlayerKeyArgs"); P.Direction = TEXT("in"); S.Parameters.Add(P); return S; }()
				: Reflected.Signature;
			GeneratedSurfaces.Add(MoveTemp(Generated));
		}
		FAutoBindNameManifest NameManifest = BuildNameManifest(ReflectedSurfaces, GeneratedSurfaces);
		Manifest.bValid = NameManifest.bValid;
		Manifest.Diagnostics = NameManifest.Diagnostics;
		for (const FAutoBindNameArbitrationEntry& NameEntry : NameManifest.Entries)
		{
			FAutoBindEnhancedInputManifestEntry Entry;
			Entry.BindingId = NameEntry.BindingId;
			const bool bIsNative = NameEntry.BindingId == MakeBindingId(NativeSymbol);
			Entry.RegistrationKey = bIsNative ? MakeRegistrationKey(NativeSymbol) : MakeRegistrationKey(K2Symbol);
			Entry.OwnerIdentity = NameEntry.OwnerIdentity;
			Entry.CppQualifiedName = NameEntry.CppQualifiedName;
			Entry.FinalName = NameEntry.FinalName;
			Entry.CanonicalSignature = NameEntry.CanonicalSignature;
			Entry.bVirtual = true;
			Entry.bAsOverrideable = false;
			Entry.bNativeDirectAudited = bIsNative && Manifest.bAuditAccepted;
			Entry.Decision = NameEntry.Decision;
			Entry.Reason = NameEntry.Reason;
			Entry.bExecutable = NameEntry.bExecutable && (!bIsNative || Entry.bNativeDirectAudited);
			if (bIsNative && !Manifest.bAuditAccepted)
			{
				Entry.Decision = EAutoBindNameArbitrationDecision::Curated;
				Entry.Reason = AuditReason;
				Entry.bExecutable = false;
			}
			Entry.Fingerprint = MakeEnhancedInputFingerprint(NameEntry, Audit);
			Entry.Provenance = FString::Printf(TEXT("origin=cpp | target-module=EnhancedInput | declaring-module=EnhancedInput | owner=%s | header=%s | header-sha256=%s | virtual=true | no-as-override=true | route=%s"), *Audit.OwnerIdentity, *Audit.HeaderPath, *Audit.HeaderSha256, Entry.bNativeDirectAudited ? TEXT("native-direct-audited") : TEXT("reflected-k2"));
			Manifest.Entries.Add(MoveTemp(Entry));
		}
		Manifest.SortDeterministically();
		return Manifest;
	}

	TArray<FAutoBindPlanEntry> MakeEnhancedInputPlanEntries(const FString& GeneratedCommentTagReference)
	{
		TArray<FAutoBindPlanEntry> Result;
		if (!IsValidGeneratedCommentTag(GeneratedCommentTagReference)) return Result;
		const FEnhancedInputAuditInput Audit = MakeEnhancedInputAuditInput();
		const FAutoBindEnhancedInputManifest Manifest = BuildEnhancedInputManifest(Audit);
		if (!Manifest.bValid) return Result;
		Result.Add(MakeEnhancedInputTypeEvidence(TEXT("UEnhancedPlayerMappableKeyProfile"), Audit.HeaderSha256, GeneratedCommentTagReference));
		Result.Add(MakeEnhancedInputTypeEvidence(TEXT("FPlayerKeyMapping"), Audit.HeaderSha256, GeneratedCommentTagReference));
		Result.Add(MakeEnhancedInputTypeEvidence(TEXT("FMapPlayerKeyArgs"), Audit.HeaderSha256, GeneratedCommentTagReference));
		for (const FAutoBindEnhancedInputManifestEntry& Entry : Manifest.Entries)
		{
			AppendEnhancedInputManifestEntry(Entry, GeneratedCommentTagReference, Result);
		}
		const FString NativeId = MakeBindingId(MakeEnhancedInputMethodSymbol(TEXT("FindKeyMapping"), TEXT("FPlayerKeyMapping*(const FMapPlayerKeyArgs&) const"), EnhancedInputNativeCanonicalSignature(), ESymbolOwnership::Borrowed));
		const FString K2Id = MakeBindingId(MakeEnhancedInputMethodSymbol(TEXT("K2_FindKeyMapping"), TEXT("void(FPlayerKeyMapping&,const FMapPlayerKeyArgs&) const"), EnhancedInputK2CanonicalSignature(), ESymbolOwnership::Value));
		for (FAutoBindPlanEntry& Entry : Result)
		{
			if (Entry.BindingId == NativeId || Entry.BindingId == K2Id)
			{
				Entry.Requires.Add(MakeEnhancedInputTypeEvidence(TEXT("UEnhancedPlayerMappableKeyProfile"), Audit.HeaderSha256, GeneratedCommentTagReference).BindingId);
				Entry.Requires.Add(MakeEnhancedInputTypeEvidence(TEXT("FPlayerKeyMapping"), Audit.HeaderSha256, GeneratedCommentTagReference).BindingId);
				Entry.Requires.Add(MakeEnhancedInputTypeEvidence(TEXT("FMapPlayerKeyArgs"), Audit.HeaderSha256, GeneratedCommentTagReference).BindingId);
			}
		}
		Result.Sort([](const FAutoBindPlanEntry& Left, const FAutoBindPlanEntry& Right) { return Left.Stage != Right.Stage ? static_cast<uint16>(Left.Stage) < static_cast<uint16>(Right.Stage) : Left.BindingId < Right.BindingId; });
		return Result;
	}

	FString MakeBindingId(const FSymbolDescription& Symbol)
	{
		return FString::Printf(TEXT("ASAB.Binding.%s"), *MakeIdentity(Symbol));
	}

	FGeneratorBindingIR MakeBindingIR(const FSymbolDescription& Symbol)
	{
		FGeneratorBindingIR IR;
		IR.Symbol = Symbol;
		IR.BindingId = MakeBindingId(Symbol);
		IR.RegistrationKey = MakeRegistrationKey(Symbol);
		IR.Fingerprint = MakeFingerprint(Symbol);
		return IR;
	}

	FString MakeRegistrationKey(const FSymbolDescription& Symbol)
	{
		FString ScriptIdentity;
		if (!MakeScriptIdentity(Symbol, ScriptIdentity))
		{
			return FString();
		}
		return MakeBoundedRegistrationKey(ScriptIdentity);
	}

	FString MakeFingerprint(const FSymbolDescription& Symbol)
	{
		return FString::Printf(
			TEXT("ASAB.Fingerprint.%s|script-module=%d:%s|script-name=%d:%s|script-signature=%d:%s|ownership=%u|public=%s|blueprint=%s|overrideable=%s|read=%s|write=%s|const=%s|bitfield=%s|static=%s|array=%s|reflected=%s|disposition=%u"),
			*MakeIdentity(Symbol),
			Symbol.ScriptModule.Len(), *Symbol.ScriptModule,
			Symbol.ScriptQualifiedName.Len(), *Symbol.ScriptQualifiedName,
			Symbol.ScriptSignature.Len(), *Symbol.ScriptSignature,
			static_cast<uint32>(Symbol.Ownership),
			*BoolToken(Symbol.bPublic),
			*BoolToken(Symbol.bBlueprintAccessible),
			*BoolToken(Symbol.bScriptOverrideable),
			*BoolToken(Symbol.bRead),
			*BoolToken(Symbol.bWrite),
			*BoolToken(Symbol.bConst),
			*BoolToken(Symbol.bBitfield),
			*BoolToken(Symbol.bStatic),
			*BoolToken(Symbol.bArray),
			*BoolToken(Symbol.bAlreadyReflected),
			static_cast<uint32>(Symbol.Disposition)
		);
	}

	FString ResolveAdapterKind(const FSymbolDescription& Symbol)
	{
		if (!Symbol.AdapterKind.IsEmpty())
		{
			return Symbol.AdapterKind;
		}
		if (Symbol.Kind == ESymbolKind::Type)
		{
			return TEXT("TypeEvidence");
		}
		// Module names, rather than individual API names, select a typed adapter.
		// This leaves unknown modules fail-closed instead of silently routing them
		// through an unrelated direct capability.
		if (Symbol.TargetModule == TEXT("GameplayTags"))
		{
			return TEXT("GameplayTagsMethod");
		}
		if (Symbol.TargetModule == TEXT("AssetRegistry"))
		{
			return TEXT("AssetRegistryMethod");
		}
		return FString();
	}

	FAutoBindPlanEntry MakePlanEntry(
		const FSymbolDescription& Symbol,
		EAutoBindStage Stage,
		const TArray<FString>& Requires,
		const FString& GeneratedCommentTagReference,
		const FBindingClaimEvidence& ExistingEvidence
	)
	{
		FAutoBindPlanEntry Entry;
		Entry.BindingId = MakeBindingId(Symbol);
		Entry.RegistrationKey = MakeRegistrationKey(Symbol);
		Entry.Fingerprint = MakeFingerprint(Symbol);
		Entry.Module = FName(*Symbol.ScriptModule);
		Entry.ScriptModule = Symbol.ScriptModule;
		Entry.ScriptQualifiedName = Symbol.ScriptQualifiedName;
		Entry.ScriptSignature = Symbol.ScriptSignature;
		Entry.AdapterKind = ResolveAdapterKind(Symbol);
		Entry.Kind = GetBindingKind(Symbol.Kind);
		Entry.Stage = Stage;
		Entry.Requires = Requires;
		Entry.Source = EAutoBindSource::GeneratedDirect;
		Entry.Disposition = Symbol.Disposition == ESymbolDisposition::AutoBind
			? EAutoBindDisposition::Executable
			: EAutoBindDisposition::Unsupported;
		Entry.bEnabled = Symbol.Disposition != ESymbolDisposition::Unsupported;
		Entry.bExecutable = Symbol.Disposition == ESymbolDisposition::AutoBind;
		Entry.SourceDocumentation = Symbol.SourceDocumentation;
		Entry.GeneratedCommentTagReference = GeneratedCommentTagReference;

		if (Symbol.bScriptOverrideable && Symbol.Kind == ESymbolKind::Method)
		{
			Entry.Source = EAutoBindSource::Reflected;
			Entry.Disposition = EAutoBindDisposition::Curated;
			Entry.bEnabled = true;
			Entry.bExecutable = false;
			Entry.ClaimGroup = Symbol.QualifiedName;
			Entry.FallbackFor = TEXT("curated-script-override");
			return Entry;
		}

		if (ExistingEvidence.bPresent)
		{
			Entry.ClaimGroup = ExistingEvidence.ClaimGroup.IsEmpty()
				? Entry.RegistrationKey
				: ExistingEvidence.ClaimGroup;
			Entry.FallbackFor = ExistingEvidence.FallbackFor;
			if (!ExistingEvidence.bHasFingerprint)
			{
				Entry.Source = EAutoBindSource::Existing;
				Entry.Disposition = EAutoBindDisposition::UnverifiableExisting;
				Entry.bExecutable = false;
			}
			else if (ExistingEvidence.Fingerprint == Entry.Fingerprint)
			{
				Entry.Source = ExistingEvidence.Source == EAutoBindSource::Manual
					? EAutoBindSource::Manual
					: EAutoBindSource::Existing;
				Entry.Disposition = EAutoBindDisposition::Suppressed;
				Entry.bExecutable = false;
			}
		}

		return Entry;
	}

	TArray<FAutoBindPlanEntry> MakePlanEntries(
		const FGenerationReport& Report,
		EAutoBindStage Stage,
		const FString& GeneratedCommentTagReference
	)
	{
		FGenerationReport SortedReport = Report;
		SortedReport.SortDeterministically();

		TArray<FAutoBindPlanEntry> Entries;
		Entries.Reserve(SortedReport.Symbols.Num());
		for (const FSymbolDescription& Symbol : SortedReport.Symbols)
		{
			Entries.Add(MakePlanEntry(Symbol, Stage, TArray<FString>(), GeneratedCommentTagReference));
		}
		Entries.Sort([](const FAutoBindPlanEntry& Left, const FAutoBindPlanEntry& Right)
		{
			if (Left.BindingId != Right.BindingId)
			{
				return Left.BindingId < Right.BindingId;
			}
			return Left.RegistrationKey < Right.RegistrationKey;
		});
		return Entries;
	}

	FGenerationReport FAutoBindGenerator::MakeEmptyReport()
	{
		FGenerationReport Report;
		Report.SortDeterministically();
		return Report;
	}

	namespace
	{
		constexpr int32 HeaderFrontendSchemaVersion = 1;

		void AddHeaderDiagnostic(TArray<FString>* Diagnostics, const FString& Message)
		{
			if (Diagnostics != nullptr)
			{
				Diagnostics->Add(Message);
			}
		}

		bool IsPortableRelativePath(const FString& Path)
		{
			if (Path.IsEmpty() || Path.StartsWith(TEXT("/")) || Path.StartsWith(TEXT("\\"))
				|| Path.Contains(TEXT(":")) || Path.Contains(TEXT("\\")))
			{
				return false;
			}
			TArray<FString> Parts;
			Path.ParseIntoArray(Parts, TEXT("/"), false);
			const FString ParentSegment = FString::Chr(TEXT('.')) + FString::Chr(TEXT('.'));
			for (const FString& Part : Parts)
			{
				if (Part.IsEmpty() || Part == TEXT(".") || Part == ParentSegment)
				{
					return false;
				}
			}
			return Parts.Num() > 0;
		}

		bool IsDigest(const FString& Value)
		{
			if (Value.Len() != 64)
			{
				return false;
			}
			for (const TCHAR Character : Value)
			{
				const bool bHex = (Character >= TEXT('0') && Character <= TEXT('9'))
					|| (Character >= TEXT('a') && Character <= TEXT('f'))
					|| (Character >= TEXT('A') && Character <= TEXT('F'));
				if (!bHex)
				{
					return false;
				}
			}
			return true;
		}

		bool IsPortableToken(const FString& Value)
		{
			return !Value.IsEmpty() && !Value.Contains(TEXT("\n")) && !Value.Contains(TEXT("\r"))
				&& !Value.Contains(TEXT("\\")) && !Value.Contains(TEXT(":"))
				&& !Value.StartsWith(TEXT("/"));
		}

		bool IsPortableCompileArgument(const FString& Value)
		{
			if (Value.IsEmpty() || Value.Contains(TEXT("\n")) || Value.Contains(TEXT("\r"))
				|| Value.Contains(TEXT("\\")) || Value.Contains(TEXT(":/")))
			{
				return false;
			}
			if (Value.StartsWith(TEXT("/")))
			{
				// clang-cl flags legitimately use ':' (for example /std:c++20).
				// A second slash would instead make this a raw POSIX path or a
				// joined path-bearing option, which the launcher must redact.
				return Value.Len() > 1 && Value.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1) == INDEX_NONE;
			}
			return !Value.StartsWith(TEXT("/mnt/")) && !Value.Contains(TEXT("=/"));
		}

		bool GetRequiredString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, FString& Out, TArray<FString>& Diagnostics)
		{
			if (!Object.IsValid() || !Object->TryGetStringField(Name, Out) || Out.IsEmpty())
			{
				Diagnostics.Add(FString::Printf(TEXT("missing or empty field: %s"), Name));
				return false;
			}
			return true;
		}

		bool GetRequiredBool(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, bool& Out, TArray<FString>& Diagnostics)
		{
			if (!Object.IsValid() || !Object->TryGetBoolField(Name, Out))
			{
				Diagnostics.Add(FString::Printf(TEXT("missing or non-boolean field: %s"), Name));
				return false;
			}
			return true;
		}

		bool GetRequiredStringArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, TArray<FString>& Out, TArray<FString>& Diagnostics)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Object.IsValid() || !Object->TryGetArrayField(Name, Values) || Values == nullptr)
			{
				Diagnostics.Add(FString::Printf(TEXT("missing or non-array field: %s"), Name));
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				if (!Value.IsValid() || Value->Type != EJson::String)
				{
					Diagnostics.Add(FString::Printf(TEXT("array contains non-string: %s"), Name));
					return false;
				}
				Out.Add(Value->AsString());
			}
			return true;
		}

		bool GetPresentString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, FString& Out, TArray<FString>& Diagnostics)
		{
			if (!Object.IsValid() || !Object->TryGetStringField(Name, Out))
			{
				Diagnostics.Add(FString::Printf(TEXT("missing or non-string field: %s"), Name));
				return false;
			}
			return true;
		}

		bool ParseHeaderKind(const FString& Value, ESymbolKind& Out)
		{
			if (Value == TEXT("type")) { Out = ESymbolKind::Type; return true; }
			if (Value == TEXT("function")) { Out = ESymbolKind::Function; return true; }
			if (Value == TEXT("method")) { Out = ESymbolKind::Method; return true; }
			if (Value == TEXT("data-member")) { Out = ESymbolKind::DataMember; return true; }
			return false;
		}

		bool ParseHeaderAccess(const FString& Value, EHeaderAccess& Out)
		{
			if (Value == TEXT("public")) { Out = EHeaderAccess::Public; return true; }
			if (Value == TEXT("protected")) { Out = EHeaderAccess::Protected; return true; }
			if (Value == TEXT("private")) { Out = EHeaderAccess::Private; return true; }
			if (Value == TEXT("none")) { Out = EHeaderAccess::None; return true; }
			return false;
		}

		bool ParseOwnership(const FString& Value, ESymbolOwnership& Out)
		{
			if (Value == TEXT("not-applicable")) { Out = ESymbolOwnership::NotApplicable; return true; }
			if (Value == TEXT("unknown")) { Out = ESymbolOwnership::Unknown; return true; }
			if (Value == TEXT("value")) { Out = ESymbolOwnership::Value; return true; }
			if (Value == TEXT("borrowed")) { Out = ESymbolOwnership::Borrowed; return true; }
			if (Value == TEXT("owned")) { Out = ESymbolOwnership::Owned; return true; }
			if (Value == TEXT("shared")) { Out = ESymbolOwnership::Shared; return true; }
			return false;
		}

		const TCHAR* OwnershipName(ESymbolOwnership Ownership)
		{
			switch (Ownership)
			{
			case ESymbolOwnership::NotApplicable: return TEXT("not-applicable");
			case ESymbolOwnership::Unknown: return TEXT("unknown");
			case ESymbolOwnership::Value: return TEXT("value");
			case ESymbolOwnership::Borrowed: return TEXT("borrowed");
			case ESymbolOwnership::Owned: return TEXT("owned");
			case ESymbolOwnership::Shared: return TEXT("shared");
			default: return TEXT("invalid");
			}
		}

		FString TypeSignature(const FHeaderTypeIR& Type)
		{
			FString Name = Type.CanonicalName;
			const bool bByValue = !Type.bPointer && !Type.bReference;
			while (bByValue && (Name.StartsWith(TEXT("const "), ESearchCase::CaseSensitive)
				|| Name.StartsWith(TEXT("volatile "), ESearchCase::CaseSensitive)))
				Name = Name.RightChop(Name.StartsWith(TEXT("const "), ESearchCase::CaseSensitive) ? 6 : 9);
			return FString::Printf(TEXT("%s{c=%d,r=%d,p=%d,o=%s}"), *Name,
				!bByValue && Type.bConst ? 1 : 0, Type.bReference ? 1 : 0, Type.bPointer ? 1 : 0, OwnershipName(Type.Ownership));
		}

		FString ParameterSignature(const FHeaderSymbolIR& Symbol)
		{
			FString Result = TypeSignature(Symbol.ReturnType) + TEXT("(");
			for (int32 Index = 0; Index < Symbol.Parameters.Num(); ++Index)
			{
				if (Index != 0) { Result += TEXT(","); }
				Result += TypeSignature(Symbol.Parameters[Index].Type);
			}
			Result += TEXT(")");
			if (Symbol.bConstMethod) { Result += TEXT(" const"); }
			if (!Symbol.TemplateIdentity.IsEmpty()) { Result += TEXT(" template[") + Symbol.TemplateIdentity + TEXT("]"); }
			return Result;
		}

		bool GetNonNegativeInteger(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name, int32& Out, TArray<FString>& Diagnostics)
		{
			double Number = 0.0;
			if (!Object.IsValid() || !Object->TryGetNumberField(Name, Number)
				|| !FMath::IsFinite(Number) || Number < 0.0 || FMath::FloorToDouble(Number) != Number || Number > static_cast<double>(MAX_int32))
			{
				Diagnostics.Add(FString::Printf(TEXT("%s must be a finite non-negative integer"), Name));
				return false;
			}
			Out = static_cast<int32>(Number);
			return true;
		}

		bool ParseHeaderType(const TSharedPtr<FJsonObject>& Object, FHeaderTypeIR& Out, TArray<FString>& Diagnostics, const FString& Prefix)
		{
			bool bOk = GetRequiredString(Object, TEXT("canonicalName"), Out.CanonicalName, Diagnostics);
			FString Ownership;
			bOk &= GetRequiredString(Object, TEXT("ownership"), Ownership, Diagnostics);
			bOk &= GetRequiredBool(Object, TEXT("const"), Out.bConst, Diagnostics);
			bOk &= GetRequiredBool(Object, TEXT("reference"), Out.bReference, Diagnostics);
			bOk &= GetRequiredBool(Object, TEXT("pointer"), Out.bPointer, Diagnostics);
			if (bOk && !ParseOwnership(Ownership, Out.Ownership))
			{
				Diagnostics.Add(Prefix + TEXT(" has invalid ownership"));
				bOk = false;
			}
			return bOk;
		}

		bool IsPortableIdentity(const FString& Value)
		{
			for (const TCHAR Character : Value)
			{
				if (Character < 0x20) { return false; }
			}
			return !Value.IsEmpty() && !Value.Contains(TEXT("\\")) && !Value.Contains(TEXT("\n"))
				&& !Value.Contains(TEXT("\r")) && !Value.StartsWith(TEXT("/"))
				&& !(Value.Len() > 2 && ((Value[0] >= TEXT('A') && Value[0] <= TEXT('Z')) || (Value[0] >= TEXT('a') && Value[0] <= TEXT('z')))
					&& Value[1] == TEXT(':') && (Value[2] == TEXT('/') || Value[2] == TEXT('\\')));
		}
	}

	bool FHeaderSymbolIR::IsValid(TArray<FString>* OutDiagnostics) const
	{
		bool bValid = true;
		if (TargetModule.IsEmpty() || DeclaringModule.IsEmpty() || CanonicalName.IsEmpty())
		{
			AddHeaderDiagnostic(OutDiagnostics, TEXT("symbol requires targetModule, declaringModule and canonicalName"));
			bValid = false;
		}
		if (!IsPortableRelativePath(HeaderPath))
		{
			AddHeaderDiagnostic(OutDiagnostics, TEXT("symbol headerPath is not portable relative"));
			bValid = false;
		}
		if (Line <= 0 || Column <= 0 || OverloadKey.IsEmpty())
		{
			AddHeaderDiagnostic(OutDiagnostics, TEXT("symbol location or overloadKey is incomplete"));
			bValid = false;
		}
		if (Access == EHeaderAccess::Invalid)
		{
			AddHeaderDiagnostic(OutDiagnostics, TEXT("symbol access is invalid"));
			bValid = false;
		}
		if (ParameterSignature.IsEmpty())
		{
			AddHeaderDiagnostic(OutDiagnostics, TEXT("symbol parameter signature is unavailable"));
			bValid = false;
		}
		return bValid;
	}

	FString FHeaderSymbolIR::StableKey() const
	{
		auto Frame = [](const FString& Value)
		{
			return FString::Printf(TEXT("%d#%s"), Value.Len(), *Value);
		};
		return Frame(TargetModule) + Frame(DeclaringModule) + Frame(CanonicalName) + Frame(OverloadKey);
	}

	bool FHeaderInheritanceEdgeIR::IsValid(TArray<FString>* OutDiagnostics) const
	{
		bool bValid = true;
		auto Require = [&bValid, OutDiagnostics](bool Condition, const TCHAR* Message)
		{
			if (!Condition)
			{
				AddHeaderDiagnostic(OutDiagnostics, Message);
				bValid = false;
			}
		};
		Require(IsPortableToken(TargetModule) && IsPortableToken(DeclaringModule), TEXT("inheritance edge module provenance is invalid"));
		Require(IsPortableToken(DerivedOwnerModule) && DerivedOwnerModule == DeclaringModule, TEXT("inheritance edge derived owner must equal declaringModule"));
		Require(!bBaseOwnerKnown || (IsPortableToken(BaseOwnerModule) && !BaseOwnerModule.IsEmpty()), TEXT("inheritance edge base owner knownness is inconsistent"));
		Require(bBaseOwnerKnown || BaseOwnerModule.IsEmpty(), TEXT("unknown inheritance edge base owner must remain empty"));
		Require(IsPortableIdentity(DerivedCanonicalName) && IsPortableIdentity(BaseCanonicalName), TEXT("inheritance edge canonical identity is invalid"));
		Require(DerivedUsr.IsEmpty() || IsPortableIdentity(DerivedUsr), TEXT("inheritance edge derived USR is not portable"));
		Require(BaseUsr.IsEmpty() || IsPortableIdentity(BaseUsr), TEXT("inheritance edge base USR is not portable"));
		Require(IsPortableRelativePath(HeaderPath), TEXT("inheritance edge headerPath is not portable relative"));
		Require(Line > 0 && Column > 0, TEXT("inheritance edge location is incomplete"));
		Require(Access != EHeaderAccess::Invalid, TEXT("inheritance edge access is invalid"));
		Require(!bResolved || !bTemplateDependent, TEXT("resolved inheritance edge cannot be template-dependent"));
		Require(!bResolved || bResolvedKnown, TEXT("resolved inheritance edge requires resolvedKnown"));
		Require(!bVirtual || bVirtualKnown, TEXT("virtual=true requires known virtual state"));
		Require(!bTemplateDependent || bTemplateDependentKnown, TEXT("templateDependent=true requires known template state"));
		return bValid;
	}

	FString FHeaderInheritanceEdgeIR::StableKey() const
	{
		auto Frame = [](const FString& Value)
		{
			return FString::Printf(TEXT("%d#%s"), Value.Len(), *Value);
		};
		// Canonical identities are the stable grouping key. USRs and base-owner
		// facts are optional enrichment and must not split one declaration.
		return Frame(TargetModule) + Frame(DeclaringModule) + Frame(DerivedOwnerModule)
			+ Frame(DerivedCanonicalName) + Frame(BaseCanonicalName);
	}

	bool FHeaderInheritanceEdgeIR::IsCompatibleWith(const FHeaderInheritanceEdgeIR& Other) const
	{
		return TargetModule == Other.TargetModule && DeclaringModule == Other.DeclaringModule
			&& DerivedOwnerModule == Other.DerivedOwnerModule
			&& (!bBaseOwnerKnown || !Other.bBaseOwnerKnown || BaseOwnerModule == Other.BaseOwnerModule)
			&& DerivedCanonicalName == Other.DerivedCanonicalName && BaseCanonicalName == Other.BaseCanonicalName
			&& (DerivedUsr.IsEmpty() || Other.DerivedUsr.IsEmpty() || DerivedUsr == Other.DerivedUsr)
			&& (BaseUsr.IsEmpty() || Other.BaseUsr.IsEmpty() || BaseUsr == Other.BaseUsr)
			&& HeaderPath == Other.HeaderPath && Access == Other.Access
			&& bVirtual == Other.bVirtual && bVirtualKnown == Other.bVirtualKnown
			&& bTemplateDependent == Other.bTemplateDependent && bTemplateDependentKnown == Other.bTemplateDependentKnown
			&& (!bResolvedKnown || !Other.bResolvedKnown || bResolved == Other.bResolved);
	}

	bool FHeaderTypeFacetIR::IsValid(TArray<FString>* OutDiagnostics) const
	{
		bool bValid = true;
		auto Require = [&bValid, OutDiagnostics](bool Condition, const TCHAR* Message)
		{
			if (!Condition) { AddHeaderDiagnostic(OutDiagnostics, Message); bValid = false; }
		};
		Require(IsPortableToken(TargetModule) && IsPortableToken(DeclaringModule) && IsPortableToken(OwnerModule), TEXT("type facet module provenance is invalid"));
		Require(OwnerModule == DeclaringModule, TEXT("type facet owner must equal declaringModule"));
		Require(IsPortableIdentity(CanonicalName), TEXT("type facet canonical identity is invalid"));
		Require(Usr.IsEmpty() || IsPortableIdentity(Usr), TEXT("type facet USR is not portable"));
		Require(IsPortableRelativePath(HeaderPath), TEXT("type facet headerPath is not portable relative"));
		Require(!bDefinition || bDefinitionKnown, TEXT("type facet definition=true requires known definition state"));
		Require(bDefinition || (!bVirtualScanComplete && !bVirtualScanCompleteKnown
			&& !bDirectVirtualMethods && !bDirectVirtualMethodsKnown
			&& !bSlicingRisk && !bSlicingRiskKnown),
			TEXT("type facet non-definition cannot carry scan facts"));
		Require(!bDefinition || !bVirtualScanComplete || bVirtualScanCompleteKnown, TEXT("type facet scan complete=true requires known scan state"));
		Require(!bDefinition || !bDirectVirtualMethods || bDirectVirtualMethodsKnown, TEXT("type facet direct virtual=true requires known scan state"));
		Require(!bDefinition || !bSlicingRisk || bSlicingRiskKnown, TEXT("type facet slicingRisk=true requires known slicing state"));
		Require(!bDefinition || !bVirtualScanCompleteKnown || bDirectVirtualMethodsKnown, TEXT("type facet complete scan must report direct virtual knownness"));
		return bValid;
	}

	FString FHeaderTypeFacetIR::StableKey() const
	{
		auto Frame = [](const FString& Value) { return FString::Printf(TEXT("%d#%s"), Value.Len(), *Value); };
		return Frame(TargetModule) + Frame(DeclaringModule) + Frame(OwnerModule) + Frame(CanonicalName);
	}

	bool FHeaderTypeFacetIR::IsCompatibleWith(const FHeaderTypeFacetIR& Other) const
	{
		const bool bDefinitionEnrichment = bDefinitionKnown && Other.bDefinitionKnown
			&& bDefinition != Other.bDefinition && (bDefinition || Other.bDefinition);
		const bool bThisForward = bDefinitionKnown && !bDefinition;
		const bool bOtherForward = Other.bDefinitionKnown && !Other.bDefinition;
		return TargetModule == Other.TargetModule && DeclaringModule == Other.DeclaringModule && OwnerModule == Other.OwnerModule
			&& CanonicalName == Other.CanonicalName && (Usr.IsEmpty() || Other.Usr.IsEmpty() || Usr == Other.Usr)
			&& HeaderPath == Other.HeaderPath
			&& (!bDefinitionKnown || !Other.bDefinitionKnown || bDefinition == Other.bDefinition || bDefinitionEnrichment)
			&& (bThisForward || bOtherForward || !bVirtualScanCompleteKnown || !Other.bVirtualScanCompleteKnown || bVirtualScanComplete == Other.bVirtualScanComplete)
			&& (bThisForward || bOtherForward || !bDirectVirtualMethodsKnown || !Other.bDirectVirtualMethodsKnown || bDirectVirtualMethods == Other.bDirectVirtualMethods)
			&& (bThisForward || bOtherForward || !bSlicingRiskKnown || !Other.bSlicingRiskKnown || bSlicingRisk == Other.bSlicingRisk);
	}

	void FHeaderFrontendResult::SortDeterministically()
	{
		Symbols.Sort([](const FHeaderSymbolIR& Left, const FHeaderSymbolIR& Right)
		{
			return Left.StableKey() < Right.StableKey();
		});
		InheritanceEdges.Sort([](const FHeaderInheritanceEdgeIR& Left, const FHeaderInheritanceEdgeIR& Right)
		{
			if (Left.StableKey() != Right.StableKey())
			{
				return Left.StableKey() < Right.StableKey();
			}
			if (Left.HeaderPath != Right.HeaderPath) { return Left.HeaderPath < Right.HeaderPath; }
			if (Left.Line != Right.Line) { return Left.Line < Right.Line; }
			return Left.Column < Right.Column;
		});
		TypeFacets.Sort([](const FHeaderTypeFacetIR& Left, const FHeaderTypeFacetIR& Right)
		{
			return Left.StableKey() < Right.StableKey();
		});
	}

	bool ValidateHeaderFrontendContract(const FHeaderFrontendContract& Contract, TArray<FString>* OutDiagnostics)
	{
		bool bValid = true;
		auto Require = [&bValid, OutDiagnostics](bool Condition, const TCHAR* Message)
		{
			if (!Condition)
			{
				AddHeaderDiagnostic(OutDiagnostics, Message);
				bValid = false;
			}
		};
		Require(Contract.SchemaVersion == HeaderFrontendSchemaVersion, TEXT("unsupported Header IR schemaVersion"));
		Require(Contract.FrontendVersion == TEXT("header-libclang-v1"), TEXT("unsupported frontend version"));
		Require(IsPortableToken(Contract.ToolVersion), TEXT("toolVersion is missing or non-portable"));
		Require(IsDigest(Contract.ToolSha256), TEXT("toolSha256 must be a SHA-256 digest"));
		Require(Contract.DigestVerification == TEXT("launcher-verified-v1"), TEXT("digest verification was not completed by the trusted launcher"));
		Require(IsPortableToken(Contract.TargetModule), TEXT("targetModule is missing or non-portable"));
		Require(IsPortableToken(Contract.DeclaringModule), TEXT("declaringModule is missing or non-portable"));
		Require(IsPortableToken(Contract.EngineProfile), TEXT("engineProfile is missing or non-portable"));
		Require(IsPortableToken(Contract.Target), TEXT("target is missing or non-portable"));
		Require(IsPortableToken(Contract.Platform), TEXT("platform is missing or non-portable"));
		Require(IsPortableToken(Contract.Configuration), TEXT("config is missing or non-portable"));
		Require(IsPortableToken(Contract.EngineProvenance), TEXT("engineProvenance is missing or non-portable"));
		Require(IsPortableToken(Contract.UbtProvenance), TEXT("ubtProvenance is missing or non-portable"));
		Require(IsDigest(Contract.InputDigest), TEXT("inputDigest must be a SHA-256 digest"));
		Require(IsPortableToken(Contract.CompileCommand), TEXT("compileCommand must identify exactly one command"));
		Require(IsDigest(Contract.CompileCommandDigest), TEXT("compileCommandDigest must be a SHA-256 digest"));
		Require(Contract.CompileCommandMatchCount == 1, TEXT("compile command match count must be exactly one"));
		Require(Contract.CompileArgumentCount == Contract.CompileArguments.Num(), TEXT("compile argument count does not match complete arguments"));
		Require(Contract.IncludePathCount == Contract.IncludePaths.Num(), TEXT("include path count does not match semantic evidence"));
		Require(Contract.DefineCount == Contract.Defines.Num(), TEXT("define count does not match semantic evidence"));
		Require(Contract.CompileArguments.Num() > 0, TEXT("complete compileArguments are required"));
		Require(Contract.CompileArgumentSemantics.Num() > 0, TEXT("compile argument semantics are required"));
		Require(IsPortableRelativePath(Contract.HeaderPath), TEXT("headerPath must be portable relative"));
		for (const FString& Argument : Contract.CompileArguments)
		{
			Require(IsPortableCompileArgument(Argument), TEXT("compileArguments contain an absolute or malformed path"));
		}
		for (const FString& IncludePath : Contract.IncludePaths)
		{
			Require(IsPortableRelativePath(IncludePath), TEXT("includePaths must be portable relative"));
		}
		for (const FString& Define : Contract.Defines)
		{
			Require(IsPortableToken(Define), TEXT("defines contain an absolute or malformed value"));
		}
		return bValid;
	}

	bool ConvertHeaderSymbolToDescription(const FHeaderSymbolIR& HeaderSymbol, FSymbolDescription& OutDescription, TArray<FString>* OutDiagnostics)
	{
		if (!HeaderSymbol.IsValid(OutDiagnostics))
		{
			return false;
		}
		OutDescription = FSymbolDescription{};
		OutDescription.TargetModule = HeaderSymbol.TargetModule;
		OutDescription.DeclaringModule = HeaderSymbol.DeclaringModule;
		OutDescription.QualifiedName = HeaderSymbol.CanonicalName;
		OutDescription.Signature = HeaderSymbol.OverloadKey;
		OutDescription.HeaderPath = HeaderSymbol.HeaderPath;
		OutDescription.SourceLine = HeaderSymbol.Line;
		OutDescription.SourceColumn = HeaderSymbol.Column;
		OutDescription.bExported = HeaderSymbol.bExported;
		OutDescription.bInline = HeaderSymbol.bInline;
		OutDescription.bVirtual = HeaderSymbol.bVirtual;
		OutDescription.bFinal = HeaderSymbol.bFinal;
		OutDescription.bTemplateDependent = HeaderSymbol.bTemplateDependent;
		OutDescription.ScriptModule = HeaderSymbol.TargetModule;
		OutDescription.ScriptQualifiedName = HeaderSymbol.CanonicalName;
		OutDescription.ScriptSignature = HeaderSymbol.OverloadKey;
		OutDescription.Kind = HeaderSymbol.Kind;
		OutDescription.Ownership = HeaderSymbol.ReturnType.Ownership;
		OutDescription.bPublic = HeaderSymbol.Access == EHeaderAccess::Public;
		OutDescription.bStatic = HeaderSymbol.bStatic;
		OutDescription.bConst = HeaderSymbol.bConstMethod;
		OutDescription.SourceDocumentation = HeaderSymbol.Documentation;
		OutDescription.Disposition = ESymbolDisposition::Unsupported;
		bool bHasUnknownParameterOwnership = false;
		for (const FHeaderParameterIR& Parameter : HeaderSymbol.Parameters)
		{
			bHasUnknownParameterOwnership |= Parameter.Type.Ownership == ESymbolOwnership::Unknown;
		}
		if (!HeaderSymbol.bExported && !HeaderSymbol.bInline)
		{
			OutDescription.Reason = TEXT("symbol is not exported from its declaring module");
		}
		else if (HeaderSymbol.bTemplateDependent)
		{
			OutDescription.Reason = TEXT("template-dependent symbol requires curated instantiation");
		}
		else if (HeaderSymbol.ReturnType.Ownership == ESymbolOwnership::Unknown || bHasUnknownParameterOwnership)
		{
			OutDescription.Reason = bHasUnknownParameterOwnership
				? TEXT("parameter with unknown ownership requires curated marshaling")
				: TEXT("unknown ownership requires curated marshaling");
		}
		else if (!HeaderSymbol.bFinalDetectionAvailable)
		{
			OutDescription.Disposition = ESymbolDisposition::Curated;
			OutDescription.Reason = TEXT("final detection is unavailable; conservative curated projection required");
			return true;
		}
		else if (HeaderSymbol.bFinal || HeaderSymbol.Access == EHeaderAccess::Private)
		{
			OutDescription.Reason = HeaderSymbol.bFinal
				? TEXT("final symbol cannot use a direct override path")
				: TEXT("private symbol requires a curated access path");
		}
		else if (HeaderSymbol.bVirtual)
		{
			OutDescription.bScriptOverrideable = true;
			OutDescription.Disposition = ESymbolDisposition::Curated;
			OutDescription.Reason = TEXT("virtual symbol is overrideable and cannot use a direct thunk");
			return true;
		}
		else if (HeaderSymbol.Access == EHeaderAccess::Protected)
		{
			OutDescription.Reason = TEXT("protected symbol requires a curated bridge path");
		}
		else if (HeaderSymbol.Kind == ESymbolKind::DataMember && !OutDescription.bPublic)
		{
			OutDescription.Reason = TEXT("non-public header member is unsupported");
		}
		else if (HeaderSymbol.Kind != ESymbolKind::Type && HeaderSymbol.Access != EHeaderAccess::Public)
		{
			OutDescription.Reason = TEXT("non-public symbol is unsupported");
		}
		else
		{
			OutDescription.Disposition = ESymbolDisposition::AutoBind;
			OutDescription.Reason = TEXT("validated libclang Header IR symbol");
		}
		return true;
	}

	bool ImportHeaderFrontendJson(const FString& JsonText, FHeaderFrontendResult& OutResult)
	{
		OutResult = FHeaderFrontendResult{};
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutResult.Diagnostics.Add(TEXT("Header IR JSON is malformed"));
			return false;
		}
		const TSharedPtr<FJsonObject>* ContractObject = nullptr;
		if (!Root->TryGetObjectField(TEXT("contract"), ContractObject) || ContractObject == nullptr || !ContractObject->IsValid())
		{
			OutResult.Diagnostics.Add(TEXT("Header IR contract object is missing"));
			return false;
		}
		const TSharedPtr<FJsonObject>& Contract = *ContractObject;
		int32 SchemaVersion = 0;
		if (!GetNonNegativeInteger(Contract, TEXT("schemaVersion"), SchemaVersion, OutResult.Diagnostics))
		{
			OutResult.Diagnostics.Add(TEXT("contract schemaVersion is invalid"));
		}
		OutResult.Contract.SchemaVersion = SchemaVersion;
		GetRequiredString(Contract, TEXT("frontendVersion"), OutResult.Contract.FrontendVersion, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("toolVersion"), OutResult.Contract.ToolVersion, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("toolSha256"), OutResult.Contract.ToolSha256, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("digestVerification"), OutResult.Contract.DigestVerification, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("targetModule"), OutResult.Contract.TargetModule, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("declaringModule"), OutResult.Contract.DeclaringModule, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("engineProfile"), OutResult.Contract.EngineProfile, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("target"), OutResult.Contract.Target, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("platform"), OutResult.Contract.Platform, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("config"), OutResult.Contract.Configuration, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("engineProvenance"), OutResult.Contract.EngineProvenance, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("ubtProvenance"), OutResult.Contract.UbtProvenance, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("inputDigest"), OutResult.Contract.InputDigest, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("compileCommand"), OutResult.Contract.CompileCommand, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("compileCommandDigest"), OutResult.Contract.CompileCommandDigest, OutResult.Diagnostics);
		GetNonNegativeInteger(Contract, TEXT("compileCommandMatchCount"), OutResult.Contract.CompileCommandMatchCount, OutResult.Diagnostics);
		GetNonNegativeInteger(Contract, TEXT("compileArgumentCount"), OutResult.Contract.CompileArgumentCount, OutResult.Diagnostics);
		GetNonNegativeInteger(Contract, TEXT("includePathCount"), OutResult.Contract.IncludePathCount, OutResult.Diagnostics);
		GetNonNegativeInteger(Contract, TEXT("defineCount"), OutResult.Contract.DefineCount, OutResult.Diagnostics);
		GetRequiredString(Contract, TEXT("headerPath"), OutResult.Contract.HeaderPath, OutResult.Diagnostics);
		GetRequiredStringArray(Contract, TEXT("compileArguments"), OutResult.Contract.CompileArguments, OutResult.Diagnostics);
		GetRequiredStringArray(Contract, TEXT("compileArgumentSemantics"), OutResult.Contract.CompileArgumentSemantics, OutResult.Diagnostics);
		GetRequiredStringArray(Contract, TEXT("includePaths"), OutResult.Contract.IncludePaths, OutResult.Diagnostics);
		GetRequiredStringArray(Contract, TEXT("defines"), OutResult.Contract.Defines, OutResult.Diagnostics);
		const TArray<TSharedPtr<FJsonValue>>* Symbols = nullptr;
		if (!Root->TryGetArrayField(TEXT("symbols"), Symbols) || Symbols == nullptr)
		{
			OutResult.Diagnostics.Add(TEXT("symbols array is missing"));
		}
		else
		{
			for (const TSharedPtr<FJsonValue>& Value : *Symbols)
			{
				const TSharedPtr<FJsonObject> Object = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
				if (!Object.IsValid())
				{
					OutResult.Diagnostics.Add(TEXT("symbols contains a non-object"));
					continue;
				}
				FHeaderSymbolIR Symbol;
				FString Kind;
				FString Access;
				FString FinalDetection;
				bool bOk = GetRequiredString(Object, TEXT("targetModule"), Symbol.TargetModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("declaringModule"), Symbol.DeclaringModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("canonicalName"), Symbol.CanonicalName, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("kind"), Kind, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("headerPath"), Symbol.HeaderPath, OutResult.Diagnostics);
				if (bOk && Symbol.HeaderPath != OutResult.Contract.HeaderPath)
				{
					OutResult.Diagnostics.Add(TEXT("symbol headerPath does not match contract headerPath"));
					bOk = false;
				}
				bOk &= GetRequiredString(Object, TEXT("parameterSignature"), Symbol.ParameterSignature, OutResult.Diagnostics);
				if (Object->HasField(TEXT("templateIdentity")))
				{
					bOk &= GetPresentString(Object, TEXT("templateIdentity"), Symbol.TemplateIdentity, OutResult.Diagnostics);
				}
				bOk &= GetRequiredString(Object, TEXT("overloadKey"), Symbol.OverloadKey, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("access"), Access, OutResult.Diagnostics);
				bOk &= GetNonNegativeInteger(Object, TEXT("line"), Symbol.Line, OutResult.Diagnostics);
				bOk &= GetNonNegativeInteger(Object, TEXT("column"), Symbol.Column, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("exported"), Symbol.bExported, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("inline"), Symbol.bInline, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("static"), Symbol.bStatic, OutResult.Diagnostics);
				if (Object->HasField(TEXT("constMethod")))
				{
					bOk &= GetRequiredBool(Object, TEXT("constMethod"), Symbol.bConstMethod, OutResult.Diagnostics);
				}
				bOk &= GetRequiredBool(Object, TEXT("virtual"), Symbol.bVirtual, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("final"), Symbol.bFinal, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("finalDetection"), FinalDetection, OutResult.Diagnostics);
				if (bOk)
				{
					if (FinalDetection == TEXT("cxx-final-attr")) { Symbol.bFinalDetectionAvailable = true; }
					else if (FinalDetection == TEXT("unavailable")) { Symbol.bFinalDetectionAvailable = false; }
					else
					{
						OutResult.Diagnostics.Add(TEXT("symbol finalDetection is invalid"));
						bOk = false;
					}
					if (bOk && !Symbol.bFinalDetectionAvailable && Symbol.bFinal)
					{
						OutResult.Diagnostics.Add(TEXT("symbol final=true contradicts unavailable finalDetection"));
						bOk = false;
					}
				}
				bOk &= GetRequiredBool(Object, TEXT("templateDependent"), Symbol.bTemplateDependent, OutResult.Diagnostics);
				bOk &= GetPresentString(Object, TEXT("documentation"), Symbol.Documentation, OutResult.Diagnostics);
				bOk &= GetPresentString(Object, TEXT("reflectionPath"), Symbol.ReflectionPath, OutResult.Diagnostics);
				if (bOk && (!ParseHeaderKind(Kind, Symbol.Kind) || !ParseHeaderAccess(Access, Symbol.Access)))
				{
					OutResult.Diagnostics.Add(TEXT("symbol kind or access is invalid"));
					bOk = false;
				}
				const TSharedPtr<FJsonObject>* ReturnObject = nullptr;
				if (!Object->TryGetObjectField(TEXT("returnType"), ReturnObject) || ReturnObject == nullptr)
				{
					OutResult.Diagnostics.Add(TEXT("symbol returnType is missing"));
					bOk = false;
				}
				else
				{
					bOk &= ParseHeaderType(*ReturnObject, Symbol.ReturnType, OutResult.Diagnostics, TEXT("returnType"));
				}
				const TArray<TSharedPtr<FJsonValue>>* Parameters = nullptr;
				if (!Object->TryGetArrayField(TEXT("parameters"), Parameters) || Parameters == nullptr)
				{
					OutResult.Diagnostics.Add(TEXT("symbol parameters is missing"));
					bOk = false;
				}
				else
				{
					for (const TSharedPtr<FJsonValue>& ParameterValue : *Parameters)
					{
						const TSharedPtr<FJsonObject> ParameterObject = ParameterValue.IsValid() && ParameterValue->Type == EJson::Object ? ParameterValue->AsObject() : nullptr;
						if (!ParameterObject.IsValid()) { bOk = false; continue; }
						FHeaderParameterIR Parameter;
						bOk &= GetRequiredString(ParameterObject, TEXT("name"), Parameter.Name, OutResult.Diagnostics);
						const TSharedPtr<FJsonObject>* TypeObject = nullptr;
						if (!ParameterObject->TryGetObjectField(TEXT("type"), TypeObject) || TypeObject == nullptr) { bOk = false; }
						else { bOk &= ParseHeaderType(*TypeObject, Parameter.Type, OutResult.Diagnostics, TEXT("parameter.type")); }
						Symbol.Parameters.Add(MoveTemp(Parameter));
					}
				}
				if (bOk)
				{
					const FString ExpectedParameterSignature = ParameterSignature(Symbol);
					const FString ExpectedOverloadKey = Symbol.CanonicalName + TEXT("|") + ExpectedParameterSignature;
					if (Symbol.ParameterSignature != ExpectedParameterSignature || Symbol.OverloadKey != ExpectedOverloadKey)
					{
						OutResult.Diagnostics.Add(TEXT("symbol parameter signature or overloadKey does not match the parameter IR"));
						bOk = false;
					}
				}
				if (bOk && !Symbol.IsValid(&OutResult.Diagnostics)) { bOk = false; }
				if (bOk) { OutResult.Symbols.Add(MoveTemp(Symbol)); }
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* InheritanceEdges = nullptr;
		if (!Root->TryGetArrayField(TEXT("inheritanceEdges"), InheritanceEdges) || InheritanceEdges == nullptr)
		{
			OutResult.Diagnostics.Add(TEXT("inheritanceEdges array is missing"));
		}
		else
		{
			for (const TSharedPtr<FJsonValue>& Value : *InheritanceEdges)
			{
				const TSharedPtr<FJsonObject> Object = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
				if (!Object.IsValid())
				{
					OutResult.Diagnostics.Add(TEXT("inheritanceEdges contains a non-object"));
					continue;
				}
				FHeaderInheritanceEdgeIR Edge;
				FString Access;
				bool bOk = GetRequiredString(Object, TEXT("targetModule"), Edge.TargetModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("declaringModule"), Edge.DeclaringModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("derivedOwnerModule"), Edge.DerivedOwnerModule, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("baseOwnerKnown"), Edge.bBaseOwnerKnown, OutResult.Diagnostics);
				bOk &= GetPresentString(Object, TEXT("baseOwnerModule"), Edge.BaseOwnerModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("derivedCanonicalName"), Edge.DerivedCanonicalName, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("baseCanonicalName"), Edge.BaseCanonicalName, OutResult.Diagnostics);
				bOk &= GetPresentString(Object, TEXT("derivedUsr"), Edge.DerivedUsr, OutResult.Diagnostics);
				bOk &= GetPresentString(Object, TEXT("baseUsr"), Edge.BaseUsr, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("headerPath"), Edge.HeaderPath, OutResult.Diagnostics);
				if (bOk && Edge.HeaderPath != OutResult.Contract.HeaderPath)
				{
					OutResult.Diagnostics.Add(TEXT("inheritance edge headerPath does not match contract headerPath"));
					bOk = false;
				}
				bOk &= GetNonNegativeInteger(Object, TEXT("line"), Edge.Line, OutResult.Diagnostics);
				bOk &= GetNonNegativeInteger(Object, TEXT("column"), Edge.Column, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("access"), Access, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("virtual"), Edge.bVirtual, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("virtualKnown"), Edge.bVirtualKnown, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("templateDependent"), Edge.bTemplateDependent, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("templateDependentKnown"), Edge.bTemplateDependentKnown, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("resolved"), Edge.bResolved, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("resolvedKnown"), Edge.bResolvedKnown, OutResult.Diagnostics);
				if (bOk && !ParseHeaderAccess(Access, Edge.Access))
				{
					OutResult.Diagnostics.Add(TEXT("inheritance edge access is invalid"));
					bOk = false;
				}
				if (bOk && !Edge.IsValid(&OutResult.Diagnostics)) { bOk = false; }
				if (bOk)
				{
					OutResult.InheritanceEdges.Add(MoveTemp(Edge));
				}
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* TypeFacets = nullptr;
		if (!Root->TryGetArrayField(TEXT("typeFacets"), TypeFacets) || TypeFacets == nullptr)
		{
			OutResult.Diagnostics.Add(TEXT("typeFacets array is missing"));
		}
		else
		{
			for (const TSharedPtr<FJsonValue>& Value : *TypeFacets)
			{
				const TSharedPtr<FJsonObject> Object = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
				if (!Object.IsValid()) { OutResult.Diagnostics.Add(TEXT("typeFacets contains a non-object")); continue; }
				FHeaderTypeFacetIR Facet;
				bool bOk = GetRequiredString(Object, TEXT("targetModule"), Facet.TargetModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("declaringModule"), Facet.DeclaringModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("ownerModule"), Facet.OwnerModule, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("canonicalName"), Facet.CanonicalName, OutResult.Diagnostics);
				bOk &= GetPresentString(Object, TEXT("usr"), Facet.Usr, OutResult.Diagnostics);
				bOk &= GetRequiredString(Object, TEXT("headerPath"), Facet.HeaderPath, OutResult.Diagnostics);
				if (bOk && Facet.HeaderPath != OutResult.Contract.HeaderPath)
				{
					OutResult.Diagnostics.Add(TEXT("type facet headerPath does not match contract headerPath")); bOk = false;
				}
				bOk &= GetRequiredBool(Object, TEXT("definition"), Facet.bDefinition, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("definitionKnown"), Facet.bDefinitionKnown, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("virtualScanComplete"), Facet.bVirtualScanComplete, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("virtualScanCompleteKnown"), Facet.bVirtualScanCompleteKnown, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("directVirtualMethods"), Facet.bDirectVirtualMethods, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("directVirtualMethodsKnown"), Facet.bDirectVirtualMethodsKnown, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("slicingRisk"), Facet.bSlicingRisk, OutResult.Diagnostics);
				bOk &= GetRequiredBool(Object, TEXT("slicingRiskKnown"), Facet.bSlicingRiskKnown, OutResult.Diagnostics);
				if (bOk && !Facet.IsValid(&OutResult.Diagnostics)) { bOk = false; }
				if (bOk) { OutResult.TypeFacets.Add(MoveTemp(Facet)); }
			}
		}
		OutResult.SortDeterministically();
		TSet<FString> Seen;
		for (const FHeaderSymbolIR& Symbol : OutResult.Symbols)
		{
			if (Symbol.TargetModule != OutResult.Contract.TargetModule || Symbol.DeclaringModule != OutResult.Contract.DeclaringModule)
			{
				OutResult.Diagnostics.Add(FString::Printf(TEXT("symbol module provenance does not match contract: %s"), *Symbol.StableKey()));
			}
			if (Seen.Contains(Symbol.StableKey()))
			{
				OutResult.Diagnostics.Add(FString::Printf(TEXT("duplicate canonical overload: %s"), *Symbol.StableKey()));
			}
			Seen.Add(Symbol.StableKey());
		}
		TArray<FHeaderInheritanceEdgeIR> UniqueEdges;
		for (const FHeaderInheritanceEdgeIR& Edge : OutResult.InheritanceEdges)
		{
			if (Edge.TargetModule != OutResult.Contract.TargetModule || Edge.DeclaringModule != OutResult.Contract.DeclaringModule)
			{
				OutResult.Diagnostics.Add(FString::Printf(TEXT("inheritance edge module provenance does not match contract: %s"), *Edge.StableKey()));
			}
			if (!UniqueEdges.IsEmpty() && UniqueEdges.Last().StableKey() == Edge.StableKey())
			{
				FHeaderInheritanceEdgeIR& Existing = UniqueEdges.Last();
				if (!Existing.IsCompatibleWith(Edge))
				{
					OutResult.Diagnostics.Add(FString::Printf(TEXT("conflicting duplicate inheritance edge: %s"), *Edge.StableKey()));
				}
				else
				{
					if (Existing.DerivedUsr.IsEmpty()) { Existing.DerivedUsr = Edge.DerivedUsr; }
					if (Existing.BaseUsr.IsEmpty()) { Existing.BaseUsr = Edge.BaseUsr; }
					if (!Existing.bBaseOwnerKnown && Edge.bBaseOwnerKnown)
					{
						Existing.bBaseOwnerKnown = true;
						Existing.BaseOwnerModule = Edge.BaseOwnerModule;
					}
					if (!Existing.bResolvedKnown && Edge.bResolvedKnown)
					{
						Existing.bResolvedKnown = true;
						Existing.bResolved = Edge.bResolved;
					}
					if (Edge.Line < Existing.Line || (Edge.Line == Existing.Line && Edge.Column < Existing.Column))
					{
						Existing.Line = Edge.Line;
						Existing.Column = Edge.Column;
					}
				}
				continue;
			}
			UniqueEdges.Add(Edge);
		}
		OutResult.InheritanceEdges = MoveTemp(UniqueEdges);
		TArray<FHeaderTypeFacetIR> UniqueFacets;
		for (const FHeaderTypeFacetIR& Facet : OutResult.TypeFacets)
		{
			if (Facet.TargetModule != OutResult.Contract.TargetModule || Facet.DeclaringModule != OutResult.Contract.DeclaringModule)
			{
				OutResult.Diagnostics.Add(FString::Printf(TEXT("type facet module provenance does not match contract: %s"), *Facet.StableKey()));
			}
			if (!UniqueFacets.IsEmpty() && UniqueFacets.Last().StableKey() == Facet.StableKey())
			{
				if (!UniqueFacets.Last().IsCompatibleWith(Facet))
				{
					OutResult.Diagnostics.Add(FString::Printf(TEXT("conflicting duplicate type facet: %s"), *Facet.StableKey()));
				}
				else
				{
					FHeaderTypeFacetIR& Existing = UniqueFacets.Last();
					if (Facet.bDefinition && Facet.bDefinitionKnown && Existing.bDefinitionKnown && !Existing.bDefinition)
					{
						Existing.bDefinition = true;
						Existing.bVirtualScanComplete = Facet.bVirtualScanComplete;
						Existing.bVirtualScanCompleteKnown = Facet.bVirtualScanCompleteKnown;
						Existing.bDirectVirtualMethods = Facet.bDirectVirtualMethods;
						Existing.bDirectVirtualMethodsKnown = Facet.bDirectVirtualMethodsKnown;
						Existing.bSlicingRisk = Facet.bSlicingRisk;
						Existing.bSlicingRiskKnown = Facet.bSlicingRiskKnown;
					}
					if (Existing.Usr.IsEmpty()) { Existing.Usr = Facet.Usr; }
					if (!Existing.bDefinitionKnown && Facet.bDefinitionKnown) { Existing.bDefinitionKnown = true; Existing.bDefinition = Facet.bDefinition; }
					if (!Existing.bVirtualScanCompleteKnown && Facet.bVirtualScanCompleteKnown) { Existing.bVirtualScanCompleteKnown = true; Existing.bVirtualScanComplete = Facet.bVirtualScanComplete; }
					if (!Existing.bDirectVirtualMethodsKnown && Facet.bDirectVirtualMethodsKnown) { Existing.bDirectVirtualMethodsKnown = true; Existing.bDirectVirtualMethods = Facet.bDirectVirtualMethods; }
					if (!Existing.bSlicingRiskKnown && Facet.bSlicingRiskKnown) { Existing.bSlicingRiskKnown = true; Existing.bSlicingRisk = Facet.bSlicingRisk; }
				}
				continue;
			}
			UniqueFacets.Add(Facet);
		}
		OutResult.TypeFacets = MoveTemp(UniqueFacets);
		OutResult.bSuccess = OutResult.Diagnostics.Num() == 0
			&& ValidateHeaderFrontendContract(OutResult.Contract, &OutResult.Diagnostics);
		if (!OutResult.bSuccess) { OutResult.Symbols.Empty(); OutResult.InheritanceEdges.Empty(); OutResult.TypeFacets.Empty(); }
		return OutResult.bSuccess;
	}
}

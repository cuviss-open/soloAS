// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreRegistry.h"

namespace AngelscriptAutoBind
{
	/** The source kind collected before classification or code emission. */
	enum class ESymbolKind : uint8
	{
		Type,
		Function,
		Method,
		DataMember
	};

	/** Ownership facts required before a symbol can be emitted. */
	enum class ESymbolOwnership : uint8
	{
		NotApplicable,
		Unknown,
		Value,
		Borrowed,
		Owned,
		Shared
	};

	/** Access facts reported by the fixed-version libclang frontend. */
	enum class EHeaderAccess : uint8
	{
		Invalid,
		Public,
		Protected,
		Private,
		None
	};

	/** A lossless, portable C++ type spelling used by Header IR. */
	struct FHeaderTypeIR
	{
		FString CanonicalName;
		bool bConst = false;
		bool bReference = false;
		bool bPointer = false;
		ESymbolOwnership Ownership = ESymbolOwnership::Unknown;
	};

	struct FHeaderParameterIR
	{
		FString Name;
		FHeaderTypeIR Type;
	};

	/** Stable symbol contract emitted by HeaderCollector and imported by Generator. */
	struct ANGELSCRIPTAUTOBINDGENERATOR_API FHeaderSymbolIR
	{
		FString TargetModule;
		FString DeclaringModule;
		FString CanonicalName;
		ESymbolKind Kind = ESymbolKind::Type;
		FString HeaderPath;
		int32 Line = 0;
		int32 Column = 0;
		EHeaderAccess Access = EHeaderAccess::Invalid;
		bool bExported = false;
		bool bInline = false;
		bool bStatic = false;
		bool bConstMethod = false;
		bool bVirtual = false;
		bool bFinal = false;
		/** True only when the frontend could actually inspect a C++ final attribute. */
		bool bFinalDetectionAvailable = false;
		bool bTemplateDependent = false;
		FString OverloadKey;
		/** Canonical parameter/return signature used to derive OverloadKey. */
		FString ParameterSignature;
		FString TemplateIdentity;
		FHeaderTypeIR ReturnType;
		TArray<FHeaderParameterIR> Parameters;
		FString Documentation;
		FString ReflectionPath;

		bool IsValid(TArray<FString>* OutDiagnostics = nullptr) const;
		FString StableKey() const;
	};

	/** One inheritance relation collected from a C++ base-specifier. */
	struct FHeaderInheritanceEdgeIR
	{
		FString TargetModule;
		FString DeclaringModule;
		/** The derived declaration owner is explicit and must equal DeclaringModule. */
		FString DerivedOwnerModule;
		/** Base owner is intentionally optional: unknown never means same-module. */
		FString BaseOwnerModule;
		bool bBaseOwnerKnown = false;
		FString DerivedCanonicalName;
		FString BaseCanonicalName;
		/** USRs are optional because unresolved/dependent bases have no declaration. */
		FString DerivedUsr;
		FString BaseUsr;
		FString HeaderPath;
		int32 Line = 0;
		int32 Column = 0;
		EHeaderAccess Access = EHeaderAccess::Invalid;
		bool bVirtual = false;
		bool bVirtualKnown = false;
		bool bTemplateDependent = false;
		bool bTemplateDependentKnown = false;
		bool bResolved = false;
		bool bResolvedKnown = false;

		bool IsValid(TArray<FString>* OutDiagnostics = nullptr) const;
		/** Identity-only key; facts and source location are deliberately excluded. */
		FString StableKey() const;
		/** Checks non-location facts while allowing optional USR enrichment. */
		bool IsCompatibleWith(const FHeaderInheritanceEdgeIR& Other) const;
	};

	/** Header-level type facet. Unknown scan facts are retained rather than inferred as false. */
	struct FHeaderTypeFacetIR
	{
		FString TargetModule;
		FString DeclaringModule;
		FString OwnerModule;
		FString CanonicalName;
		FString Usr;
		FString HeaderPath;
		bool bDefinition = false;
		bool bDefinitionKnown = false;
		bool bVirtualScanComplete = false;
		bool bVirtualScanCompleteKnown = false;
		bool bDirectVirtualMethods = false;
		bool bDirectVirtualMethodsKnown = false;
		bool bSlicingRisk = false;
		bool bSlicingRiskKnown = false;

		bool IsValid(TArray<FString>* OutDiagnostics = nullptr) const;
		FString StableKey() const;
		bool IsCompatibleWith(const FHeaderTypeFacetIR& Other) const;
	};

	/** All provenance required to trust one HeaderCollector invocation. */
	struct FHeaderFrontendContract
	{
		int32 SchemaVersion = 0;
		FString FrontendVersion;
		FString ToolVersion;
		FString ToolSha256;
		/** Explicit trust state; echoed digests are never silently called verified. */
		FString DigestVerification;
		FString TargetModule;
		FString DeclaringModule;
		FString EngineProfile;
		FString Target;
		FString Platform;
		FString Configuration;
		FString EngineProvenance;
		FString UbtProvenance;
		FString InputDigest;
		/** Portable command identity; raw machine command lines are never persisted. */
		FString CompileCommand;
		FString CompileCommandDigest;
		int32 CompileCommandMatchCount = 0;
		int32 CompileArgumentCount = 0;
		int32 IncludePathCount = 0;
		int32 DefineCount = 0;
		TArray<FString> CompileArguments;
		/** Exact categories observed in the command (for example include/define/language). */
		TArray<FString> CompileArgumentSemantics;
		TArray<FString> IncludePaths;
		TArray<FString> Defines;
		FString HeaderPath;
	};

	struct FHeaderFrontendResult
	{
		bool bSuccess = false;
		FHeaderFrontendContract Contract;
		TArray<FHeaderSymbolIR> Symbols;
		TArray<FHeaderInheritanceEdgeIR> InheritanceEdges;
		TArray<FHeaderTypeFacetIR> TypeFacets;
		TArray<FString> Diagnostics;

		void SortDeterministically();
	};

	/** Strictly imports the HeaderCollector JSON contract; no fallback guessing. */
	ANGELSCRIPTAUTOBINDGENERATOR_API bool ImportHeaderFrontendJson(
		const FString& JsonText,
		FHeaderFrontendResult& OutResult);
	ANGELSCRIPTAUTOBINDGENERATOR_API bool ValidateHeaderFrontendContract(
		const FHeaderFrontendContract& Contract,
		TArray<FString>* OutDiagnostics = nullptr);
	/** The classification produced for a symbol before code emission. */
	enum class ESymbolDisposition : uint8
	{
		AutoBind,
		Curated,
		Unsupported
	};

	/** Evidence class assigned by a reflection inventory before plan emission. */
	enum class EInventoryClassification : uint8
	{
		ExistingAccessor,
		/** Compatibility spelling for older inventory consumers. */
		ExistingManual = ExistingAccessor,
		GeneratedCandidate,
		Reflected,
		Curated,
		Unsupported
	};

	/** Thread domains used to classify polymorphic call-site evidence. */
	enum class EAutoBindThreadDomain : uint8
	{
		Unknown,
		GameThread,
		AudioThread,
		WorkerThread,
		AnyThread
	};

	/** One explicit, identity-bearing call site for a polymorphic candidate. */
	struct FAutoBindCandidateCallSiteFact
	{
		FString Identity;
		EAutoBindThreadDomain ThreadDomain = EAutoBindThreadDomain::Unknown;
	};

	/** Runtime-neutral facts supplied by a collector; this type performs no scanning. */
	struct FAutoBindPolymorphicCandidateFacts
	{
		FString CandidateId;
		FString TargetModule;
		FString QualifiedName;
		ESymbolOwnership Ownership = ESymbolOwnership::Unknown;
		bool bPolymorphic = false;
		bool bPublic = false;
		bool bExported = false;
		bool bCallable = false;
		bool bAbiSafe = false;
		bool bNativePathPreserved = false;
		TArray<FAutoBindCandidateCallSiteFact> CallSites;
	};

	/**
	 * Eligibility only: no carrier or direct surface is emitted by this model.
	 * Rejected results always clear both generation flags and retain a stable reason.
	 */
	struct FAutoBindPolymorphicCandidateClassification
	{
		ESymbolDisposition Disposition = ESymbolDisposition::Unsupported;
		FString Reason;
		bool bNativePathPreserved = false;
		bool bGenerateCarrier = false;
		bool bGenerateDirect = false;
	};

	/**
	 * Classifies explicit polymorphic candidate facts without Runtime/reflection access.
	 * Facts are validated in deterministic priority order: structure, thread evidence,
	 * native-path preservation, then public callable ABI eligibility.
	 */
	ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindPolymorphicCandidateClassification ClassifyPolymorphicCandidate(
		const FAutoBindPolymorphicCandidateFacts& Facts
	);

	/** The name algorithm version mirrored from UE-AS fork Runtime's helper. */
	inline constexpr const TCHAR* RuntimeScriptNameProfile = TEXT("haze-5.7-runtime-script-name-v1");
	inline constexpr const TCHAR* CanonicalSignatureProfileVersion = TEXT("angelscript-canonical-call-signature-v1");
	inline constexpr const TCHAR* HiddenCallTransformProfileVersion = TEXT("angelscript-hidden-call-transform-v1");

	enum class ERuntimeScriptNameSource : uint8
	{
		Original,
		ScriptNameAlias,
		ScriptMethodAlias,
		PrefixStripped,
		RuntimeOriginalFallback
	};

	/** Runtime-neutral input facts for GetScriptNameForFunction's pure mirror. */
	struct FRuntimeScriptNameInput
	{
		FString OriginalName;
		/** Raw identity of the function being resolved; peers must exclude it. */
		FString FunctionIdentity;
		bool bHasScriptNameMetadata = false;
		FString ScriptNameMetadata;
		bool bHasScriptMethodMetadata = false;
		FString ScriptMethodMetadata;
		bool bBlueprintEvent = false;

		struct FPeer
		{
			FString FunctionIdentity;
			FString RawName;
			bool bFactsKnown = false;
			bool bBlueprintCallable = false;
			bool bBlueprintPure = false;
			bool bBlueprintEvent = false;
			bool bScriptCallable = false;
		};
		/** Current owning-class peers, with the current function included or omitted. */
		TArray<FPeer> OwnerPeers;
	};

	struct FRuntimeScriptNameResult
	{
		FString FinalName;
		ERuntimeScriptNameSource Source = ERuntimeScriptNameSource::Original;
		bool bPrefixOrEventPrefixRemoved = false;
		bool bUsedRuntimeOriginalFallback = false;
	};

	enum class EAutoBindCallShape : uint8
	{
		Unknown,
		FreeFunction,
		Method,
		Event
	};

	struct FAutoBindCanonicalParameter
	{
		/** Canonical mapped AS type; parameter names and defaults are excluded. */
		FString Type;
		/** One of in, out, or inout. */
		FString Direction;
	};

	/** Structured canonical AS signature used for exact name arbitration. */
	struct ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindCanonicalCallSignature
	{
		FString ReturnType;
		TArray<FAutoBindCanonicalParameter> Parameters;
		EAutoBindCallShape Shape = EAutoBindCallShape::Unknown;
		bool bConst = false;
		FString CanonicalSignatureProfile;
		FString HiddenCallTransformProfile;

		bool IsValid(FString* OutReason = nullptr) const;
		FString StableKey() const;
		bool operator==(const FAutoBindCanonicalCallSignature& Other) const
		{
			return StableKey() == Other.StableKey();
		}
	};

	struct FAutoBindReflectedSurface
	{
		FString OwnerIdentity;
		FString CppQualifiedName;
		FRuntimeScriptNameInput NameInput;
		FRuntimeScriptNameResult ResolvedName;
		FAutoBindCanonicalCallSignature Signature;
		bool bFactsKnown = false;
		bool bBlueprintCallable = false;
		bool bBlueprintPure = false;
		bool bScriptCallable = false;
	};

	struct FAutoBindGeneratedSurface
	{
		FString BindingId;
		FString OwnerIdentity;
		FString CppQualifiedName;
		FString OriginalName;
		FString GeneratedName;
		bool bFinalNameKnown = false;
		FString NameTransformProfile;
		FAutoBindCanonicalCallSignature Signature;
	};

	enum class EAutoBindNameArbitrationDecision : uint8
	{
		GeneratedDirect,
		ReflectedFallback,
		OverloadCoexistence,
		GeneratedNativeSuffix,
		Curated,
		Unsupported
	};

	struct FAutoBindNameArbitrationEntry
	{
		FString BindingId;
		FString OwnerIdentity;
		FString CppQualifiedName;
		FString OriginalName;
		FString GeneratedName;
		FString FinalName;
		FString ReflectedName;
		FString NameSource;
		FString CanonicalSignature;
		FString Fingerprint;
		EAutoBindNameArbitrationDecision Decision = EAutoBindNameArbitrationDecision::Unsupported;
		FString Reason;
		bool bNameFallback = false;
		bool bEventCollision = false;
		bool bReflectedFactsKnown = false;
		bool bReflectedBlueprintCallable = false;
		bool bReflectedBlueprintPure = false;
		bool bReflectedBlueprintEvent = false;
		bool bReflectedScriptCallable = false;
		bool bExecutable = false;
	};

	struct FAutoBindNameManifestCounts
	{
		int32 GeneratedDirect = 0;
		int32 ReflectedFallback = 0;
		int32 OverloadCoexistence = 0;
		int32 GeneratedNativeSuffix = 0;
		int32 Curated = 0;
		int32 Unsupported = 0;

		int32 Discovered() const
		{
			return GeneratedDirect + ReflectedFallback + OverloadCoexistence
				+ GeneratedNativeSuffix + Curated + Unsupported;
		}
		bool IsConserved(int32 EntryCount) const
		{
			return GeneratedDirect >= 0 && ReflectedFallback >= 0
				&& OverloadCoexistence >= 0 && GeneratedNativeSuffix >= 0
				&& Curated >= 0 && Unsupported >= 0 && Discovered() == EntryCount;
		}
	};

	/** Deterministic per-symbol manifest produced by the Generator only. */
	struct FAutoBindNameManifest
	{
		int32 SchemaVersion = 2;
		FString Profile = RuntimeScriptNameProfile;
		bool bValid = false;
		bool bHasBaseline = false;
		TArray<FAutoBindNameArbitrationEntry> Entries;
		FAutoBindNameManifestCounts Counts;
		FString Reason;
		TArray<FString> Diagnostics;

		void SortDeterministically();
		ANGELSCRIPTAUTOBINDGENERATOR_API bool Validate(TArray<FString>* OutDiagnostics = nullptr, bool bRequireCurrentProfile = true) const;
		ANGELSCRIPTAUTOBINDGENERATOR_API FString Serialize() const;
		ANGELSCRIPTAUTOBINDGENERATOR_API static bool Deserialize(const FString& JsonText, FAutoBindNameManifest& OutManifest, TArray<FString>* OutDiagnostics = nullptr);
	};

	struct FAutoBindNameManifestComparison
	{
		bool bValid = false;
		bool bPublishAllowed = false;
		bool bFirstAdoption = false;
		bool bRequiresConfirmation = false;
		TArray<FString> Diagnostics;
	};

	ANGELSCRIPTAUTOBINDGENERATOR_API bool ResolveRuntimeScriptName(
		const FRuntimeScriptNameInput& Input,
		FRuntimeScriptNameResult& OutResult);

	ANGELSCRIPTAUTOBINDGENERATOR_API bool BuildNameArbitration(
		const TArray<FAutoBindReflectedSurface>& ReflectedSurfaces,
		const TArray<FAutoBindGeneratedSurface>& GeneratedSurfaces,
		TArray<FAutoBindNameArbitrationEntry>& OutEntries,
		TArray<FString>* OutDiagnostics = nullptr);

	ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindNameManifest BuildNameManifest(
		const TArray<FAutoBindReflectedSurface>& ReflectedSurfaces,
		const TArray<FAutoBindGeneratedSurface>& GeneratedSurfaces);

	ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindNameManifestComparison CompareNameManifests(
		const FAutoBindNameManifest& Previous,
		const FAutoBindNameManifest& Current,
		bool bConfirmChanges);

	/** Exact, versioned facts for the first real EnhancedInput method pair. */
	struct FEnhancedInputAuditInput
	{
		FString TargetModule;
		FString DeclaringModule;
		FString OwnerIdentity;
		FString HeaderPath;
		FString HeaderSha256;
		FString NativeName;
		FString NativeCppSignature;
		FString NativeReturnType;
		FString NativeParameterType;
		FString ReflectedName;
		FString ReflectedCppSignature;
		FString ReflectedDisplayName;
		bool bNativeVirtual = false;
		bool bNativeConst = false;
		bool bNativeExported = false;
		bool bReflectedBlueprintCallable = false;
		bool bReflectedConst = false;
		bool bHeaderDigestVerified = false;
	};

	struct FAutoBindEnhancedInputManifestEntry
	{
		FString BindingId;
		FString RegistrationKey;
		FString Fingerprint;
		FString OwnerIdentity;
		FString CppQualifiedName;
		FString FinalName;
		FString CanonicalSignature;
		FString Provenance;
		FString Reason;
		EAutoBindNameArbitrationDecision Decision = EAutoBindNameArbitrationDecision::Unsupported;
		bool bVirtual = false;
		bool bAsOverrideable = false;
		bool bNativeDirectAudited = false;
		bool bExecutable = false;
	};

	struct FAutoBindEnhancedInputManifest
	{
		int32 SchemaVersion = 1;
		bool bValid = false;
		bool bAuditAccepted = false;
		FString HeaderSha256;
		FString Reason;
		TArray<FString> Diagnostics;
		TArray<FAutoBindEnhancedInputManifestEntry> Entries;

		void SortDeterministically();
	};

	/** Returns the checked-in UE-AS fork 5.7 audit snapshot; no Runtime access. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FEnhancedInputAuditInput MakeEnhancedInputAuditInput();
	/** Validates all native and reflected facts before granting the direct exception. */
	ANGELSCRIPTAUTOBINDGENERATOR_API bool ValidateEnhancedInputAudit(
		const FEnhancedInputAuditInput& Audit,
		FString* OutReason = nullptr);
	/** Builds the EnhancedInput manifest through the shared P2d-3a naming mirror. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindEnhancedInputManifest BuildEnhancedInputManifest(
		const FEnhancedInputAuditInput& Audit);
	/** Emits type evidence first, then the audited native direct and reflected K2 claims. */
	ANGELSCRIPTAUTOBINDGENERATOR_API TArray<FAutoBindPlanEntry> MakeEnhancedInputPlanEntries(
		const FString& GeneratedCommentTagReference);

	/** Runtime-independent symbol description used by the editor generator. */
	struct FSymbolDescription
	{
		/** C++ identity used for BindingId; it is never reused as an AS identity. */
		FString TargetModule;
		FString QualifiedName;
		FString Signature;
		FString DeclaringModule;
		FString HeaderPath;
		int32 SourceLine = 0;
		int32 SourceColumn = 0;
		bool bExported = false;
		bool bInline = false;
		bool bVirtual = false;
		bool bFinal = false;
		bool bTemplateDependent = false;
		/** Final Angelscript registration scope and identity. All three are required for AutoBind. */
		FString ScriptModule;
		FString ScriptQualifiedName;
		FString ScriptSignature;
		/** Explicit adapter capability selected by the module source mapping. */
		FString AdapterKind;
		ESymbolKind Kind = ESymbolKind::Type;
		ESymbolOwnership Ownership = ESymbolOwnership::NotApplicable;
		bool bPublic = false;
		/** True only when reflection metadata explicitly grants Blueprint access. */
		bool bBlueprintAccessible = false;
		/** True for virtual/BlueprintEvent surfaces that cannot use direct thunks. */
		bool bScriptOverrideable = false;
		bool bRead = false;
		bool bWrite = false;
		bool bConst = false;
		bool bBitfield = false;
		bool bStatic = false;
		bool bArray = false;
		bool bAlreadyReflected = false;
		FString SourceDocumentation;
		ESymbolDisposition Disposition = ESymbolDisposition::Unsupported;
		FString Reason;
	};

	ANGELSCRIPTAUTOBINDGENERATOR_API bool ConvertHeaderSymbolToDescription(
		const FHeaderSymbolIR& HeaderSymbol,
		FSymbolDescription& OutDescription,
		TArray<FString>* OutDiagnostics = nullptr);

	/** Result of conservative data-member classification. */
	struct FDataMemberClassification
	{
		ESymbolDisposition Disposition = ESymbolDisposition::Unsupported;
		bool bRead = false;
		bool bWrite = false;
		FString Reason;
	};

	/** Existing evidence supplied by a collector without touching the Runtime. */
	struct FBindingClaimEvidence
	{
		bool bPresent = false;
		bool bHasFingerprint = false;
		EAutoBindSource Source = EAutoBindSource::Existing;
		FString Fingerprint;
		FString ClaimGroup;
		FString FallbackFor;
	};

	/** Stable generator IR used to construct exactly one plan entry per symbol. */
	struct FGeneratorBindingIR
	{
		FSymbolDescription Symbol;
		FString BindingId;
		FString RegistrationKey;
		FString Fingerprint;
	};

	/** One deterministic item in a module reflection inventory. */
	struct FInventoryEntry
	{
		FSymbolDescription Symbol;
		EInventoryClassification Classification = EInventoryClassification::Unsupported;
		FString ReflectionPath;
		TArray<FString> Requires;
	};

	/** Reflection facts are retained even when a symbol is not executable. */
	struct FReflectionInventory
	{
		FString TargetModule;
		TArray<FInventoryEntry> Entries;
		bool bComplete = false;
		FString Reason;

		int32 GetClassificationCount(EInventoryClassification Classification) const
		{
			int32 Count = 0;
			for (const FInventoryEntry& Entry : Entries)
			{
				if (Entry.Classification == Classification)
				{
					++Count;
				}
			}
			return Count;
		}

		int32 GetUnexplainedSkipCount() const
		{
			int32 Count = 0;
			for (const FInventoryEntry& Entry : Entries)
			{
				const bool bSkipped = Entry.Classification == EInventoryClassification::Curated
					|| Entry.Classification == EInventoryClassification::Unsupported
					|| Entry.Symbol.Disposition == ESymbolDisposition::Curated
					|| Entry.Symbol.Disposition == ESymbolDisposition::Unsupported;
				if (bSkipped && Entry.Symbol.Reason.IsEmpty())
				{
					++Count;
				}
			}
			return Count;
		}

		bool ValidateConservation() const
		{
			return Entries.Num() == GetClassificationCount(EInventoryClassification::ExistingAccessor)
				+ GetClassificationCount(EInventoryClassification::GeneratedCandidate)
				+ GetClassificationCount(EInventoryClassification::Reflected)
				+ GetClassificationCount(EInventoryClassification::Curated)
				+ GetClassificationCount(EInventoryClassification::Unsupported);
		}

		void SortDeterministically()
		{
			Entries.Sort([](const FInventoryEntry& Left, const FInventoryEntry& Right)
			{
				if (Left.Symbol.TargetModule != Right.Symbol.TargetModule)
				{
					return Left.Symbol.TargetModule < Right.Symbol.TargetModule;
				}
				if (Left.Symbol.QualifiedName != Right.Symbol.QualifiedName)
				{
					return Left.Symbol.QualifiedName < Right.Symbol.QualifiedName;
				}
				if (Left.Symbol.Signature != Right.Symbol.Signature)
				{
					return Left.Symbol.Signature < Right.Symbol.Signature;
				}
				if (Left.ReflectionPath != Right.ReflectionPath)
				{
					return Left.ReflectionPath < Right.ReflectionPath;
				}
				return static_cast<uint8>(Left.Classification) < static_cast<uint8>(Right.Classification);
			});
		}
	};

	/** Validates a tag before it is placed in a generated source comment. */
	ANGELSCRIPTAUTOBINDGENERATOR_API bool IsValidGeneratedCommentTag(
		const FString& Tag
	);

	/** Emits exactly one deterministic tagged source-comment line, or empty on invalid input. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FString EmitGeneratedComment(
		const FString& Tag,
		const FString& SourceDocumentation
	);

	/** Emits the deterministic GameplayTags source provenance header. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FString EmitGameplayTagsSourceHeader(
		const FString& Tag
	);

	/**
	 * Re-emits a complete generated shard from the checked-in template. The
	 * template must contain __ASAB_GENERATED_COMMENT_TAG__ for every generated
	 * provenance comment; invalid tags or missing placeholders fail closed.
	 */
	ANGELSCRIPTAUTOBINDGENERATOR_API FString EmitGameplayTagsSourceFromTemplate(
		const FString& TemplateText,
		const FString& Tag
	);

	/** Emits an AssetRegistry shard from its checked-in template. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FString EmitAssetRegistrySourceFromTemplate(
		const FString& TemplateText,
		const FString& Tag
	);
	/** Emits an EnhancedInput shard from its checked-in template. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FString EmitEnhancedInputSourceFromTemplate(
		const FString& TemplateText,
		const FString& Tag
	);

	/** Classifies a data member without emitting or registering a binding. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FDataMemberClassification ClassifyDataMember(
		const FSymbolDescription& Symbol
	);

	/**
	 * Builds the public-reflection inventory for the GameplayTags runtime
	 * module. The inventory is descriptive and never registers an AS symbol.
	 */
	ANGELSCRIPTAUTOBINDGENERATOR_API FReflectionInventory BuildGameplayTagsInventory();

	/**
	 * Returns the executable candidates plus exact suppressed type prerequisites
	 * required by the scheduler. Other reflected, curated and unsupported
	 * entries remain represented in the inventory but cannot create claims.
	 */
	ANGELSCRIPTAUTOBINDGENERATOR_API TArray<FAutoBindPlanEntry> MakeGameplayTagsPlanEntries(
		const FString& GeneratedCommentTagReference
	);

	struct FGenerationReport;

	/** Deterministic identities; Signature is included so overloads cannot collide. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FGeneratorBindingIR MakeBindingIR(const FSymbolDescription& Symbol);
	ANGELSCRIPTAUTOBINDGENERATOR_API FString MakeBindingId(const FSymbolDescription& Symbol);
	ANGELSCRIPTAUTOBINDGENERATOR_API FString MakeRegistrationKey(const FSymbolDescription& Symbol);
	ANGELSCRIPTAUTOBINDGENERATOR_API FString MakeFingerprint(const FSymbolDescription& Symbol);
	/** Resolves a source-mapped adapter capability without inspecting API names. */
	ANGELSCRIPTAUTOBINDGENERATOR_API FString ResolveAdapterKind(const FSymbolDescription& Symbol);

	/**
	 * Makes one scheduler entry without registering it. Exact existing/manual
	 * evidence suppresses the generated operation; name-only evidence remains
	 * explicitly UnverifiableExisting. ClaimGroup/FallbackFor are metadata for a
	 * source fallback, never permission to emit duplicate declarations.
	 */
	ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindPlanEntry MakePlanEntry(
		const FSymbolDescription& Symbol,
		EAutoBindStage Stage,
		const TArray<FString>& Requires,
		const FString& GeneratedCommentTagReference,
		const FBindingClaimEvidence& ExistingEvidence = FBindingClaimEvidence{}
	);

	/** Sorts IR by stable identity and preserves one entry for each input symbol. */
	ANGELSCRIPTAUTOBINDGENERATOR_API TArray<FAutoBindPlanEntry> MakePlanEntries(
		const FGenerationReport& Report,
		EAutoBindStage Stage,
		const FString& GeneratedCommentTagReference
	);

	/** Stable report shape shared by collectors and future emitters. */
	struct FGenerationReport
	{
		TArray<FSymbolDescription> Symbols;

		void SortDeterministically()
		{
			Symbols.Sort([](const FSymbolDescription& Left, const FSymbolDescription& Right)
			{
				if (Left.TargetModule != Right.TargetModule)
				{
					return Left.TargetModule < Right.TargetModule;
				}
				if (Left.QualifiedName != Right.QualifiedName)
				{
					return Left.QualifiedName < Right.QualifiedName;
				}
				if (Left.Signature != Right.Signature)
				{
					return Left.Signature < Right.Signature;
				}
				if (Left.ScriptModule != Right.ScriptModule)
				{
					return Left.ScriptModule < Right.ScriptModule;
				}
				if (Left.ScriptQualifiedName != Right.ScriptQualifiedName)
				{
					return Left.ScriptQualifiedName < Right.ScriptQualifiedName;
				}
				if (Left.ScriptSignature != Right.ScriptSignature)
				{
					return Left.ScriptSignature < Right.ScriptSignature;
				}
				if (Left.Kind != Right.Kind)
				{
					return static_cast<uint8>(Left.Kind) < static_cast<uint8>(Right.Kind);
				}
				if (Left.Ownership != Right.Ownership)
				{
					return static_cast<uint8>(Left.Ownership) < static_cast<uint8>(Right.Ownership);
				}
				if (Left.bPublic != Right.bPublic)
				{
					return Left.bPublic < Right.bPublic;
				}
				if (Left.bBlueprintAccessible != Right.bBlueprintAccessible)
				{
					return Left.bBlueprintAccessible < Right.bBlueprintAccessible;
				}
				if (Left.bScriptOverrideable != Right.bScriptOverrideable)
				{
					return Left.bScriptOverrideable < Right.bScriptOverrideable;
				}
				if (Left.bRead != Right.bRead)
				{
					return Left.bRead < Right.bRead;
				}
				if (Left.bWrite != Right.bWrite)
				{
					return Left.bWrite < Right.bWrite;
				}
				if (Left.bConst != Right.bConst)
				{
					return Left.bConst < Right.bConst;
				}
				if (Left.bBitfield != Right.bBitfield)
				{
					return Left.bBitfield < Right.bBitfield;
				}
				if (Left.bStatic != Right.bStatic)
				{
					return Left.bStatic < Right.bStatic;
				}
				if (Left.bArray != Right.bArray)
				{
					return Left.bArray < Right.bArray;
				}
				if (Left.bAlreadyReflected != Right.bAlreadyReflected)
				{
					return Left.bAlreadyReflected < Right.bAlreadyReflected;
				}
				if (Left.SourceDocumentation != Right.SourceDocumentation)
				{
					return Left.SourceDocumentation < Right.SourceDocumentation;
				}
				if (Left.Disposition != Right.Disposition)
				{
					return static_cast<uint8>(Left.Disposition) < static_cast<uint8>(Right.Disposition);
				}
				return Left.Reason < Right.Reason;
			});
		}
	};

	/** P0 generator entry point; collectors and emission are intentionally empty. */
	class ANGELSCRIPTAUTOBINDGENERATOR_API FAutoBindGenerator final
	{
	public:
		static FGenerationReport MakeEmptyReport();
	};
}

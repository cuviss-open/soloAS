// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

namespace AngelscriptAutoBind::Mcp
{
	enum class EApiOrigin : uint8
	{
		Cpp,
		As,
	};

	enum class EApiTier : uint8
	{
		Core,
		Extended,
		Internal,
	};

	enum class EApiSymbolKind : uint8
	{
		GlobalFunction,
		GlobalProperty,
		Type,
		Method,
		Property,
		Factory,
		Behaviour,
		Enum,
		EnumValue,
		Funcdef,
		ChildFuncdef,
		Typedef,
		ImportedFunction,
	};

	enum class EApiPropertyVisibility : uint8
	{
		Public,
		Protected,
		Private,
	};

	/**
	 * Property facts exposed by public AngelScript type-info and Runtime
	 * descriptors. The SDK reports the storage reference bit and access mask,
	 * but does not expose a property setter or constness contract, so its
	 * writability remains deliberately unknown; Blueprint writability is a
	 * separate descriptor-backed classification.
	 */
	enum class EApiPropertyWritability : uint8
	{
		Unknown,
	};

	/** Blueprint write eligibility copied from a script class property descriptor. */
	enum class EApiBlueprintWritability : uint8
	{
		Unavailable,
		NotWritable,
		Writable,
	};

	enum class EApiCallableTypeKnownness : uint8
	{
		Known,
		Unknown,
	};

	enum class EApiCallableTypeReason : uint8
	{
		None,
		GenericReferenceAbiUnproven,
	};

	/** Public surface that supplied the documentation observation. */
	enum class EApiDocumentationSource : uint8
	{
		RuntimeDocumentationRegistry,
		PublicSdkUnavailable,
	};

	/** Whether the documentation text is known, including a queried empty value. */
	enum class EApiDocumentationKnownness : uint8
	{
		Present,
		ExplicitlyEmpty,
		Unavailable,
	};

	struct FApiPropertyMetadata
	{
		EApiPropertyVisibility Visibility = EApiPropertyVisibility::Public;
		bool bInherited = false;
		bool bReference = false;
		uint32 AccessMask = 0;
		bool bReadable = false;
		/** Separate from the public SDK writability observation above. */
		EApiBlueprintWritability BlueprintWritability = EApiBlueprintWritability::Unavailable;
		EApiPropertyWritability Writability = EApiPropertyWritability::Unknown;
	};

	struct FApiCallableType
	{
		FString Declaration;
		/** Signed SDK diagnostic; INDEX_NONE is retained only for classified generic references. */
		int32 TypeId = INDEX_NONE;
		uint32 Flags = 0;
		EApiCallableTypeKnownness Knownness = EApiCallableTypeKnownness::Known;
		EApiCallableTypeReason Reason = EApiCallableTypeReason::None;
	};

	struct FApiCallableMetadata
	{
		FApiCallableType ReturnType;
		TArray<FApiCallableType> Parameters;
		bool bReadOnly = false;
		bool bFinal = false;
		bool bOverride = false;
		bool bShared = false;
		bool bProperty = false;
	};

	/** Provenance and knownness of a symbol's documentation observation. */
	struct FApiDocumentationMetadata
	{
		/** The runtime registry is set only after an actual public docs query. */
		EApiDocumentationSource Source = EApiDocumentationSource::PublicSdkUnavailable;
		/** Empty text is explicit only when the runtime registry was queried. */
		EApiDocumentationKnownness Knownness = EApiDocumentationKnownness::Unavailable;
	};

	/** One immutable, public-SDK observation of a final AngelScript API symbol. */
	struct FApiSymbol
	{
		FString Id;
		EApiOrigin Origin = EApiOrigin::Cpp;
		EApiSymbolKind Kind = EApiSymbolKind::Type;
		FString Module;
		FString Owner;
		FString Namespace;
		FString Name;
		FString Declaration;
		FString Documentation;
		EApiTier Tier = EApiTier::Core;
		TArray<FString> Tags;
		FString SourceModule;
		/** Exact collector overload key, or the stable path of a registered native UFunction. */
		FString CppFunctionId;
		/** Origin of the exact identity: autobind-static, autobind-dynamic or reflection. */
		FString CppRegistration;
		/** Value identity from the public docs registry or Runtime native type mapping. */
		FString NativeReflectionPath;
		/** Optional UCLASS, UINTERFACE or USTRUCT; absent for historical function records. */
		FString NativeReflectionKind;
		TOptional<int32> ScriptTemplateArity;
		FString DeclaringModule;
		FString RegistrationSource;
		TOptional<bool> Registered;
		FApiDocumentationMetadata DocumentationMetadata;
		bool bAvailable = true;
		/** Set only for EApiSymbolKind::Property; absent for every other kind. */
		TOptional<FApiPropertyMetadata> PropertyMetadata;
		/** Set only for callable kinds; absent for every other kind. */
		TOptional<FApiCallableMetadata> CallableMetadata;
	};

	/** Raw public observations and canonical index counts for one provider refresh. */
	struct FApiCatalogCounts
	{
		int32 CppObserved = 0;
		int32 AsObserved = 0;
		int32 DuplicateObservations = 0;
		int32 CanonicalSymbols = 0;
		int32 IndexedSymbols = 0;

		bool IsConserved() const
		{
			return CppObserved + AsObserved == CanonicalSymbols + DuplicateObservations
				&& CanonicalSymbols == IndexedSymbols;
		}
	};

	/** A public-SDK capability boundary retained with every committed snapshot. */
	struct FApiCatalogBoundary
	{
		FString Code;
		FString Detail;
	};

	/** Value-only catalog state. SDK objects are never retained after collection. */
	struct FApiCatalogSnapshot
	{
		FString SnapshotId;
		uint64 SuccessGeneration = 0;
		uint64 FailureGeneration = 0;
		bool bReady = false;
		bool bStaleAfterFailedReload = false;
		bool bApiTiersEnabled = false;
		FString Diagnostic;
		FApiCatalogCounts Counts;
		TArray<FApiCatalogBoundary> Boundaries;
		TArray<FApiSymbol> Symbols;
	};

	/** A coherent provider read captured under one lock acquisition. */
	struct FApiCatalogReadView
	{
		FString StreamId;
		double RefreshMilliseconds = 0.0;
		FApiCatalogSnapshot Current;
		/** Complete successful value snapshots, newest prior snapshot first. */
		TArray<FApiCatalogSnapshot> SuccessfulHistory;
	};

	struct FApiCatalogDeltaCounts
	{
		int32 Added = 0;
		int32 Removed = 0;
		int32 Changed = 0;
	};

	/** Value-only changes between two successful immutable catalog snapshots. */
	struct FApiCatalogDelta
	{
		FString FromSnapshotId;
		FString ToSnapshotId;
		uint64 FromSuccessGeneration = 0;
		uint64 ToSuccessGeneration = 0;
		bool bResetRequired = false;
		FString Reason;
		TArray<FApiSymbol> Added;
		TArray<FApiSymbol> Removed;
		TArray<FApiSymbol> Changed;
		FApiCatalogDeltaCounts Counts;
		TArray<FString> AvailableBaselines;
	};

	/** Plugin-owned snapshot increment, not an SDK-native change subscription. */
	struct FApiCatalogIncrement
	{
		FString Cursor;
		bool bResetRequired = false;
		FString Reason;
		FApiCatalogDelta Delta;
		FApiCatalogSnapshot FullSnapshot;
		double RefreshMilliseconds = 0.0;
	};
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString BuildApiCursor(const FString& StreamId, const FApiCatalogSnapshot& Snapshot);
	constexpr int32 MaxApiCatalogObservations = 100000;

	/** Hard fail-closed bound; a delta is never silently truncated. */
	constexpr int64 MaxPersistedCatalogBytes = 64ll * 1024ll * 1024ll;
	constexpr int32 MaxApiCatalogDeltaEntries = 10000;
	/** Maximum number of prior successful value snapshots retained for cursors. */
	constexpr int32 MaxApiCatalogHistoryEntries = 2;
	/** Maximum number of symbols returned by one API catalog page. */
	constexpr int32 MaxApiCatalogPageEntries = 1000;

	struct FApiQuery
	{
		FString Text;
		FString Module;
		TOptional<EApiOrigin> Origin;
		TOptional<EApiSymbolKind> Kind;
		TOptional<EApiTier> Tier;
		bool bAllTiers = false;
		TArray<FString> Tags;
		TArray<FString> ExcludeTags;
		int32 Offset = 0;
		int32 Limit = 100;
	};

	struct FApiQueryPage
	{
		FString SnapshotId;
		int32 TotalMatches = 0;
		int32 HiddenCount = 0;
		TArray<FApiSymbol> Symbols;
	};

	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiOriginName(EApiOrigin Origin);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiTierName(EApiTier Tier);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiSymbolKindName(EApiSymbolKind Kind);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiPropertyVisibilityName(EApiPropertyVisibility Visibility);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiPropertyWritabilityName(EApiPropertyWritability Writability);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiBlueprintWritabilityName(EApiBlueprintWritability Writability);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiCallableTypeKnownnessName(EApiCallableTypeKnownness Knownness);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiCallableTypeReasonName(EApiCallableTypeReason Reason);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiDocumentationSourceName(EApiDocumentationSource Source);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString GetApiDocumentationKnownnessName(EApiDocumentationKnownness Knownness);
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool IsApiCallableKind(EApiSymbolKind Kind);
	/** Returns true only for a complete generic reference parameter declaration segment. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool IsApiGenericReferenceParameterDeclaration(const FString& Declaration);
	/** Returns true only when a callable symbol has complete public-SDK value metadata. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool HasCompleteApiCallableMetadata(const FApiSymbol& Symbol);
	/** Returns true when a callable symbol is complete or conservatively classified from public SDK values. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool HasClassifiedApiCallableMetadata(const FApiSymbol& Symbol);
	/** Returns a versioned digest of canonical value fields, never an SDK pointer or runtime index. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString BuildStableSymbolId(const FApiSymbol& Symbol);
	/** Returns the v3 SHA-1 digest of the complete visible catalog value; counts and status envelope are excluded. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FString BuildApiSnapshotId(const FApiCatalogSnapshot& Snapshot);
	/** Compares all agent-visible symbol value fields, including documentation and metadata presence. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool AreApiSymbolValuesEqual(const FApiSymbol& Left, const FApiSymbol& Right);
	/** Computes a value delta from the coherent current/previous read view. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API FApiCatalogDelta BuildApiCatalogDelta(
		const FApiCatalogReadView& View,
		const FString& SinceSnapshotId);

	/** Native registry only, before the first script module is compiled. Does not publish live API tiers. */
	ANGELSCRIPTAUTOBINDMCPPROVIDER_API bool CollectNativeBootstrapSnapshot(FApiCatalogSnapshot& OutSnapshot);

	/**
	 * In-process catalog provider. Public lifecycle entry points are serial,
	 * game-thread compile-lifecycle calls: each refresh fully re-enumerates the
	 * public SDK and commits an immutable value snapshot; GetChanges computes a
	 * value delta against the current or bounded prior successful snapshots. A
	 * failed reload retains the last successful catalog value.
	 */
	class ANGELSCRIPTAUTOBINDMCPPROVIDER_API FApiCatalogProvider final
	{
	public:
		static FApiCatalogProvider& Get();
		/** Game-thread subscriptions for at most eight exact namespaces. Borrowed until release/shutdown; null for invalid scope or capacity. */
		static FApiCatalogProvider* GetIncremental(const FString& Namespace);
		static bool ReleaseIncremental(const FString& Namespace);
		static void RefreshIncrementalCatalogs();
		static void ShutdownIncrementalCatalogs();

		/** Serial game-thread compile-lifecycle marker before full SDK re-enumeration. */
		void BeginRefresh();
		/** Serial game-thread compile-lifecycle call; publishes only a complete collection. */
		bool Refresh(bool bSkipUnchanged = false, bool bPersist = true);
		bool NeedsRefresh() const;
		/** Serial game-thread compile-lifecycle failure envelope; successful value slots stay unchanged. */
		void RecordFailedReload(const FString& Diagnostic);
		FApiCatalogSnapshot GetSnapshot() const;
		FApiCatalogReadView GetReadView() const;
		FApiQueryPage Search(const FApiQuery& Query) const;
		FApiQueryPage Search(const FApiQuery& Query, const FApiCatalogReadView& View) const;
		bool GetById(const FString& Id, FApiSymbol& OutSymbol) const;
		bool GetById(const FApiCatalogReadView& View, const FString& Id, FApiSymbol& OutSymbol) const;
		TArray<FString> ListModules() const;
		TArray<FString> ListModules(const FApiCatalogReadView& View) const;
		FString Explain(const FString& Id) const;
		FString Explain(const FApiCatalogReadView& View, const FString& Id) const;
		FApiCatalogDelta GetChanges(const FString& SinceSnapshotId) const;
		FApiCatalogDelta GetChanges(const FApiCatalogReadView& View, const FString& SinceSnapshotId) const;

		FApiCatalogIncrement GetIncrement(const FString& Cursor, bool bReset = false) const;

	private:
		void CommitSuccessfulSnapshot(FApiCatalogSnapshot&& Candidate, bool bPersist = true);
		void InitializeState();
		bool RestorePersistedState();
		bool PersistCurrentStateLocked(FString& OutFailureReason);
		FString GetPersistencePath() const;
		void RecordPersistenceDiagnostic(const FString& Diagnostic);

	#if WITH_DEV_AUTOMATION_TESTS
		friend class FApiCatalogProviderTestHarness;
		explicit FApiCatalogProvider(const FString& PersistencePathForTesting);
		bool ReloadPersistenceForTesting();
		void SetPersistenceWriteFailureForTesting(bool bShouldFail);
		void SetPersistenceMoveFailureForTesting(bool bShouldFail);
	#endif

		FApiCatalogProvider(const FString& Namespace, bool bScoped);
		FApiCatalogProvider();
		~FApiCatalogProvider();
		FApiCatalogProvider(const FApiCatalogProvider&) = delete;
		FApiCatalogProvider& operator=(const FApiCatalogProvider&) = delete;

		class FState;
		TUniquePtr<FState> State;
	};
}

// Native producers own their identity until Unregister. Values are copied; no VM pointers
// or callbacks are retained. Keys are exact AngelScript declarations, including owner.
struct FAutoBindApiMetadata
{
	FString Tier;
	FString Module;
	TArray<FString> Tags;
};

struct FAutoBindApiMetadataEntry
{
	FString Key;
	FAutoBindApiMetadata Metadata;
};

enum class EAutoBindApiMetadataResult : uint8 { Missing, Found, Conflict };

class ANGELSCRIPTAUTOBINDMCPPROVIDER_API FAutoBindApiMetadataRegistry
{
public:
	// Atomically replaces this producer's complete set. Empty sets unregister it.
	// Duplicate keys disagreeing within one set also produce Conflict.
	static void Register(const void* Producer, const TArray<FAutoBindApiMetadataEntry>& Entries);
	static void Unregister(const void* Producer);
	// Thread safe. OutMetadata is cleared for Missing/Conflict; tags are a sorted set.
	static EAutoBindApiMetadataResult Query(const FString& Key, FAutoBindApiMetadata& OutMetadata);
};

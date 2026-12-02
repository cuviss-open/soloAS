// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreFoundationInvocation.h"
#include "UObject/ObjectKey.h"

class UObject;
class UWorld;
struct FGameplayTagContainer;

namespace AngelscriptAutoBind
{
	/** The only scheduler stages. Numeric values are part of the plan contract. */
	enum class EAutoBindStage : uint16
	{
		TypeDeclaration = 100,
		TypeRelationship = 200,
		Function = 300,
		DataMember = 400,
		Finalize = 500
	};

	/** Binding kinds are deliberately one-to-one with the fixed stages. */
	enum class EAutoBindBindingKind : uint8
	{
		Unclassified,
		TypeDeclaration,
		TypeRelationship,
		Function,
		DataMember,
		Finalize
	};

	/** The source of a binding claim, ordered from strongest to weakest. */
	enum class EAutoBindSource : uint8
	{
		Manual,
		Existing,
		GeneratedDirect,
		Reflected,
		/** Compatibility spelling retained for the original P0 registry API. */
		ReflectedDispatch = Reflected
	};

	/** True for SoloAS-owned modules that are built-in targets, never AutoBind scan targets. */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool IsSoloASBuiltInModule(FName Module);

	/** Whether a plan entry represents an operation or a claim that is suppressed. */
	enum class EAutoBindDisposition : uint8
	{
		Executable,
		Suppressed,
		UnverifiableExisting,
		Curated,
		Unsupported
	};

	/** One complete, runtime-independent scheduler input entry. */
	struct FAutoBindPlanEntry
	{
		FString BindingId;
		FString RegistrationKey;
		FString Fingerprint;
		FName Module;
		/** Final AS identity copied from Generator; Adapter consumes these primitives directly. */
		FString ScriptModule;
		FString ScriptQualifiedName;
		FString ScriptSignature;
		FString AdapterKind;
		EAutoBindBindingKind Kind = EAutoBindBindingKind::Unclassified;
		EAutoBindStage Stage = EAutoBindStage::TypeDeclaration;
		TArray<FString> Requires;
		EAutoBindSource Source = EAutoBindSource::GeneratedDirect;
		EAutoBindDisposition Disposition = EAutoBindDisposition::Executable;
		bool bEnabled = true;
		bool bExecutable = true;
		FString SourceDocumentation;
		FString GeneratedCommentTagReference;
		/** Optional logical-claim grouping; it does not permit duplicate declarations. */
		FString ClaimGroup;
		/** Optional explicit source fallback reference, never an implicit duplicate. */
		FString FallbackFor;
	};

	/** A full plan and its global enable switch. */
	struct FAutoBindPlan
	{
		TArray<FAutoBindPlanEntry> Entries;
		bool bEnabled = true;
	};

	/** Pure preflight output. A failed preflight always has an empty OrderedPlan. */
	struct FAutoBindPreflightResult
	{
		bool bSuccess = false;
		TArray<FAutoBindPlanEntry> OrderedPlan;
		TArray<FString> Diagnostics;

		bool Succeeded() const { return bSuccess; }
	};

	/** Pure execution output; no Runtime rollback is implied by this result. */
	struct FAutoBindExecutionResult
	{
		bool bSuccess = false;
		bool bSkippedDisabled = false;
		bool bAlreadyExecuted = false;
		int32 ExecutedCount = 0;
		int32 CommittedCount = 0;
		FString FailureBindingId;
		bool bPartialCommit = false;
		TArray<FString> Diagnostics;
	};

	enum class EAutoBindCommitStatus : uint8
	{
		SuppressedExisting,
		Committed,
		Failed,
		FailedPartial
	};

	struct FAutoBindCommitRecord
	{
		FString BindingId;
		FString RegistrationKey;
		FString Fingerprint;
		uint64 Epoch = 0;
		EAutoBindCommitStatus Status = EAutoBindCommitStatus::Committed;
		FString Reason;
		int32 Order = INDEX_NONE;
	};

	/**
	 * Value-only identity for one generated native override entry.  The registry
	 * never stores AngelScript handles or UObject references; both are resolved
	 * for the duration of an invocation by the Adapter.
	 */
	struct FAutoBindOverrideDescriptor
	{
		/** Stable generated identity; empty is retained for legacy direct tests. */
		FString StableId;
		FString NativeClassPath;
		FString BridgeClassPath;
		FString ScriptModule;
		FString ScriptMethodName;
		FString CanonicalSignature;
		TArray<FString> ParameterDeclarations;
		FString ReturnDeclaration = TEXT("void");
		Foundation::EScriptReturnKind ReturnKind = Foundation::EScriptReturnKind::None;
		FString Provenance;
		FString Fingerprint;
		/** Curated plugin descriptors remain active independently of project selection. */
		bool bPluginOwned = false;
		uint64 Epoch = 0;

		bool IsValid() const
		{
			return !NativeClassPath.IsEmpty()
				&& !BridgeClassPath.IsEmpty()
				&& !ScriptModule.IsEmpty()
				&& !ScriptMethodName.IsEmpty()
				&& !CanonicalSignature.IsEmpty()
				&& !Provenance.IsEmpty()
				&& !Fingerprint.IsEmpty()
				&& Epoch != 0;
		}
	};

	enum class EAutoBindOverrideInvocationResult : uint8
	{
		NotExecuted,
		Executed,
		Failed,
		/** The call was rejected by an object/runtime lifecycle boundary. */
		LifecycleRejected
	};

	enum class EAutoBindOverrideRegistryState : uint8
	{
		Closed,
		Active,
		Sealed,
		Shutdown
	};

	enum class EAutoBindLifecycleReason : uint8
	{
		None,
		WorldCleanup,
		ObjectsReinstanced,
		HotReload,
		NonGameThread,
		InvalidObject,
		DestroyedObject,
		InvalidWorld,
		StaleEpoch,
		Sealed,
		Shutdown,
		InvalidEpoch,
		/** Lifecycle identity tracking reached its fixed fail-closed bound. */
		LifecycleTrackingOverflow
	};

	ANGELSCRIPTMANUALBINDCOREREGISTRY_API const TCHAR* GetAutoBindLifecycleReasonName(EAutoBindLifecycleReason Reason);

	/**
	 * The single Core-owned registry for generated C++ to AngelScript
	 * overrides.  Entries are epoch-scoped and may only be invoked by a live,
	 * non-CDO UObject on the game thread while the target module is enabled.
	 */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindOverrideRegistry final
	{
	public:
		static constexpr int32 MaxReinstancedObjects = 4096;
		static FAutoBindOverrideRegistry& Get();

		bool ActivateEpoch(uint64 Epoch);
		uint64 GetActiveEpoch() const { return ActiveEpoch; }
		EAutoBindOverrideRegistryState GetState() const { return State; }
		EAutoBindLifecycleReason GetLastLifecycleReason() const
		{
			return IsInGameThread() ? LastLifecycleReason : EAutoBindLifecycleReason::None;
		}
		bool IsSealed() const { return State == EAutoBindOverrideRegistryState::Sealed; }
		bool RegisterOverride(const FAutoBindOverrideDescriptor& Descriptor);
		/** Shared game-thread object/world lifecycle predicate for registry and generated native helpers. */
		bool IsObjectInvocationAllowed(const UObject* Object);
		/** Generated direct methods share this predicate but permit valid CDO/archetype/package assets. */
		bool IsGeneratedObjectInvocationAllowed(const UObject* Object);
		/** Generated callback gate: object lifecycle plus exact Adapter registration/current epoch closure. */
		bool IsGeneratedMethodInvocationAllowed(const FString& StableId, const UObject* Object);
		/** Generated value-only void() lane after Core materializes Adapter metadata. */
		bool IsGeneratedVirtualOverrideInvocationAllowed(const FString& StableId, const UObject* Object);
		/** Invokes one materialized generated virtual override by stable identity. */
		EAutoBindOverrideInvocationResult InvokeGeneratedVirtualOverride(
			const FString& StableId,
			UObject* Object);
		EAutoBindOverrideInvocationResult InvokeGeneratedVirtualOverride(
			const FString& StableId, UObject* Object,
			const TArray<Foundation::FScriptReferenceArgument>& Arguments,
			const Foundation::FScriptReturnStorage& Return = {});
		/** UE-AS fork 5.7 Editor-only fixed UInputTrigger enum-return route. */
		bool TryInvokeInputTriggerSupportedEventsOverride(const UObject* Object, uint8& OutValue);
		bool IsActiveEpoch(uint64 Epoch) const
		{
			return Epoch != 0
				&& State == EAutoBindOverrideRegistryState::Active
				&& ActiveEpoch == Epoch;
		}
		/** Records one world cleanup without sealing unrelated live worlds. */
		bool MarkWorldCleaned(UWorld* World);
		/** Records only old identities from an object reinstancing map. */
		bool MarkObjectsReinstanced(const TMap<UObject*, UObject*>& Objects);
		EAutoBindOverrideInvocationResult InvokeOverride(
			const FAutoBindOverrideDescriptor& Descriptor,
			UObject* Object);
		EAutoBindOverrideInvocationResult InvokeOverride(
			const FAutoBindOverrideDescriptor& Descriptor, UObject* Object,
			const TArray<Foundation::FScriptReferenceArgument>& Arguments,
			const Foundation::FScriptReturnStorage& Return = {});
		/** Typed GameplayTags out-reference path; output is committed only on AS success. */
		EAutoBindOverrideInvocationResult InvokeGameplayTagAssetInterfaceOverride(
			const FAutoBindOverrideDescriptor& Descriptor,
			const UObject* Object,
			FGameplayTagContainer& OutTags,
			FString& OutDiagnostic);
		bool TryInvokeOverride(
			const FAutoBindOverrideDescriptor& Descriptor,
			UObject* Object)
		{
			return InvokeOverride(Descriptor, Object) == EAutoBindOverrideInvocationResult::Executed;
		}
		/** Seals only an explicit global lifecycle boundary; world cleanup uses UWorld state, while reinstance events record object identities. */
		bool SealForLifecycleEvent(EAutoBindLifecycleReason Reason);
		void BeginShutdown();
		/** Binds Adapter's pending value-only descriptors to the active epoch. */
		bool MaterializeSubmittedGeneratedVirtualOverrides(uint64 Epoch);
		bool IsShuttingDown() const { return bShuttingDown; }
		const TArray<FString>& GetDiagnostics() const
		{
			static const TArray<FString> EmptyDiagnostics;
			return IsInGameThread() ? Diagnostics : EmptyDiagnostics;
		}
		#if WITH_DEV_AUTOMATION_TESTS
		void ResetForTesting();
		TFunction<void()> PreserveStateForTesting();
		int32 GetReinstancedObjectCountForTesting() const
		{
			return IsInGameThread() ? ReinstancedObjects.Num() : 0;
		}
		bool IsLifecycleTrackingOverflowedForTesting() const
		{
			return IsInGameThread() && bLifecycleTrackingOverflow;
		}
		/** Deterministic guard seam used when a real recursive AS fixture is unavailable. */
		using FGenericVoidOverrideTestCallback = TFunction<EAutoBindOverrideInvocationResult()>;
		EAutoBindOverrideInvocationResult RunGenericVoidOverrideRecursionGuardForTesting(
			FGenericVoidOverrideTestCallback Callback);
		/** Exercises the production P4d Core recursion guard with a pure C++ callback. */
		using FInputTriggerSupportedEventsTestCallback = TFunction<bool(uint8&, FString&)>;
		bool ExerciseInputTriggerSupportedEventsCoreProductionRouteForTesting(
			FInputTriggerSupportedEventsTestCallback Callback,
			uint8& OutValue,
			FString& OutDiagnostic);
		#endif

	private:
		FAutoBindOverrideRegistry() = default;
		FAutoBindOverrideRegistry(const FAutoBindOverrideRegistry&) = delete;
		FAutoBindOverrideRegistry& operator=(const FAutoBindOverrideRegistry&) = delete;

		FString MakeKey(const FAutoBindOverrideDescriptor& Descriptor) const;
		const FAutoBindOverrideDescriptor* FindGeneratedVirtualOverride(const FString& StableId) const;
		void AddDiagnostic(FString Diagnostic);
		bool RunInputTriggerSupportedEventsCoreRecursionGuard(
			TFunctionRef<bool(uint8&, FString&)> Callback,
			uint8& OutValue,
			FString& OutDiagnostic);

		uint64 ActiveEpoch = 0;
		uint64 LastEpoch = 0;
		bool bShuttingDown = false;
		EAutoBindOverrideRegistryState State = EAutoBindOverrideRegistryState::Closed;
		EAutoBindLifecycleReason LastLifecycleReason = EAutoBindLifecycleReason::None;
		TMap<FString, FAutoBindOverrideDescriptor> Overrides;
		TArray<FString> Diagnostics;
		TSet<FObjectKey> ReinstancedObjects;
		bool bLifecycleTrackingOverflow = false;
		bool bInputTriggerEventsInvocationActive = false;
	};

	/** Fixed P4d bridge entry; all rejected paths leave OutValue as Instant (1). */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool TryInvokeInputTriggerSupportedEventsOverride(
		const UObject* Object,
		uint8& OutValue);
	/** Validates a single generated-comment tag without involving any Runtime API. */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool IsValidPlanCommentTag(const FString& Tag);

	/** The only side effect boundary used by the scheduler. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API IAutoBindRegistrationSink
	{
	public:
		virtual ~IAutoBindRegistrationSink() = default;
		virtual bool Register(const FAutoBindPlanEntry& Entry, uint64 Epoch) = 0;
	};

	/** A deterministic in-memory sink for contract tests and development tooling. */
	struct FAutoBindMockRegistrationCall
	{
		FString BindingId;
		uint64 Epoch = 0;
	};

	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindMockRegistrationSink final
		: public IAutoBindRegistrationSink
	{
	public:
		bool Register(const FAutoBindPlanEntry& Entry, uint64 Epoch) override;
		void Reset();
		void SetAcceptRegistrations(bool bAccept) { if (IsInGameThread()) { bAcceptRegistrations = bAccept; } }
		void SetFailureIndex(int32 InFailureIndex) { if (IsInGameThread()) { FailureIndex = InFailureIndex; } }
		int32 GetCallCount() const { return Calls.Num(); }
		const TArray<FAutoBindMockRegistrationCall>& GetCalls() const { return Calls; }

	private:
		bool bAcceptRegistrations = true;
		int32 FailureIndex = INDEX_NONE;
		TArray<FAutoBindMockRegistrationCall> Calls;
	};

	/** Pure full-plan preflight and epoch-idempotent execution. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindScheduler final
	{
	public:
		FAutoBindPreflightResult Preflight(const FAutoBindPlan& Plan) const;
		FAutoBindExecutionResult Execute(
			const FAutoBindPlan& Plan,
			IAutoBindRegistrationSink& Sink,
			uint64 Epoch
		);
		void ResetEpochsForTesting();

	private:
		/** First complete result per epoch; an in-flight failure placeholder is inserted before sink calls. */
		TMap<uint64, FAutoBindExecutionResult> EpochResults;
	};

	enum class EAutoBindPlanState : uint8
	{
		Collecting,
		Frozen,
		Running,
		Succeeded,
		Failed
	};

	/** Owns all generated shard claims until the single Adapter callback freezes them. */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindPlanRegistry final
	{
	public:
		static FAutoBindPlanRegistry& Get();
		bool SubmitPlanEntries(const TArray<FAutoBindPlanEntry>& Entries);
		bool Freeze();
		bool IsFrozen() const { return State != EAutoBindPlanState::Collecting; }
		EAutoBindPlanState GetState() const { return State; }
		const TArray<FAutoBindPlanEntry>& GetSnapshot() const { return Snapshot; }
		const TArray<FString>& GetDiagnostics() const { return Diagnostics; }
		const TArray<FAutoBindCommitRecord>& GetCommitRecords() const { return CommitRecords; }
		void AddDiagnostic(FString Diagnostic);
		void RecordCommit(const FAutoBindPlanEntry& Entry, uint64 Epoch, EAutoBindCommitStatus Status, FString Reason, int32 Order);
		void SetState(EAutoBindPlanState InState) { if (IsInGameThread()) { State = InState; } }
		void ResetForTesting();

	private:
		FAutoBindPlanRegistry() = default;
		EAutoBindPlanState State = EAutoBindPlanState::Collecting;
		TArray<FAutoBindPlanEntry> Snapshot;
		TArray<FString> Diagnostics;
		TArray<FAutoBindCommitRecord> CommitRecords;
	};

	/** Invoked by Adapter's removable Runtime PreCompile callback after generated shards submit. */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool ExecuteRegisteredAutoBindPlan(uint64 Epoch);

#if WITH_EDITOR && !IS_MONOLITHIC
	/** Editor producer runs inside the existing epoch, after static/existing claims.
	 * The callable owns its VM-referenced plans until Core unloads after the VM.
	 */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool InstallEditorGeneratedBackend(TFunction<bool(uint64)> Backend);
#endif

	/** Per-target-module policy. Direct permits reflection as a runtime fallback. */
	enum class EAutoBindModuleMode : uint8
	{
		Off,
		Direct,
		ReflectedOnly
	};

	/** A portable identity for one candidate binding. */
	struct FAutoBindRecord
	{
		FName Module;
		FName Symbol;
		EAutoBindSource Source = EAutoBindSource::ReflectedDispatch;
		uint64 Generation = 0;
	};

	/** A diagnostic emitted for every accepted or suppressed claim. */
	struct FAutoBindDiagnostic
	{
		FName Module;
		FName Symbol;
		EAutoBindSource CandidateSource = EAutoBindSource::ReflectedDispatch;
		EAutoBindSource ExistingSource = EAutoBindSource::ReflectedDispatch;
		bool bAccepted = false;
		FString Reason;
	};

	/** Match the generated manifest supportVersion. Generated CPP must static_assert this value. */
	inline constexpr uint32 ProjectBindingsSupportVersion = 1;

	/**
	 * Call once from the Runtime project module Startup, before any binding claims.
	 * Embed the validated project selection/config and AutoBindModules.ini bytes;
	 * no developer INI file is required in cooked builds. Failure leaves config Off.
	 * Editor output uses the same config and existing PlanRegistry/Adapter intake.
	 */
	ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool RegisterProjectBindings(uint32 SupportVersion,
		const FString& ProjectConfigText, const FString& ModuleListText, FString& OutReason);

	struct FAutoBindParsedConfig;

	/**
	 * Owns configuration and conservative conflict suppression for this plugin.
	 *
	 * The source order describes claims recorded by this plugin; it is not a
	 * proof of where an existing Runtime binding originated.
	 */
	class ANGELSCRIPTMANUALBINDCOREREGISTRY_API FAutoBindRegistry final
	{
	public:
		static FAutoBindRegistry& Get();

		/** Loads the plugin branch from AngelscriptAutoBind's own Config directory. */
		void LoadConfig();
		bool LoadConfig(const FString& IniFilename);
		bool LoadConfigTextForTesting(const FString& ConfigText);
		#if WITH_DEV_AUTOMATION_TESTS
		/** Loads a complete plugin baseline followed by a strict partial project overlay. */
		bool LoadConfigLayersForTesting(const FString& PluginConfigText, const FString& ProjectConfigText);
		#endif

		bool IsEnabled() const { return bEnableAutoBind; }
		bool HasAnyDirectModule() const;
		EAutoBindModuleMode GetModuleMode(FName Module) const;
		const FString& GetGeneratedCommentTag() const { return GeneratedCommentTag; }

		/**
		 * Records a claim if policy allows it. Rejected claims do not mutate the
		 * records map, which keeps the disabled path free of registration effects.
		 */
		bool TryRegister(FName Module, FName Symbol, EAutoBindSource Source);
		/** Roll back only the exact failed claim, restoring any superseded producer. */
		bool RejectRegistration(const FAutoBindRecord& Claim, const TOptional<FAutoBindRecord>& Previous);

		const FAutoBindRecord* Find(FName Module, FName Symbol) const;
		int32 GetRegistrationCount() const { return Records.Num(); }
		const TArray<FAutoBindDiagnostic>& GetDiagnostics() const { return Diagnostics; }
		const FAutoBindDiagnostic& GetLastDiagnostic() const { return LastDiagnostic; }

		/** Test-only controls used by product automation tests. */
		#if WITH_DEV_AUTOMATION_TESTS
		void ResetForTesting();
		TFunction<void()> PreserveStateForTesting();
		void SetEnabledForTesting(bool bEnabled);
		void SetModuleModeForTesting(FName Module, EAutoBindModuleMode Mode);
		#endif

		static int32 GetSourcePriority(EAutoBindSource Source);
		static const TCHAR* GetSourceName(EAutoBindSource Source);
		static const TCHAR* GetModuleModeName(EAutoBindModuleMode Mode);

	private:
		friend ANGELSCRIPTMANUALBINDCOREREGISTRY_API bool RegisterProjectBindings(uint32, const FString&, const FString&, FString&);
		FAutoBindRegistry() = default;
		FAutoBindRegistry(const FAutoBindRegistry&) = delete;
		FAutoBindRegistry& operator=(const FAutoBindRegistry&) = delete;

		void ResetConfiguration();
		bool ApplyParsedConfig(const FAutoBindParsedConfig& Parsed, bool bOverlay, const FString& SourceDescription);
		bool IsSourceAllowed(FName Module, EAutoBindSource Source, FString& OutReason) const;
		void AddDiagnostic(
			FName Module,
			FName Symbol,
			EAutoBindSource CandidateSource,
			EAutoBindSource ExistingSource,
			bool bAccepted,
			FString Reason
		);

		bool bEnableAutoBind = false;
		FString GeneratedCommentTag;
		TMap<FName, bool> ModuleEnabled;
		TMap<FName, EAutoBindModuleMode> ModuleModes;
		TMap<FString, FAutoBindRecord> Records;
		TArray<FAutoBindDiagnostic> Diagnostics;
		FAutoBindDiagnostic LastDiagnostic;
		uint64 NextGeneration = 1;
	};
}

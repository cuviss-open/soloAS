// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#pragma once

#include "CoreMinimal.h"
#include "AngelscriptManualBindCoreFoundationInvocation.h"
#include "UObject/WeakObjectPtr.h"

class UObject;
class UScriptStruct;
struct FGameplayTagContainer;

namespace AngelscriptAutoBind::Foundation
{
	class FScriptSharedPointer;
}

namespace AngelscriptAutoBind
{
	/**
	 * Native callback shape for generated value-returning methods.  The Adapter
	 * stores only this function pointer; it never stores the UObject supplied at
	 * invocation time.
	 */
	using FGeneratedMethodCallback = Foundation::FScriptSharedPointer(*)(UObject*);
	/** Synchronous borrowed UObject callback. The returned object is never retained or owned. */
	using FGeneratedBorrowedObjectCallback = const UObject*(*)(const UObject*);

	enum class EGeneratedMethodCallbackKind : uint8
	{
		SharedPointer,
		BorrowedObject
	};

	/** Runtime-neutral intake record for one generated native method. */
	struct FGeneratedMethodDescriptor
	{
		FString StableId;
		FString ScriptClass;
		FString ScriptDeclaration;
		uint64 Epoch = 0;
		EGeneratedMethodCallbackKind CallbackKind = EGeneratedMethodCallbackKind::SharedPointer;
		FGeneratedMethodCallback Callback = nullptr;
		FGeneratedBorrowedObjectCallback BorrowedObjectCallback = nullptr;
	};

	/**
	 * Runtime-neutral identity for one generated virtual override signature.
	 *
	 * Unlike FGeneratedMethodDescriptor, this lane carries no native callback.
	 * The descriptor is submitted before PreCompile and receives its epoch only
	 * when Core materializes the pending snapshot at that boundary.
	 */
	struct FGeneratedVirtualOverrideDescriptor
	{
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

		bool IsValid() const
		{
			return !StableId.IsEmpty()
				&& !NativeClassPath.IsEmpty()
				&& !BridgeClassPath.IsEmpty()
				&& !ScriptModule.IsEmpty()
				&& !ScriptMethodName.IsEmpty()
				&& CanonicalSignature == Foundation::MakeSignature(ReturnDeclaration, ParameterDeclarations)
				&& !ParameterDeclarations.ContainsByPredicate([](const FString& P)
				{
					return !Foundation::IsReferenceDeclaration(P)
						&& P != TEXT("float") && P != TEXT("bool");
				})
				&& !Provenance.IsEmpty()
				&& !Fingerprint.IsEmpty();
		}
	};

	/** Runtime-neutral intake record for one generated reflected value type. */
	struct FGeneratedValueTypeDescriptor
	{
		FString StableId;
		/** The exact AngelScript value declaration/name to install. */
		FString ScriptName;
		/** Weak borrowed reflection identity; the descriptor does not keep Unreal objects alive. */
		TWeakObjectPtr<UScriptStruct> ScriptStruct;
		/** Must agree with STRUCT_IsPlainOldData; Adapter never trusts a false claim. */
		bool bReflectionIsPOD = false;
	};

	enum class EAdapterBindingKind : uint8
	{
		TypeEvidence,
		GameplayTagsMethod,
		AssetRegistryMethod,
		EnhancedInputMethod
	};

	enum class EAdapterProbeState : uint8
	{
		Missing,
		ExactExisting,
		UnknownOwner,
		InvalidRequest,
		Unsupported
	};

	enum class EAdapterCallbackState : uint8
	{
		Uninstalled,
		Installed,
		Running,
		Succeeded,
		Failed
	};

	/** Runtime-neutral request; it intentionally exposes no Core or Runtime types. */
	struct FAdapterBindingRequest
	{
		FString BindingId;
		FString RegistrationKey;
		FString Fingerprint;
		FString ScriptModule;
		FString ScriptQualifiedName;
		FString ScriptSignature;
		EAdapterBindingKind Kind = EAdapterBindingKind::GameplayTagsMethod;
		bool bTypeEvidence = false;
	};

	struct FAdapterProbeResult
	{
		EAdapterProbeState State = EAdapterProbeState::InvalidRequest;
		FString Reason;
	};

	using FAutoBindExecutionCallback = TFunction<bool(uint64)>;

	struct FAdapterOverrideInvocationRequest;
	enum class EAdapterOverrideInvocationResult : uint8;

	/** Typed functions owned by a selected project module. Registered before precompile. */
	struct FProjectAdapterProvider
	{
		FAdapterProbeResult (*Probe)(const FAdapterBindingRequest&) = nullptr;
		bool (*Commit)(const FAdapterBindingRequest&, uint64, FString&) = nullptr;
		const TMap<FString, FString>& (*Provenance)() = nullptr;
		bool (*RecordGenerated)(const FString&, int32) = nullptr;
		void (*ResetOutReference)(void*) = nullptr;
		EAdapterOverrideInvocationResult (*InvokeOutReference)(const FAdapterOverrideInvocationRequest&, const UObject*, void*, FString&) = nullptr;
	};
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RegisterProjectAdapterProvider(FName Module, const FProjectAdapterProvider& Provider);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API void UnregisterProjectAdapterProvider(FName Module);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ResetProjectOutReference(FName Module, void* Output);

	/** Capabilities exposed by the public binding adapter for this build. */
	struct FAdapterCapabilities
	{
		bool bReflectedDispatch = false;
		bool bGeneratedDirect = false;
	};

	/** Result of checking a reflected function without registering anything. */
	struct FReflectedFunctionProbe
	{
		bool bSupported = false;
	};

	enum class EAdapterOverrideInvocationResult : uint8
	{
		NotExecuted,
		Executed,
		Failed,
		LifecycleRejected
	};

	/** Runtime-neutral, value-only request for one generated override call. */
	struct FAdapterOverrideInvocationRequest
	{
		FString StableId;
		FString NativeClassPath;
		FString BridgeClassPath;
		FString ScriptModule;
		FString ScriptMethodName;
		FString CanonicalSignature;
		TArray<FString> ParameterDeclarations;
		FString ReturnDeclaration = TEXT("void");
		Foundation::EScriptReturnKind ReturnKind = Foundation::EScriptReturnKind::None;
		TArray<Foundation::FScriptReferenceArgument> Arguments;
		Foundation::FScriptReturnStorage Return;
		FString Provenance;
		FString Fingerprint;
		uint64 Epoch = 0;
		UObject* Object = nullptr;
	};

	/**
	 * A narrow, typed capability supplied by the manual Foundation layer.  The
	 * dependency key is stable and is safe for generated plans to reference;
	 * the reason is intentionally human-readable for diagnostics and MCP.
	 */
	struct FFoundationCapability
	{
		FString DependencyKey;
		FString Family;
		bool bRegistered = false;
		bool bScriptUsable = false;
		bool bScriptCallback = false;
		FString Reason;
		bool bValueUsable = false;
		bool bNativeInvokeUsable = false;
		bool bScriptCallbackAvailable = false;
		FString ScriptName;
		FString CanonicalSignature;
		FString Fingerprint;
		FString Origin;
		FString OwnerModule;
		uint64 RegisteredEpoch = 0;
		FString CollisionDecision;
	};

	/**
	 * Returns the intentionally small capability surface used by the other modules.
	 * This query has no registration or other runtime side effect.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API FAdapterCapabilities GetAdapterCapabilities();

	/**
	 * Checks a reflected function supplied by the caller as an opaque pointer.
	 * The pointer is owned by the caller and is never retained by this module.
	 * Unsupported opaque probes fail closed; GameplayTags typed probes use the
	 * public Angelscript manager seam inside the Adapter implementation.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API FReflectedFunctionProbe ProbeReflectedFunction(
		const void* NativeFunction
	);

	/**
	 * Resolves and invokes an override for the duration of this call. No
	 * AngelScript function or UObject is retained by the Adapter.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API EAdapterOverrideInvocationResult InvokeOverride(
		const FAdapterOverrideInvocationRequest& Request
	);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool TryInvokeOverride(
		const FAdapterOverrideInvocationRequest& Request
	);
	/** UE-AS fork 5.7 Editor-only fixed UInputTrigger enum-return route; no generic enum dispatch. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool InvokeInputTriggerSupportedEventsOverride(
		const UObject* Object,
		uint64 ExpectedEpoch,
		uint8& OutValue,
		FString& OutDiagnostic);
	/** Typed, borrowed call seam for IGameplayTagAssetInterface's C++-only override. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API EAdapterOverrideInvocationResult
		InvokeGameplayTagAssetInterfaceOverride(
			const FAdapterOverrideInvocationRequest& Request,
			const UObject* Object,
			FGameplayTagContainer& OutTags,
			FString& OutDiagnostic);

	/** Returns a Foundation capability snapshot; off-thread callers receive an empty snapshot. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API TArray<FFoundationCapability> GetFoundationCapabilities();

	/**
	 * Supplies the Core-parsed global enable decision before the Runtime bind
	 * lane executes. Foundation owns the state; missing configuration fails closed.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API void ConfigureFoundationBindingEnabled(bool bEnabled);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool IsFoundationBindingEnabled();

	/**
	 * Registers the Foundation value classes through the public
	 * FAngelscriptBinds entry point.  Registration is idempotent for a process.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RegisterFoundationBindings();

	/** Every compilation attempt advances the epoch, including failures; recreate stale values after failure. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool InstallAutoBindExecutionCallback(FAutoBindExecutionCallback Callback);
	/** Returns the next non-zero epoch that a generated descriptor may bind to. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API uint64 GetNextGeneratedMethodEpoch();
	/**
	 * Checks exact generated descriptor registration and Foundation epoch
	 * closure. Core supplies its active epoch separately, keeping this Adapter
	 * independent from Core while making uninstall fail closed.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool IsGeneratedMethodRegisteredForEpoch(
		const FString& StableId, uint64 Epoch);
	/** Removes the PreCompile callback and clears its callable state. Game-thread-only and idempotent. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool UninstallAutoBindExecutionCallback();
	/** Raw callback invoked after the Foundation binding pass has finalized inside the PreCompile callback. */
	using FPostFoundationPassCallback = void (*)();
	/**
	 * Registers a callback to run at the end of a successful Adapter PreCompile
	 * pass, after the Foundation binding pass has finalized. The Runtime
	 * PreCompile multicast broadcasts in reverse registration order, so a
	 * listener registered from a later-loading module would otherwise run
	 * before the Foundation pass. Game-thread-only.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RegisterPostFoundationPassCallback(FPostFoundationPassCallback Callback);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool UnregisterPostFoundationPassCallback(FPostFoundationPassCallback Callback);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool ExecuteInstalledAutoBindCallback(uint64 Epoch);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API EAdapterCallbackState GetAutoBindCallbackState();
	ANGELSCRIPTMANUALBINDCOREADAPTER_API int32 GetAutoBindCallbackExecutionCount();
	ANGELSCRIPTMANUALBINDCOREADAPTER_API const TArray<FString>& GetAutoBindCallbackDiagnostics();

	ANGELSCRIPTMANUALBINDCOREADAPTER_API FAdapterProbeResult ProbeAutoBindRequest(const FAdapterBindingRequest& Request);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RegisterAutoBindRequest(const FAdapterBindingRequest& Request, uint64 Epoch, FString& OutReason);
	/**
	 * Accepts a generated method descriptor without touching the Runtime bind
	 * database.  Registration is deferred until the installed Core callback has
	 * completed successfully for the current epoch.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool SubmitGeneratedMethodDescriptor(
		const FGeneratedMethodDescriptor& Descriptor,
		FString& OutReason);
	/** Submits a value-only generated virtual override before the next PreCompile. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool SubmitGeneratedVirtualOverrideDescriptor(
		const FGeneratedVirtualOverrideDescriptor& Descriptor,
		FString& OutReason);
	/** Returns the pending virtual override snapshot; no Runtime handles are retained. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API const TArray<FGeneratedVirtualOverrideDescriptor>&
		GetSubmittedGeneratedVirtualOverrideDescriptors();
	/**
	 * Accepts a generated reflected value type before Runtime execution. The
	 * Adapter owns descriptor intake and hands each entry to Foundation before
	 * the Foundation pass is finalized; Foundation exclusively owns Runtime
	 * value-type registration.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool SubmitGeneratedValueTypeDescriptor(
		const FGeneratedValueTypeDescriptor& Descriptor,
		FString& OutReason);
	/**
	 * Stable process-lifetime provenance owned by Adapter.  Registration and
	 * normal reads are game-thread-only; a non-game-thread read returns an empty
	 * immutable snapshot and never rebuilds or mutates the returned reference.
	 */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API const TMap<FString, FString>& GetAutoBindProvenanceLedger();
	/** Conditional registrations skipped by native name/signature guards in this binding pass. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API void RecordGeneratedBindingSkip(const TCHAR* Id, const TCHAR* Reason);
	ANGELSCRIPTMANUALBINDCOREADAPTER_API const TMap<FString, FString>& GetGeneratedBindingSkips();
	/** Records an exact GameplayTags method after its generated direct registration succeeds. */
	ANGELSCRIPTMANUALBINDCOREADAPTER_API bool RecordGameplayTagsGeneratedDirectProvenance(
		const FString& ScriptQualifiedName, int32 FunctionId);
}

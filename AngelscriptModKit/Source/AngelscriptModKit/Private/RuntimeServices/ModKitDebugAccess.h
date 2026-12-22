// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
                                                                       
// The policy is enforced in game processes only (packaged game, or the editor binary started with -game).
// The editor is unrestricted by default (the policy is not registered there); a project can set
// bEnforceInEditor to enforce the same policy in the editor too. Commandlets are never restricted.

#pragma once

#include "CoreMinimal.h"
#include "AngelscriptCoreExtensionPoints.h"
#include "UObject/Object.h"
#include "ModKitDebugAccess.generated.h"

USTRUCT()
struct FModKitDebugAccessRule
{
	GENERATED_BODY()

	/** Exact Angelscript module name, for example FeatureMods.MyMod.Script.Actor. */
	UPROPERTY(EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	FString ModuleName;

	/** Exact project-relative script source identity, normalized with '/'. */
	UPROPERTY(EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	FString SourceIdentity;

	/** Exact operation tokens from FAngelscriptModdingDebugMessageAccessGate; "debug-database" also covers the asset list. */
	UPROPERTY(EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FString> AllowedOperations;
};

UCLASS(Config = Engine, DefaultConfig)
class UModKitDebugAccessSettings : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Also enforce this policy in the editor (default false: the editor is unrestricted). Set it when the editor is
	 * handed to external partners or mod authors and internal scripts must not be inspected through the debugger.
	 * Read at startup. Commandlets are never restricted.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	bool bEnforceInEditor = false;

	/**
	 * Exact per-module, per-source rules for script-scope operations. A rule that matches a module and source
	 * decides on its own; the trust-category lists below apply only to modules without a matching rule.
	 * Empty is deny-all in game processes (packaged game, or the editor binary started with -game).
	 * No wildcard identities are supported.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FModKitDebugAccessRule> DebugAccessRules;

	/**
	 * Script-scope operations for modules owned by built-in FeatureMods, and for project scripts that belong to
	 * no FeatureMod. Same operation tokens as AllowedOperations. Empty is deny-all.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FString> BuiltInModOperations;

	/** Script-scope operations for modules owned by officially signed external FeatureMods. Empty is deny-all. */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FString> OfficialModOperations;

	/** Script-scope operations for modules owned by player (unsigned, host-approved) FeatureMods. Empty is deny-all. */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FString> PlayerModOperations;

	/** Operations explicitly permitted for global protocol messages. The asset list needs "debug-database" here and in NativeAllowedOperations. */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FString> GlobalAllowedOperations;

	/** Operations explicitly permitted for native debug data. The asset list needs "debug-database" here and in GlobalAllowedOperations. */
	UPROPERTY(Config, EditAnywhere, Category = "AngelscriptModKit|Debug Access")
	TArray<FString> NativeAllowedOperations;
};

class FModKitDebugAccess
{
public:
	/**
	 * Registers the policy with the core when this process is a game process, or the editor with
	 * UModKitDebugAccessSettings::bEnforceInEditor set; does nothing otherwise and in commandlets. The decision uses the
	 * runtime GIsEditor and IsRunningCommandlet(), not WITH_EDITOR: the editor binary started with -game compiles with
	 * WITH_EDITOR but is a game process. The commandlet exemption exists only where commandlets exist (WITH_EDITOR):
	 * a game build must not be exempted by a command line that names a commandlet.
	 */
	static void Startup();
	/** The body of Startup() with the process environment passed in. Returns whether a policy is registered afterwards. */
	static bool StartupFor(bool bIsEditor, bool bIsCommandlet, bool bEnforceInEditor);
	static void Shutdown();
	/**
	 * The policy decision for one view. Returns false while no policy is registered (the editor without bEnforceInEditor,
	 * and commandlets): the core then never consults this provider and lets every request through.
	 */
	static ANGELSCRIPTMODKIT_API bool IsAllowed(const AngelscriptCoreExtensionPoints::FDebugAccessView& Context);
	static bool IsRetained();
	/**
	 * The Startup decision as a pure function: a commandlet is never restricted; a game process always is;
	 * the editor only when bEnforceInEditor is set.
	 */
	static bool ShouldEnforce(bool bIsEditor, bool bIsCommandlet, bool bEnforceInEditor);
#if WITH_DEV_AUTOMATION_TESTS
	struct FTrustOperations
	{
		TArray<FString> BuiltIn;
		TArray<FString> Official;
		TArray<FString> Player;
	};
	/**
	 * Registers a policy explicitly, bypassing the editor/commandlet decision, so editor tests can exercise game behaviour.
	 * Returns false when the core refuses a provider: a debug server is running, or the core is closed. The core closes
	 * permanently once a debug server that ran under an enabled policy is destroyed, so only one such server lifetime fits
	 * in a process, and a test must not count on registering again after another test used a protocol endpoint.
	 */
	static bool ConfigureForTest(const TArray<FModKitDebugAccessRule>& Rules,
		const TArray<FString>& GlobalOperations, const TArray<FString>& NativeOperations,
		const FTrustOperations& Trust = FTrustOperations());
	/** The decision a policy with this configuration makes for a view. Registers nothing, so it works in any process state. */
	static bool AllowsForTest(const TArray<FModKitDebugAccessRule>& Rules,
		const TArray<FString>& GlobalOperations, const TArray<FString>& NativeOperations,
		const FTrustOperations& Trust, const AngelscriptCoreExtensionPoints::FDebugAccessView& View);
	static bool DenyGlobalOperationForTest(const FString& Operation);
	static bool DenyNativeOperationForTest(const FString& Operation);
	static AngelscriptCoreExtensionPoints::ERemoveResult RevokeForTest();
#endif
};

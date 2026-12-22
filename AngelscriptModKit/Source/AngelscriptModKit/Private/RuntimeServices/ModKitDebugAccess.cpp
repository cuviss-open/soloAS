// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "RuntimeServices/ModKitDebugAccess.h"

#include "FeatureMods/ModKitCompilationManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"

namespace
{
	using namespace AngelscriptCoreExtensionPoints;
	FDelegateHandle DebugAccessHandle;
	FDelegateHandle DebugAccessPreExitHandle;

	struct FDebugPolicy
	{
		TArray<FModKitDebugAccessRule> Rules;
		TArray<FString> GlobalOperations;
		TArray<FString> NativeOperations;
		// Script-scope operations by trust category, used only for modules without a matching rule.
		TArray<FString> BuiltInOperations;
		TArray<FString> OfficialOperations;
		TArray<FString> PlayerOperations;
		// Resolves the trust category of the module in a view at decision time. Unset or false means deny.
		TFunction<bool(const FDebugAccessView&, EModKitModTrust&)> ResolveTrust;
	};
	TSharedPtr<const FDebugPolicy, ESPMode::ThreadSafe> DebugAccessPolicy;
#if WITH_DEV_AUTOMATION_TESTS
	TWeakPtr<FDebugPolicy, ESPMode::ThreadSafe> FixturePolicy;
	bool bCaptureFixturePolicy = false;
#endif

	// Canonical source identity: '/' separators, relative to the project directory. The core hands over the absolute
	// section name of a script while rules are written project-relative, so registration (rules) and decision (views)
	// both go through this function. A plain relative identity is already project-relative and is kept as is; a path
	// relative to the executable (leading ./ or ../) is resolved first.
	FString NormalizeSourceIdentity(FString Source)
	{
		Source.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (!FPaths::IsRelative(Source) || Source.StartsWith(TEXT("./")) || Source.StartsWith(TEXT("../")))
		{
			Source = FPaths::ConvertRelativePathToFull(Source);
			static const FString ProjectPrefix = []
			{
				FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
				Directory.ReplaceInline(TEXT("\\"), TEXT("/"));
				if (!Directory.EndsWith(TEXT("/"))) Directory += TEXT("/");
				return Directory;
			}();
#if PLATFORM_WINDOWS
			const ESearchCase::Type PathCase = ESearchCase::IgnoreCase;
#else
			const ESearchCase::Type PathCase = ESearchCase::CaseSensitive;
#endif
			if (Source.StartsWith(ProjectPrefix, PathCase)) Source.RightChopInline(ProjectPrefix.Len());
		}
		FPaths::NormalizeFilename(Source);
		while (Source.StartsWith(TEXT("/"))) Source.RightChopInline(1);
		return Source;
	}

	const TCHAR* OperationToken(EDebugAccessOperation Operation)
	{
		switch (Operation)
		{
		case EDebugAccessOperation::StartDebugging: case EDebugAccessOperation::StopDebugging:
		case EDebugAccessOperation::Disconnect: case EDebugAccessOperation::StopPIE:
		case EDebugAccessOperation::BreakOptions: case EDebugAccessOperation::RequestBreakFilters:
		case EDebugAccessOperation::BreakFilters: case EDebugAccessOperation::PingAlive:
		case EDebugAccessOperation::DebugServerVersion: return TEXT("session");
		case EDebugAccessOperation::SetBreakpoint: case EDebugAccessOperation::ClearBreakpoints:
		case EDebugAccessOperation::SetDataBreakpoints: case EDebugAccessOperation::ClearDataBreakpoints:
			return TEXT("breakpoint");
		case EDebugAccessOperation::Pause: case EDebugAccessOperation::Continue:
		case EDebugAccessOperation::StepOver: case EDebugAccessOperation::StepIn:
		case EDebugAccessOperation::StepOut: case EDebugAccessOperation::EngineBreak:
		case EDebugAccessOperation::HasStopped: case EDebugAccessOperation::HasContinued:
			return TEXT("execution-control");
		case EDebugAccessOperation::RequestCallStack: case EDebugAccessOperation::CallStack:
			return TEXT("callstack");
		case EDebugAccessOperation::RequestVariables: case EDebugAccessOperation::Variables:
		case EDebugAccessOperation::Value: case EDebugAccessOperation::Member:
		case EDebugAccessOperation::Scope: case EDebugAccessOperation::Getter:
			return TEXT("variables");
		case EDebugAccessOperation::RequestEvaluate: case EDebugAccessOperation::Evaluate:
			return TEXT("evaluation");
		case EDebugAccessOperation::GoToDefinition: return TEXT("source");
		case EDebugAccessOperation::RequestDebugDatabase: case EDebugAccessOperation::DebugDatabase:
		case EDebugAccessOperation::DebugDatabaseFinished: case EDebugAccessOperation::DebugDatabaseSettings:
		case EDebugAccessOperation::AssetDatabaseInit: case EDebugAccessOperation::AssetDatabase:
		case EDebugAccessOperation::AssetDatabaseFinished:
			return TEXT("debug-database");
		default: return nullptr;
		}
	}

	// A configured token that no operation maps to can never grant anything; it is almost always a typo.
	bool IsKnownOperationToken(const FString& Token)
	{
		for (int32 Index = 0; Index < int32(EDebugAccessOperation::Count); ++Index)
		{
			const TCHAR* Known = OperationToken(EDebugAccessOperation(Index));
			if (Known && Token == Known) return true;
		}
		return false;
	}

	void WarnUnknownTokens(const TCHAR* Where, const TArray<FString>& Tokens)
	{
		for (const FString& Token : Tokens)
			if (!IsKnownOperationToken(Token))
				UE_LOG(LogAngelscriptModKit, Warning,
					TEXT("ModKit debug access: unknown operation token '%s' in %s grants nothing"), *Token, Where);
	}

	bool AllowsByTrust(const FDebugPolicy& Snapshot, const FDebugAccessView& View, const TCHAR* Token)
	{
		// Look the module up only when some category list could grant the operation at all.
		if (!Snapshot.ResolveTrust || (!Snapshot.BuiltInOperations.Contains(Token)
			&& !Snapshot.OfficialOperations.Contains(Token) && !Snapshot.PlayerOperations.Contains(Token))) return false;
		EModKitModTrust Trust = EModKitModTrust::Player;
		if (!Snapshot.ResolveTrust(View, Trust)) return false;
		switch (Trust)
		{
		case EModKitModTrust::BuiltIn: return Snapshot.BuiltInOperations.Contains(Token);
		case EModKitModTrust::Official: return Snapshot.OfficialOperations.Contains(Token);
		case EModKitModTrust::Player: return Snapshot.PlayerOperations.Contains(Token);
		}
		return false;
	}

	bool Allows(const FDebugPolicy& Snapshot, const FDebugAccessView& View)
	{
		const TCHAR* Token = OperationToken(View.Operation);
		if (!Token || !View.SessionId || (View.Phase != EDebugAccessPhase::Control
			&& View.Phase != EDebugAccessPhase::Read && View.Phase != EDebugAccessPhase::Publish)) return false;
		if (View.Scope == EDebugAccessScope::Global) return Snapshot.GlobalOperations.Contains(Token);
		if (View.Scope == EDebugAccessScope::Native) return Snapshot.NativeOperations.Contains(Token);
		if (View.Scope != EDebugAccessScope::Script || !View.ModuleGenerationId.Generation
			|| View.ModuleGenerationId.ModuleName.IsEmpty() || View.SourceIdentity.IsEmpty()) return false;
		const FString Source = NormalizeSourceIdentity(View.SourceIdentity);
		bool bRuleMatched = false;
		for (const FModKitDebugAccessRule& Rule : Snapshot.Rules)
		{
			if (Rule.ModuleName != View.ModuleGenerationId.ModuleName || Rule.SourceIdentity != Source) continue;
			bRuleMatched = true;
			if (Rule.AllowedOperations.Contains(Token)) return true;
		}
		// An exact rule decides on its own; the trust categories only cover modules that have no rule.
		return !bRuleMatched && AllowsByTrust(Snapshot, View, Token);
	}

	// Live lookup, so a category fixed after startup (approval, signature, reload) is honored. The registry and the
	// admission tables are game-thread data: any other thread is denied.
	bool ResolveLiveTrust(const FDebugAccessView& View, EModKitModTrust& OutTrust)
	{
		if (!IsInGameThread()) return false;
		const TSharedPtr<FAngelscriptModuleDesc> Module =
			FAngelscriptManager::Get().GetModuleByModuleName(View.ModuleGenerationId.ModuleName);
		if (!Module.IsValid() || !Module->ScriptModule || Module->CoreGenerationId != View.ModuleGenerationId.Generation)
			return false;
		// Scripts outside every FeatureMod (the project script directory) count as built-in.
		if (!FModKitCompilationManager::RequiresModAdmission(*Module))
		{
			OutTrust = EModKitModTrust::BuiltIn;
			return true;
		}
		FModKitSourceOwner Owner;
		FString Error;
		if (!FModKitCompilationManager::GetModuleOwner(Module.ToSharedRef(), Owner, Error)) return false;
		OutTrust = Owner.Trust;
		return true;
	}
}

namespace
{
	// The immutable policy snapshot for one configuration: rule identities in canonical form, live trust resolution.
	TSharedRef<FDebugPolicy, ESPMode::ThreadSafe> MakeSnapshot(const TArray<FModKitDebugAccessRule>& Rules,
		const TArray<FString>& GlobalOperations, const TArray<FString>& NativeOperations, const TArray<FString>& BuiltInOperations,
		const TArray<FString>& OfficialOperations, const TArray<FString>& PlayerOperations)
	{
		auto Snapshot = MakeShared<FDebugPolicy, ESPMode::ThreadSafe>();
		Snapshot->Rules = Rules;
		Snapshot->GlobalOperations = GlobalOperations;
		Snapshot->NativeOperations = NativeOperations;
		Snapshot->BuiltInOperations = BuiltInOperations;
		Snapshot->OfficialOperations = OfficialOperations;
		Snapshot->PlayerOperations = PlayerOperations;
		Snapshot->ResolveTrust = &ResolveLiveTrust;
		for (FModKitDebugAccessRule& Rule : Snapshot->Rules)
		{
			Rule.SourceIdentity = NormalizeSourceIdentity(Rule.SourceIdentity);
			WarnUnknownTokens(*FString::Printf(TEXT("DebugAccessRules for %s"), *Rule.ModuleName), Rule.AllowedOperations);
		}
		WarnUnknownTokens(TEXT("GlobalAllowedOperations"), Snapshot->GlobalOperations);
		WarnUnknownTokens(TEXT("NativeAllowedOperations"), Snapshot->NativeOperations);
		WarnUnknownTokens(TEXT("BuiltInModOperations"), Snapshot->BuiltInOperations);
		WarnUnknownTokens(TEXT("OfficialModOperations"), Snapshot->OfficialOperations);
		WarnUnknownTokens(TEXT("PlayerModOperations"), Snapshot->PlayerOperations);
		return Snapshot;
	}

	// Snapshots the settings and registers the policy with the core. Callers decide whether a policy applies.
	// Returns false when the core refuses (a debug server is already running, another provider is installed, or the core
	// was closed by the destruction of a debug server that ran under an enabled policy).
	bool RegisterPolicy()
	{
		check(IsInGameThread());
		const UModKitDebugAccessSettings* Settings = GetDefault<UModKitDebugAccessSettings>();
		const auto Snapshot = MakeSnapshot(Settings->DebugAccessRules, Settings->GlobalAllowedOperations,
			Settings->NativeAllowedOperations, Settings->BuiltInModOperations, Settings->OfficialModOperations,
			Settings->PlayerModOperations);
#if WITH_DEV_AUTOMATION_TESTS
		if (bCaptureFixturePolicy) FixturePolicy = Snapshot;
#endif
		DebugAccessHandle = RegisterDebugAccess([Snapshot](const FDebugAccessView& View) { return Allows(*Snapshot, View); });
		if (!DebugAccessHandle.IsValid()) return false;
		DebugAccessPolicy = Snapshot;
		DebugAccessPreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&FModKitDebugAccess::Shutdown);
		return true;
	}
}

bool FModKitDebugAccess::ShouldEnforce(bool bIsEditor, bool bIsCommandlet, bool bEnforceInEditor)
{
	return !bIsCommandlet && (!bIsEditor || bEnforceInEditor);
}

bool FModKitDebugAccess::StartupFor(bool bIsEditor, bool bIsCommandlet, bool bEnforceInEditor)
{
	check(IsInGameThread());
	if (DebugAccessHandle.IsValid()) return true;
	if (!ShouldEnforce(bIsEditor, bIsCommandlet, bEnforceInEditor))
	{
		UE_LOG(LogAngelscriptModKit, Log,
			TEXT("ModKit debug access policy is not enforced here (editor without bEnforceInEditor, or commandlet)"));
		return false;
	}
	if (!RegisterPolicy())
		UE_LOG(LogAngelscriptModKit, Fatal, TEXT("ModKit debug access provider unavailable"));
	return true;
}

void FModKitDebugAccess::Startup()
{
	// GIsEditor and IsRunningCommandlet() are fixed in FEngineLoop::PreInitPreStartupScreen, before the PreDefault
	// phase that loads this module. WITH_EDITOR alone is not used: the editor binary started with -game is a game process.
	// A game build can be switched into commandlet mode by its command line, so the exemption exists only with WITH_EDITOR.
#if WITH_EDITOR
	const bool bCommandlet = IsRunningCommandlet();
#else
	const bool bCommandlet = false;
#endif
	StartupFor(GIsEditor, bCommandlet, GetDefault<UModKitDebugAccessSettings>()->bEnforceInEditor);
}

void FModKitDebugAccess::Shutdown()
{
	check(IsInGameThread());
	if (DebugAccessHandle.IsValid())
	{
		const ERemoveResult Result = UnregisterDebugAccess(DebugAccessHandle);
		if (Result != ERemoveResult::Removed) return;
		DebugAccessHandle.Reset();
	}
	if (DebugAccessPreExitHandle.IsValid())
	{
		FCoreDelegates::OnPreExit.Remove(DebugAccessPreExitHandle);
		DebugAccessPreExitHandle.Reset();
	}
	DebugAccessPolicy.Reset();
}

bool FModKitDebugAccess::IsAllowed(const FDebugAccessView& View)
{
	return DebugAccessPolicy.IsValid() && Allows(*DebugAccessPolicy, View);
}

bool FModKitDebugAccess::IsRetained()
{
	return DebugAccessHandle.IsValid();
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

bool FModKitDebugAccess::ConfigureForTest(const TArray<FModKitDebugAccessRule>& Rules,
	const TArray<FString>& GlobalOperations, const TArray<FString>& NativeOperations, const FTrustOperations& Trust)
{
	Shutdown();
	if (IsRetained()) return false;
	auto* Settings = GetMutableDefault<UModKitDebugAccessSettings>();
	const auto SavedRules = Settings->DebugAccessRules;
	const auto SavedGlobal = Settings->GlobalAllowedOperations;
	const auto SavedNative = Settings->NativeAllowedOperations;
	const auto SavedBuiltIn = Settings->BuiltInModOperations;
	const auto SavedOfficial = Settings->OfficialModOperations;
	const auto SavedPlayer = Settings->PlayerModOperations;
	Settings->DebugAccessRules = Rules;
	Settings->GlobalAllowedOperations = GlobalOperations;
	Settings->NativeAllowedOperations = NativeOperations;
	Settings->BuiltInModOperations = Trust.BuiltIn;
	Settings->OfficialModOperations = Trust.Official;
	Settings->PlayerModOperations = Trust.Player;
	bCaptureFixturePolicy = true;
	const bool bRegistered = RegisterPolicy();
	bCaptureFixturePolicy = false;
	Settings->DebugAccessRules = SavedRules;
	Settings->GlobalAllowedOperations = SavedGlobal;
	Settings->NativeAllowedOperations = SavedNative;
	Settings->BuiltInModOperations = SavedBuiltIn;
	Settings->OfficialModOperations = SavedOfficial;
	Settings->PlayerModOperations = SavedPlayer;
	return bRegistered && IsRetained();
}

bool FModKitDebugAccess::AllowsForTest(const TArray<FModKitDebugAccessRule>& Rules,
	const TArray<FString>& GlobalOperations, const TArray<FString>& NativeOperations, const FTrustOperations& Trust,
	const FDebugAccessView& View)
{
	return Allows(*MakeSnapshot(Rules, GlobalOperations, NativeOperations, Trust.BuiltIn, Trust.Official, Trust.Player), View);
}

bool FModKitDebugAccess::DenyGlobalOperationForTest(const FString& Operation)
{
	check(IsInGameThread());
	auto Snapshot = FixturePolicy.Pin();
	return Snapshot.IsValid() && Snapshot->GlobalOperations.Remove(Operation) != 0;
}

bool FModKitDebugAccess::DenyNativeOperationForTest(const FString& Operation)
{
	check(IsInGameThread());
	auto Snapshot = FixturePolicy.Pin();
	return Snapshot.IsValid() && Snapshot->NativeOperations.Remove(Operation) != 0;
}

AngelscriptCoreExtensionPoints::ERemoveResult FModKitDebugAccess::RevokeForTest()
{
	const auto Result = UnregisterDebugAccess(DebugAccessHandle);
	if (Result == ERemoveResult::Removed)
	{
		DebugAccessHandle.Reset();
		if (DebugAccessPreExitHandle.IsValid()) FCoreDelegates::OnPreExit.Remove(DebugAccessPreExitHandle);
		DebugAccessPreExitHandle.Reset();
		DebugAccessPolicy.Reset();
		FixturePolicy.Reset();
	}
	return Result;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModKitDebugPolicyTest, "AngelscriptModKit.DebugAccess.Policy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FModKitDebugPolicyTest::RunTest(const FString&)
{
	FDebugPolicy Snapshot;
	FModKitDebugAccessRule Rule;
	Rule.ModuleName = TEXT("FeatureMods.Sample.Script");
	Rule.SourceIdentity = TEXT("FeatureMods/Sample/Script.as");
	Rule.AllowedOperations = { TEXT("variables") };
	Snapshot.Rules.Add(Rule);
	FDebugAccessView View;
	View.Operation = EDebugAccessOperation::Variables;
	View.Phase = EDebugAccessPhase::Read;
	View.SessionId = 1;
	View.Scope = EDebugAccessScope::Script;
	View.ModuleGenerationId = { Rule.ModuleName, 17 };
	View.SourceIdentity = Rule.SourceIdentity;
	TestTrue(TEXT("Exact script identity is allowed"), Allows(Snapshot, View));
	View.ModuleGenerationId.Generation = 0;
	TestFalse(TEXT("Missing generation is denied"), Allows(Snapshot, View));
	View.ModuleGenerationId.Generation = 17;
	View.SourceIdentity = TEXT("FeatureMods/Other/Script.as");
	TestFalse(TEXT("Other source is denied"), Allows(Snapshot, View));
	View.Scope = EDebugAccessScope::Global;
	TestFalse(TEXT("Script permission does not grant global access"), Allows(Snapshot, View));
	Snapshot.GlobalOperations.Add(TEXT("variables"));
	TestTrue(TEXT("Explicit global permission is honored"), Allows(Snapshot, View));
	View.Scope = EDebugAccessScope::Native;
	TestFalse(TEXT("Global permission does not grant native access"), Allows(Snapshot, View));
	View.Operation = EDebugAccessOperation::Count;
	TestFalse(TEXT("Unknown operation is denied"), Allows(Snapshot, View));
	View.Operation = EDebugAccessOperation::Variables;
	View.SessionId = 0;
	TestFalse(TEXT("Missing session is denied"), Allows(Snapshot, View));
	View.SessionId = 1;
	View.Scope = EDebugAccessScope::Script;
	View.SourceIdentity = Rule.SourceIdentity;
	for (const auto Phase : {EDebugAccessPhase::Control, EDebugAccessPhase::Read, EDebugAccessPhase::Publish})
	{
		View.Phase = Phase;
		for (int32 Index = 0; Index < int32(EDebugAccessOperation::Count); ++Index)
		{
			View.Operation = EDebugAccessOperation(Index);
			const TCHAR* Token = OperationToken(View.Operation);
			TestEqual(TEXT("Every protocol operation honors its exact configured category in every phase"),
				Allows(Snapshot, View), Token && FString(Token) == TEXT("variables"));
		}
	}
	View.Operation = EDebugAccessOperation::Getter;
	View.ModuleGenerationId.ModuleName = TEXT("FeatureMods.Other.Script");
	TestFalse(TEXT("A source permission never authorizes another module"), Allows(Snapshot, View));
	View.ModuleGenerationId.ModuleName = Rule.ModuleName;
	View.SourceIdentity = TEXT("FeatureMods/Sample/Other.as");
	TestFalse(TEXT("A module permission never authorizes another source or its getter"), Allows(Snapshot, View));
	View.Scope = EDebugAccessScope::Unknown;
	TestFalse(TEXT("Unknown identity is denied even with an otherwise permitted operation"), Allows(Snapshot, View));
	TestFalse(TEXT("The policy rejects an unidentified protocol request"),
		FModKitDebugAccess::AllowsForTest({}, {}, {}, FModKitDebugAccess::FTrustOperations(), View));
	return true;
}

namespace
{
	const TCHAR* TrustModuleNames[] = { TEXT("Fake.BuiltIn"), TEXT("Fake.Official"), TEXT("Fake.Player") };

	bool ResolveFakeTrust(const FDebugAccessView& View, EModKitModTrust& OutTrust)
	{
		const FString& Name = View.ModuleGenerationId.ModuleName;
		if (Name == TrustModuleNames[0]) { OutTrust = EModKitModTrust::BuiltIn; return true; }
		if (Name == TrustModuleNames[1]) { OutTrust = EModKitModTrust::Official; return true; }
		if (Name == TrustModuleNames[2]) { OutTrust = EModKitModTrust::Player; return true; }
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModKitDebugTrustCategoryTest, "AngelscriptModKit.DebugAccess.TrustCategory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FModKitDebugTrustCategoryTest::RunTest(const FString&)
{
	const TCHAR* CategoryNames[] = { TEXT("built-in"), TEXT("official"), TEXT("player") };
	const FString Source = TEXT("FeatureMods/Fake/Script.as");
	FDebugAccessView View;
	View.Operation = EDebugAccessOperation::SetBreakpoint;
	View.Phase = EDebugAccessPhase::Control;
	View.SessionId = 1;
	View.Scope = EDebugAccessScope::Script;
	View.SourceIdentity = Source;
	for (int32 Listed = 0; Listed < 3; ++Listed)
	{
		FDebugPolicy Snapshot;
		Snapshot.ResolveTrust = &ResolveFakeTrust;
		TArray<FString>* Lists[] = { &Snapshot.BuiltInOperations, &Snapshot.OfficialOperations, &Snapshot.PlayerOperations };
		Lists[Listed]->Add(TEXT("breakpoint"));
		for (int32 Module = 0; Module < 3; ++Module)
		{
			View.ModuleGenerationId = { FString(TrustModuleNames[Module]), 5 };
			TestEqual(*FString::Printf(TEXT("Only the %s list opens a %s module"), CategoryNames[Listed], CategoryNames[Module]),
				Allows(Snapshot, View), Module == Listed);
		}
		View.ModuleGenerationId = { FString(TEXT("Fake.Unclassified")), 5 };
		TestFalse(TEXT("A module without a trust category is denied"), Allows(Snapshot, View));
		View.ModuleGenerationId = { FString(TrustModuleNames[Listed]), 5 };
		View.Operation = EDebugAccessOperation::Variables;
		TestFalse(TEXT("A category grants only the listed operations"), Allows(Snapshot, View));
		View.Operation = EDebugAccessOperation::SetBreakpoint;
		View.Scope = EDebugAccessScope::Global;
		TestFalse(TEXT("A category list never grants global access"), Allows(Snapshot, View));
		View.Scope = EDebugAccessScope::Native;
		TestFalse(TEXT("A category list never grants native access"), Allows(Snapshot, View));
		View.Scope = EDebugAccessScope::Script;
		Snapshot.ResolveTrust = nullptr;
		TestFalse(TEXT("Without a trust resolver the categories deny"), Allows(Snapshot, View));
	}

	TestTrue(TEXT("A protocol token is a known token"), IsKnownOperationToken(TEXT("debug-database")));
	TestFalse(TEXT("A misspelled token is unknown"), IsKnownOperationToken(TEXT("breakpoints")));
	TestFalse(TEXT("An empty token is unknown"), IsKnownOperationToken(FString()));

	// An exact rule decides on its own: it neither inherits nor is widened by the category list.
	FDebugPolicy Snapshot;
	Snapshot.ResolveTrust = &ResolveFakeTrust;
	Snapshot.PlayerOperations = { TEXT("breakpoint") };
	FModKitDebugAccessRule Rule;
	Rule.ModuleName = TrustModuleNames[2];
	Rule.SourceIdentity = Source;
	Rule.AllowedOperations = { TEXT("variables") };
	Snapshot.Rules.Add(Rule);
	View.ModuleGenerationId = { FString(TrustModuleNames[2]), 5 };
	View.Operation = EDebugAccessOperation::SetBreakpoint;
	TestFalse(TEXT("A matching rule overrides the category list"), Allows(Snapshot, View));
	View.Operation = EDebugAccessOperation::Variables;
	TestTrue(TEXT("A matching rule grants its own operations"), Allows(Snapshot, View));
	View.Operation = EDebugAccessOperation::SetBreakpoint;
	View.SourceIdentity = TEXT("FeatureMods/Fake/Other.as");
	TestTrue(TEXT("A module source without a rule falls back to the category list"), Allows(Snapshot, View));
	View.SourceIdentity = Source;
	Snapshot.PlayerOperations.Reset();
	Snapshot.Rules[0].AllowedOperations = { TEXT("breakpoint") };
	TestTrue(TEXT("A rule grants an operation the category list does not"), Allows(Snapshot, View));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModKitDebugSourceIdentityTest, "AngelscriptModKit.DebugAccess.SourceIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FModKitDebugSourceIdentityTest::RunTest(const FString&)
{
	FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (!Project.EndsWith(TEXT("/"))) Project += TEXT("/");
	const FString Relative = TEXT("FeatureMods/Fake/Script/Actor.as");
	FDebugPolicy Snapshot;
	FModKitDebugAccessRule Rule;
	Rule.ModuleName = TEXT("Fake.Actor");
	Rule.SourceIdentity = NormalizeSourceIdentity(Relative);
	Rule.AllowedOperations = { TEXT("variables") };
	Snapshot.Rules.Add(Rule);
	FDebugAccessView View;
	View.Operation = EDebugAccessOperation::Variables;
	View.Phase = EDebugAccessPhase::Read;
	View.SessionId = 1;
	View.Scope = EDebugAccessScope::Script;
	View.ModuleGenerationId = { FString(TEXT("Fake.Actor")), 3 };
	auto Decide = [&](const FString& Identity)
	{
		View.SourceIdentity = Identity;
		return Allows(Snapshot, View);
	};
	TestTrue(TEXT("A project-relative identity matches the rule"), Decide(Relative));
	TestTrue(TEXT("The absolute path of the same source matches the rule"), Decide(Project + Relative));
	TestTrue(TEXT("The same absolute path with backslashes matches the rule"),
		Decide((Project + Relative).Replace(TEXT("/"), TEXT("\\"))));
	TestTrue(TEXT("The same path relative to the executable matches the rule"), Decide(FPaths::ProjectDir() + Relative));
	TestFalse(TEXT("Another source of the module does not match the rule"),
		Decide(Project + TEXT("FeatureMods/Fake/Script/Other.as")));
	TestFalse(TEXT("A sibling directory of the project does not match the rule"),
		Decide(Project.LeftChop(1) + TEXT("Other/") + Relative));
	TestTrue(TEXT("A rule written with an absolute path is stored project-relative"),
		NormalizeSourceIdentity(Project + Relative) == Relative);
	return true;
}
#endif

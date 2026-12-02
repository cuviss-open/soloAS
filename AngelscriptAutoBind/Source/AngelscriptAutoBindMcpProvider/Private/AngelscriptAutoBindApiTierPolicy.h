// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#pragma once

#include "AngelscriptAutoBindMcpProvider.h"
#include "AngelscriptBinds.h"
#include "AngelscriptManualBindCoreRegistry.h"

namespace AngelscriptAutoBind::Mcp
{
	using ERegistrationObjectKind = FAngelscriptBinds::ERegistrationObjectKind;

	bool AreApiTiersEnabled();
	void SetApiTiersEnabledOverrideForTesting(TOptional<bool> Override);

	class FApiTierPolicy final
	{
	public:
		FApiTierPolicy();
		FApiTierPolicy(const TArray<FString>& ConfigTexts, bool bDefaultEnabled);

		bool IsEnabled() const;
		bool IsConfigured() const;
		void Apply(
			FApiSymbol& Symbol,
			ERegistrationObjectKind Kind,
			int32 ObjectId,
			bool bReflected,
			const FString& ObjectName = FString()) const;

		/** Test seam for project ModuleTier rules without loading a fixture DLL. */
		void ApplyResolvedForTesting(FApiSymbol& Symbol, const FString& SourceModule, const FString& PluginName = FString()) const;

	private:
		enum class EOwnerMatch : uint8
		{
			Exact,
			Subtree
		};

		struct FOwnerTagRule
		{
			FString Owner;
			EOwnerMatch Match = EOwnerMatch::Exact;
			TArray<FString> Tags;
		};

		struct FModuleTierRule
		{
			FString Module;
			FString Plugin;
			EApiTier Tier = EApiTier::Core;
			TArray<FString> Tags;
		};

		void LoadConfigFiles();
		void LoadConfigTexts(const TArray<FString>& ConfigTexts);
		void ApplyResolved(
			FApiSymbol& Symbol,
			const FString& SourceModule,
			const FString& PluginName,
			bool bReflected,
			TOptional<AngelscriptAutoBind::EAutoBindSource> PlannedSource,
			const FString& PlannedModule,
			const FString& ReflectionOwner) const;
		TArray<FString> GetPluginNamesForModule(const FString& ModuleName) const;

		bool bRegistrationSourcesAvailable = false;
		bool bEnabled = true;
		bool bConfigurationValid = true;
		TArray<FOwnerTagRule> OwnerTagRules;
		TArray<FModuleTierRule> ModuleTierRules;
	mutable TMap<FString, TArray<FString>> PluginNamesByModule;
	};
}

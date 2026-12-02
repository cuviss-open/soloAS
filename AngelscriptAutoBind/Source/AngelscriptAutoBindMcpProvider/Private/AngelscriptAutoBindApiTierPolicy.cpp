// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindApiTierPolicy.h"

#include "AngelscriptDocs.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogAutoBindApiTiers, Log, All);

namespace AngelscriptAutoBind::Mcp
{
	namespace
	{
		TOptional<bool> ApiTiersEnabledOverride;
		constexpr TCHAR GlobalSection[] = TEXT("AngelscriptAutoBind");
		constexpr TCHAR ApiTagsSection[] = TEXT("AngelscriptAutoBind.ApiTags");

		TMap<FString, FString> ParseTuple(const FString& RawValue)
		{
			FString Value = RawValue.TrimStartAndEnd();
			if (Value.StartsWith(TEXT("(")) && Value.EndsWith(TEXT(")")))
			{
				Value = Value.Mid(1, Value.Len() - 2);
			}
			TArray<FString> Parts;
			FString Part;
			TCHAR Quote = 0;
			bool bEscaped = false;
			for (const TCHAR Character : Value)
			{
				if (bEscaped)
				{
					Part.AppendChar(Character);
					bEscaped = false;
					continue;
				}
				if (Character == TEXT('\\') && Quote != 0)
				{
					bEscaped = true;
					continue;
				}
				if ((Character == TEXT('"') || Character == TEXT('\'')) && (Quote == 0 || Quote == Character))
				{
					Quote = Quote == 0 ? Character : 0;
					Part.AppendChar(Character);
					continue;
				}
				if (Character == TEXT(',') && Quote == 0)
				{
					Parts.Add(Part.TrimStartAndEnd());
					Part.Reset();
					continue;
				}
				Part.AppendChar(Character);
			}
			if (!Part.IsEmpty())
			{
				Parts.Add(Part.TrimStartAndEnd());
			}

			TMap<FString, FString> Values;
			for (const FString& Entry : Parts)
			{
				FString Key;
				FString Item;
				if (!Entry.Split(TEXT("="), &Key, &Item))
				{
					return TMap<FString, FString>();
				}
				Key = Key.TrimStartAndEnd();
				Item = Item.TrimStartAndEnd();
				if (Item.Len() >= 2
					&& ((Item[0] == TEXT('"') && Item[Item.Len() - 1] == TEXT('"'))
						|| (Item[0] == TEXT('\'') && Item[Item.Len() - 1] == TEXT('\''))))
				{
					Item = Item.Mid(1, Item.Len() - 2);
					Item.ReplaceInline(TEXT("\\\""), TEXT("\""));
					Item.ReplaceInline(TEXT("\\\\"), TEXT("\\"));
				}
				if (Key.IsEmpty() || Values.Contains(Key))
				{
					return TMap<FString, FString>();
				}
				Values.Add(Key, Item);
			}
			return Values;
		}

		TArray<FString> ParseTags(const FString& Value)
		{
			TArray<FString> Tags;
			Value.ParseIntoArray(Tags, TEXT(","), true);
			for (FString& Tag : Tags)
			{
				Tag = Tag.TrimStartAndEnd();
			}
			Tags.RemoveAll([](const FString& Tag) { return Tag.IsEmpty(); });
			return Tags;
		}

		void AddUniqueTag(TArray<FString>& Tags, const FString& Tag)
		{
			if (!Tag.IsEmpty() && !Tags.ContainsByPredicate([&](const FString& Existing)
				{ return Existing.Equals(Tag, ESearchCase::IgnoreCase); }))
			{
				Tags.Add(Tag);
			}
		}

		bool TryParseTier(const FString& Value, EApiTier& OutTier)
		{
			if (Value.Equals(TEXT("core"), ESearchCase::IgnoreCase))
			{
				OutTier = EApiTier::Core;
				return true;
			}
			if (Value.Equals(TEXT("extended"), ESearchCase::IgnoreCase))
			{
				OutTier = EApiTier::Extended;
				return true;
			}
			if (Value.Equals(TEXT("internal"), ESearchCase::IgnoreCase))
			{
				OutTier = EApiTier::Internal;
				return true;
			}
			return false;
		}

		bool IsSubtreeOwner(const FString& Candidate, const FString& Root)
		{
			if (Candidate.Equals(Root, ESearchCase::IgnoreCase))
			{
				return true;
			}
			if (!Candidate.StartsWith(Root, ESearchCase::IgnoreCase) || Candidate.Len() <= Root.Len())
			{
				return false;
			}
			const TCHAR Boundary = Candidate[Root.Len()];
			return Boundary == TEXT('.') || Boundary == TEXT(':') || Boundary == TEXT('/');
		}

		TArray<FString> ConfigPaths()
		{
			TArray<FString> Paths;
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AngelscriptAutoBind"));
			if (Plugin.IsValid())
			{
				Paths.Add(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Config"), TEXT("DefaultAngelscriptAutoBind.ini")));
			}
			Paths.Add(FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultAngelscriptAutoBind.ini")));
			Paths.Add(FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultEngine.ini")));
			return Paths;
		}
	}

	bool AreApiTiersEnabled()
	{
		return FApiTierPolicy().IsEnabled();
	}

	void SetApiTiersEnabledOverrideForTesting(TOptional<bool> Override)
	{
		ApiTiersEnabledOverride = MoveTemp(Override);
	}

	bool FApiTierPolicy::IsEnabled() const
	{
		if (!bRegistrationSourcesAvailable)
		{
			return false;
		}
		return IsConfigured();
	}

	bool FApiTierPolicy::IsConfigured() const
	{
		if (ApiTiersEnabledOverride.IsSet()) return ApiTiersEnabledOverride.GetValue();
		return bEnabled && bConfigurationValid;
	}

	FApiTierPolicy::FApiTierPolicy()
	{
		TArray<FString> ConfigTexts;
		for (const FString& Path : ConfigPaths())
		{
			if (!IFileManager::Get().FileExists(*Path))
			{
				continue;
			}
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *Path))
			{
				bConfigurationValid = false;
				continue;
			}
			ConfigTexts.Add(MoveTemp(Text));
		}
		LoadConfigTexts(ConfigTexts);
		bRegistrationSourcesAvailable = AngelscriptCoreExtensionPoints::IsRegistrationOriginCaptureEnabled();
	}

	FApiTierPolicy::FApiTierPolicy(const TArray<FString>& ConfigTexts, bool bDefaultEnabled)
		: bRegistrationSourcesAvailable(true), bEnabled(bDefaultEnabled)
	{
		LoadConfigTexts(ConfigTexts);
	}

	void FApiTierPolicy::LoadConfigTexts(const TArray<FString>& ConfigTexts)
	{
		for (const FString& Text : ConfigTexts)
		{
			FString CurrentSection;
			TArray<FString> Lines;
			Text.ParseIntoArrayLines(Lines, false);
			for (FString Line : Lines)
			{
				Line = Line.TrimStartAndEnd();
				if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#")))
				{
					continue;
				}
				if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")))
				{
					CurrentSection = Line.Mid(1, Line.Len() - 2).TrimStartAndEnd();
					continue;
				}

				FString Key;
				FString Value;
				if (!Line.Split(TEXT("="), &Key, &Value))
				{
					continue;
				}
				Key = Key.TrimStartAndEnd();
				Value = Value.TrimStartAndEnd();
				if (Key.StartsWith(TEXT("+")) || Key.StartsWith(TEXT(".")) || Key.StartsWith(TEXT("!")))
				{
					Key.RightChopInline(1);
				}
				if (CurrentSection == GlobalSection && Key == TEXT("bApiTiers"))
				{
					if (Value.Equals(TEXT("true"), ESearchCase::IgnoreCase))
					{
						bEnabled = true;
					}
					else if (Value.Equals(TEXT("false"), ESearchCase::IgnoreCase))
					{
						bEnabled = false;
					}
					else
					{
						bConfigurationValid = false;
					}
					continue;
				}
				if (CurrentSection != ApiTagsSection)
				{
					continue;
				}

				const TMap<FString, FString> Fields = ParseTuple(Value);
				if (Key == TEXT("Rule"))
				{
					const FString* Owner = Fields.Find(TEXT("Owner"));
					const FString* Match = Fields.Find(TEXT("Match"));
					const FString* Tags = Fields.Find(TEXT("Tags"));
					FOwnerTagRule Rule;
					if (Owner == nullptr || Owner->IsEmpty() || Match == nullptr || Tags == nullptr
						|| (!Match->Equals(TEXT("Exact"), ESearchCase::IgnoreCase)
							&& !Match->Equals(TEXT("Subtree"), ESearchCase::IgnoreCase)))
					{
						bConfigurationValid = false;
						continue;
					}
					Rule.Owner = *Owner;
					Rule.Match = Match->Equals(TEXT("Subtree"), ESearchCase::IgnoreCase)
						? EOwnerMatch::Subtree : EOwnerMatch::Exact;
					Rule.Tags = ParseTags(*Tags);
					OwnerTagRules.Add(MoveTemp(Rule));
				}
				else if (Key == TEXT("ModuleTier"))
				{
					const FString* Module = Fields.Find(TEXT("Module"));
					const FString* Plugin = Fields.Find(TEXT("Plugin"));
					const FString* Tier = Fields.Find(TEXT("Tier"));
					const FString* Tags = Fields.Find(TEXT("Tags"));
					FModuleTierRule Rule;
					if ((Module == nullptr || Module->IsEmpty()) == (Plugin == nullptr || Plugin->IsEmpty())
						|| Tier == nullptr || Tags == nullptr || !TryParseTier(*Tier, Rule.Tier))
					{
						bConfigurationValid = false;
						continue;
					}
					Rule.Module = Module != nullptr ? *Module : FString();
					Rule.Plugin = Plugin != nullptr ? *Plugin : FString();
					Rule.Tags = ParseTags(*Tags);
					ModuleTierRules.Add(MoveTemp(Rule));
				}
				else
				{
					bConfigurationValid = false;
				}
			}
		}
	}

	void FApiTierPolicy::Apply(
		FApiSymbol& Symbol,
		ERegistrationObjectKind Kind,
		int32 ObjectId,
		bool bReflected,
		const FString& ObjectName) const
	{
		if (!IsEnabled())
		{
			return;
		}
		FString SourceModule;
		FAngelscriptBinds::TryGetRegistrationModule(Kind, ObjectId, SourceModule, ObjectName);
		if (Symbol.Origin == EApiOrigin::As && !Symbol.Module.IsEmpty())
		{
			SourceModule = Symbol.Module;
		}

		TOptional<EAutoBindSource> PlannedSource;
		FString PlannedModule;
		if (Kind == ERegistrationObjectKind::Function)
		{
			const FString QualifiedName = Symbol.Owner.IsEmpty()
				? Symbol.Name : Symbol.Owner + TEXT("::") + Symbol.Name;
			const FString Declaration = Symbol.Declaration;
			const FAutoBindPlanRegistry& Registry = FAutoBindPlanRegistry::Get();
			const FAutoBindPlanEntry* UniqueNameMatch = nullptr;
			for (const FAutoBindPlanEntry& Entry : Registry.GetSnapshot())
			{
				if (Entry.ScriptQualifiedName != QualifiedName)
				{
					continue;
				}
				if (Entry.ScriptSignature == Declaration)
				{
					UniqueNameMatch = &Entry;
					break;
				}
				if (UniqueNameMatch != nullptr)
				{
					UniqueNameMatch = nullptr;
					break;
				}
				UniqueNameMatch = &Entry;
			}
			if (UniqueNameMatch != nullptr)
			{
				const FAutoBindCommitRecord* Commit = nullptr;
				for (const FAutoBindCommitRecord& Candidate : Registry.GetCommitRecords())
				{
					if (Candidate.BindingId == UniqueNameMatch->BindingId)
					{
						Commit = &Candidate;
					}
				}
				if (Commit != nullptr && (Commit->Status == EAutoBindCommitStatus::Committed
					|| Commit->Status == EAutoBindCommitStatus::SuppressedExisting))
				{
					PlannedModule = UniqueNameMatch->Module.ToString();
					PlannedSource = Commit->Status == EAutoBindCommitStatus::SuppressedExisting
						? EAutoBindSource::Existing : UniqueNameMatch->Source;
				}
			}
		}

		FString ReflectionModule;
		if (bReflected && Kind == ERegistrationObjectKind::Function)
		{
			if (UFunction* Function = FAngelscriptDocs::LookupAngelscriptFunction(ObjectId))
			{
				if (UPackage* Package = Function->GetOutermost())
				{
					const FString PackageName = Package->GetName();
					if (PackageName.StartsWith(TEXT("/Script/")))
					{
						ReflectionModule = PackageName.Mid(8);
					}
				}
			}
		}
		if (SourceModule.IsEmpty())
		{
			SourceModule = !PlannedModule.IsEmpty() ? PlannedModule : ReflectionModule;
		}
		FString ReflectionOwner;
		if (bReflected && Kind == ERegistrationObjectKind::Function)
		{
			if (UFunction* Function = FAngelscriptDocs::LookupAngelscriptFunction(ObjectId))
			{
				if (UClass* OwnerClass = Function->GetOwnerClass())
				{
					ReflectionOwner = OwnerClass->GetPathName();
				}
			}
		}
		ApplyResolved(Symbol, SourceModule, FString(), bReflected, PlannedSource, PlannedModule, ReflectionOwner);
	}

	void FApiTierPolicy::ApplyResolvedForTesting(
		FApiSymbol& Symbol,
		const FString& SourceModule,
		const FString& PluginName) const
	{
		const FString EffectiveSourceModule = SourceModule.IsEmpty() && Symbol.Origin == EApiOrigin::As
			? Symbol.Module : SourceModule;
		ApplyResolved(Symbol, EffectiveSourceModule, PluginName, false, TOptional<EAutoBindSource>(), FString(), FString());
	}

	void FApiTierPolicy::ApplyResolved(
		FApiSymbol& Symbol,
		const FString& SourceModule,
		const FString& PluginName,
		bool bReflected,
		TOptional<EAutoBindSource> PlannedSource,
		const FString& PlannedModule,
		const FString& ReflectionOwner) const
	{
		if (!IsEnabled())
		{
			return;
		}
		Symbol.SourceModule = SourceModule.IsEmpty() ? PlannedModule : SourceModule;
		Symbol.Tier = EApiTier::Core;
		if (!SourceModule.IsEmpty() && IsSoloASBuiltInModule(FName(*SourceModule)))
		{
			AddUniqueTag(Symbol.Tags, TEXT("soloas-builtin"));
		}
		else if (PlannedSource.IsSet())
		{
			switch (PlannedSource.GetValue())
			{
			case EAutoBindSource::Manual:
			case EAutoBindSource::Existing:
				Symbol.Tier = EApiTier::Extended;
				break;
			case EAutoBindSource::GeneratedDirect:
				Symbol.Tier = EApiTier::Internal;
				break;
			default:
				break;
			}
		}
		else if (!bReflected && SourceModule.IsEmpty())
		{
			AddUniqueTag(Symbol.Tags, TEXT("unclassified"));
		}

		if (Symbol.SourceModule.IsEmpty())
		{
			AddUniqueTag(Symbol.Tags, TEXT("unclassified"));
		}
		else
		{
			AddUniqueTag(Symbol.Tags, Symbol.SourceModule);
		}
		if (!PlannedModule.IsEmpty() && !PlannedModule.Equals(Symbol.SourceModule, ESearchCase::IgnoreCase))
		{
			AddUniqueTag(Symbol.Tags, PlannedModule);
		}

		TArray<FString> PluginNames;
		if (PluginName.IsEmpty())
		{
			PluginNames = GetPluginNamesForModule(SourceModule);
			for (const FString& Name : GetPluginNamesForModule(PlannedModule))
			{
				if (!PluginNames.ContainsByPredicate([&](const FString& Existing)
					{ return Existing.Equals(Name, ESearchCase::IgnoreCase); }))
				{
					PluginNames.Add(Name);
				}
			}
		}
		else
		{
			PluginNames.Add(PluginName);
		}
		const FModuleTierRule* RegistrationModuleOverride = nullptr;
		const FModuleTierRule* PlannedModuleOverride = nullptr;
		const FModuleTierRule* PluginOverride = nullptr;
		for (const FModuleTierRule& Rule : ModuleTierRules)
		{
			if (!Rule.Module.IsEmpty() && Rule.Module.Equals(SourceModule, ESearchCase::IgnoreCase))
			{
				RegistrationModuleOverride = &Rule;
				for (const FString& Tag : Rule.Tags) AddUniqueTag(Symbol.Tags, Tag);
			}
			else if (!Rule.Module.IsEmpty() && Rule.Module.Equals(PlannedModule, ESearchCase::IgnoreCase))
			{
				PlannedModuleOverride = &Rule;
				for (const FString& Tag : Rule.Tags) AddUniqueTag(Symbol.Tags, Tag);
			}
			else if (!Rule.Plugin.IsEmpty() && PluginNames.ContainsByPredicate([&](const FString& Name)
				{ return Name.Equals(Rule.Plugin, ESearchCase::IgnoreCase); }))
			{
				PluginOverride = &Rule;
				for (const FString& Tag : Rule.Tags) AddUniqueTag(Symbol.Tags, Tag);
			}
		}
		if (RegistrationModuleOverride != nullptr)
		{
			Symbol.Tier = RegistrationModuleOverride->Tier;
		}
		else if (PlannedModuleOverride != nullptr)
		{
			Symbol.Tier = PlannedModuleOverride->Tier;
		}
		else if (PluginOverride != nullptr)
		{
			Symbol.Tier = PluginOverride->Tier;
		}

		TArray<FString> OwnerCandidates;
		OwnerCandidates.Add(Symbol.Owner.IsEmpty() ? Symbol.Name : Symbol.Owner);
		if (!ReflectionOwner.IsEmpty())
		{
			OwnerCandidates.Add(ReflectionOwner);
		}
		for (const FOwnerTagRule& Rule : OwnerTagRules)
		{
			const bool bMatches = OwnerCandidates.ContainsByPredicate([&](const FString& Candidate)
			{
				return Rule.Match == EOwnerMatch::Exact
					? Candidate.Equals(Rule.Owner, ESearchCase::IgnoreCase)
					: IsSubtreeOwner(Candidate, Rule.Owner);
			});
			if (bMatches)
			{
				for (const FString& Tag : Rule.Tags) AddUniqueTag(Symbol.Tags, Tag);
			}
		}
		Symbol.Tags.Sort([](const FString& Left, const FString& Right) { return Left < Right; });
	}

	TArray<FString> FApiTierPolicy::GetPluginNamesForModule(const FString& ModuleName) const
	{
		if (const TArray<FString>* Cached = PluginNamesByModule.Find(ModuleName))
		{
			return *Cached;
		}
		TArray<FString> Names;
		if (ModuleName.IsEmpty())
		{
			PluginNamesByModule.Add(ModuleName, Names);
			return Names;
		}
		for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetDiscoveredPlugins())
		{
			for (const FModuleDescriptor& Module : Plugin->GetDescriptor().Modules)
			{
				if (Module.Name.ToString().Equals(ModuleName, ESearchCase::IgnoreCase))
				{
					Names.Add(Plugin->GetName());
					break;
				}
			}
		}
		PluginNamesByModule.Add(ModuleName, Names);
		return Names;
	}
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
#include "AngelscriptManualBindCoreRegistry.h"
#include "Compat/SoloASRuntimeCompat.h"
#include "AngelscriptAutoBindTargetRegistration.h"
#include "Misc/ScopeExit.h"

#include "AngelscriptManualBindCoreAdapter.h"
#if WITH_EDITOR
#include "AngelscriptManager.h"
#endif
#include "Engine/World.h"
#include "Interfaces/IPluginManager.h"
#include "ModuleDescriptor.h"
#include "PluginDescriptor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindCore, Log, All);

namespace AngelscriptAutoBind
{
	namespace
	{
		bool HasPluginOwnedVirtualOverrides()
		{
			return GetSubmittedGeneratedVirtualOverrideDescriptors().ContainsByPredicate(
				[](const FGeneratedVirtualOverrideDescriptor& Descriptor) { return Descriptor.bPluginOwned; });
		}
	}

	const TCHAR* GetAutoBindLifecycleReasonName(EAutoBindLifecycleReason Reason)
	{
		switch (Reason)
		{
		case EAutoBindLifecycleReason::WorldCleanup: return TEXT("world-cleanup");
		case EAutoBindLifecycleReason::ObjectsReinstanced: return TEXT("objects-reinstanced");
		case EAutoBindLifecycleReason::HotReload: return TEXT("hot-reload");
		case EAutoBindLifecycleReason::NonGameThread: return TEXT("non-game-thread");
		case EAutoBindLifecycleReason::InvalidObject: return TEXT("invalid-object");
		case EAutoBindLifecycleReason::DestroyedObject: return TEXT("destroyed-object");
		case EAutoBindLifecycleReason::InvalidWorld: return TEXT("invalid-world");
		case EAutoBindLifecycleReason::StaleEpoch: return TEXT("stale-epoch");
		case EAutoBindLifecycleReason::Sealed: return TEXT("sealed");
		case EAutoBindLifecycleReason::Shutdown: return TEXT("shutdown");
		case EAutoBindLifecycleReason::InvalidEpoch: return TEXT("invalid-epoch");
		case EAutoBindLifecycleReason::LifecycleTrackingOverflow: return TEXT("lifecycle-tracking-overflow");
		case EAutoBindLifecycleReason::None:
		default: return TEXT("none");
		}
	}

	namespace
	{
		const TCHAR* ConfigSection = TEXT("AngelscriptAutoBind");
		const FName GameplayTagsModule(TEXT("GameplayTags"));
		const FName GameplayAbilityTargetDataModule(TEXT("GameplayAbilityTargetData"));
		const FString ApiTagsSection = FString::Printf(TEXT("%s.ApiTags"), ConfigSection);

		const TMap<FName, bool>& LegacyConfiguredModules()
		{
			static const TMap<FName, bool> Modules = []
			{
				TMap<FName, bool> Result;
				const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AngelscriptManualBindCore"));
				if (!Plugin.IsValid()) return Result;
				FConfigFile Config;
				Config.Read(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Config/DefaultAngelscriptManualBindCore.ini")));
				const FString Prefix = FString(ConfigSection) + TEXT(".");
				for (const auto& Entry : Config)
				{
					if (!Entry.Key.StartsWith(Prefix) || Entry.Key == ApiTagsSection) continue;
					bool bEditorOnly = false;
					Config.GetBool(*Entry.Key, TEXT("bEditorOnly"), bEditorOnly);
					Result.Add(FName(*Entry.Key.RightChop(Prefix.Len())), bEditorOnly);
				}
				return Result;
			}();
			return Modules;
		}

		TOptional<TMap<FName, bool>> ProjectConfiguredModules;
		bool bProjectRuntimeOnly = false;

		const TMap<FName, bool>& ConfiguredModules()
		{
			return ProjectConfiguredModules.IsSet() ? ProjectConfiguredModules.GetValue() : LegacyConfiguredModules();
		}

		bool IsValidProjectIdentifier(const FString& Name)
		{
			for (int32 Index = 0; Index < Name.Len(); ++Index)
			{
				const TCHAR C = Name[Index];
				if (!(C == TEXT('_') || (C >= TEXT('A') && C <= TEXT('Z'))
					|| (C >= TEXT('a') && C <= TEXT('z')) || (Index > 0 && C >= TEXT('0') && C <= TEXT('9')))) return false;
			}
			return !Name.IsEmpty();
		}

		bool LoadProjectModules(const FString& ProjectText, const FString& GeneratedText, FString& OutError)
		{
			FConfigFile Project;
			Project.ProcessInputFileContents(ProjectText, TEXT("AutoBind project selection"));
			const TCHAR* SelectionSection = TEXT("AngelscriptAutoBind.Project");
			if (!Project.Contains(SelectionSection)) return true;
			FString Version, Plugins, Policy, EngineModules;
			Project.GetString(SelectionSection, TEXT("EngineModules"), EngineModules);
			Project.GetString(SelectionSection, TEXT("SchemaVersion"), Version);
			if (!Project.GetString(SelectionSection, TEXT("Plugins"), Plugins))
			{
				OutError = TEXT("missing project Plugins; regenerate bindings");
				return false;
			}
			Project.GetString(SelectionSection, TEXT("TargetPolicy"), Policy);
			if (Version != TEXT("1") || (Policy != TEXT("Runtime") && Policy != TEXT("RuntimeAndEditor")))
			{
				OutError = TEXT("invalid project SchemaVersion/TargetPolicy; regenerate bindings");
				return false;
			}
			FConfigFile Generated;
			Generated.ProcessInputFileContents(GeneratedText, TEXT("AutoBind project module list"));
			FString GeneratedVersion, SupportVersion, GeneratedPlugins, GeneratedPolicy, GeneratedEngineModules;
			Generated.GetString(TEXT("AutoBindProject"), TEXT("EngineModules"), GeneratedEngineModules);
			Generated.GetString(TEXT("AutoBindProject"), TEXT("SchemaVersion"), GeneratedVersion);
			Generated.GetString(TEXT("AutoBindProject"), TEXT("SupportVersion"), SupportVersion);
			if (!Generated.GetString(TEXT("AutoBindProject"), TEXT("Plugins"), GeneratedPlugins))
			{
				OutError = TEXT("missing generated Plugins; regenerate bindings");
				return false;
			}
			Generated.GetString(TEXT("AutoBindProject"), TEXT("TargetPolicy"), GeneratedPolicy);
			if (GeneratedVersion != TEXT("1") || SupportVersion != TEXT("1") || GeneratedPolicy != Policy)
			{
				OutError = TEXT("missing/stale project module list or incompatible support version; configure/generate bindings");
				return false;
			}
			TArray<FString> SelectedPlugins;
			if (!Plugins.IsEmpty()) Plugins.ParseIntoArray(SelectedPlugins, TEXT(","), false);
			for (FString& Name : SelectedPlugins) Name.TrimStartAndEndInline();
			if (FString::Join(SelectedPlugins, TEXT(",")) != GeneratedPlugins)
			{
				OutError = TEXT("generated plugin selection differs; regenerate bindings");
				return false;
			}
			TArray<FString> SelectedEngineModules;
			if (!EngineModules.IsEmpty()) EngineModules.ParseIntoArray(SelectedEngineModules, TEXT(","), false);
			for (FString& Name : SelectedEngineModules) Name.TrimStartAndEndInline();
			if (FString::Join(SelectedEngineModules, TEXT(",")) != GeneratedEngineModules)
			{
				OutError = TEXT("generated engine module selection differs; regenerate bindings");
				return false;
			}
			TArray<FString> Lines;
			GeneratedText.ParseIntoArrayLines(Lines);
			TSet<FString> Sections, Keys;
			FString CurrentSection;
			for (FString Line : Lines)
			{
				Line.TrimStartAndEndInline();
				if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#"))) continue;
				if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")))
				{
					CurrentSection = Line.Mid(1, Line.Len() - 2);
					if (Sections.Contains(CurrentSection.ToLower()))
					{
						OutError = TEXT("duplicate generated module section");
						return false;
					}
					Sections.Add(CurrentSection.ToLower());
					continue;
				}
				int32 Separator;
				if (CurrentSection.IsEmpty() || !Line.FindChar(TEXT('='), Separator))
				{
					OutError = TEXT("malformed generated module list");
					return false;
				}
				FString Key = Line.Left(Separator).TrimStartAndEnd();
				const bool bHeader = CurrentSection == TEXT("AutoBindProject");
				const bool bKnown = bHeader ? (Key == TEXT("SchemaVersion") || Key == TEXT("SupportVersion") || Key == TEXT("Plugins") || Key == TEXT("TargetPolicy") || Key == TEXT("EngineModules")) : (Key == TEXT("Plugin") || Key == TEXT("Type"));
				Key = (CurrentSection + TEXT("::") + Key).ToLower();
				if (!bKnown || Keys.Contains(Key))
				{
					OutError = TEXT("unknown/duplicate generated module key");
					return false;
				}
				Keys.Add(Key);
			}
			TSet<FName> SeenPlugins;
			TMap<FName, bool> Modules;
			TSet<FString> ExpectedSections;
			ExpectedSections.Add(TEXT("AutoBindProject"));
			for (FString PluginName : SelectedPlugins)
			{
				PluginName.TrimStartAndEndInline();
				const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
				if (!IsValidProjectIdentifier(PluginName) || !Plugin.IsValid() || SeenPlugins.Contains(FName(*PluginName)))
				{
					OutError = FString::Printf(TEXT("unknown/duplicate selected plugin: %s"), *PluginName);
					return false;
				}
				SeenPlugins.Add(FName(*PluginName));
				for (const FModuleDescriptor& Module : Plugin->GetDescriptor().Modules)
				{
					const FString Section = TEXT("AutoBindProjectModule.") + Module.Name.ToString();
					FString Owner, Type;
					Generated.GetString(*Section, TEXT("Plugin"), Owner);
					Generated.GetString(*Section, TEXT("Type"), Type);
					const bool bEditorOnly = Module.Type == EHostType::Editor || Module.Type == EHostType::EditorNoCommandlet || Module.Type == EHostType::EditorAndProgram || Module.Type == EHostType::UncookedOnly;
					const bool bRuntime = Module.Type == EHostType::Runtime || Module.Type == EHostType::RuntimeNoCommandlet || Module.Type == EHostType::RuntimeAndProgram || Module.Type == EHostType::DeveloperTool;
					if (!IsValidProjectIdentifier(Module.Name.ToString()) || Modules.Contains(Module.Name) || Owner != PluginName || Type != EHostType::ToString(Module.Type) || (!bEditorOnly && !bRuntime))
					{
						OutError = FString::Printf(TEXT("unknown/duplicate module or descriptor Type mismatch: %s; regenerate bindings"), *Module.Name.ToString());
						return false;
					}
					Modules.Add(Module.Name, bEditorOnly);
					ExpectedSections.Add(Section);
				}
			}
			for (const FString& Name : SelectedEngineModules)
			{
				const FString Section = TEXT("AutoBindProjectModule.") + Name;
				FString Owner, Type;
				Generated.GetString(*Section, TEXT("Plugin"), Owner);
				Generated.GetString(*Section, TEXT("Type"), Type);
				if (!IsValidProjectIdentifier(Name) || Modules.Contains(FName(*Name))
					|| Owner != TEXT("Engine") || (Type != TEXT("Runtime") && Type != TEXT("Editor")))
				{
					OutError = TEXT("invalid/duplicate engine-owned module/type; regenerate bindings");
					return false;
				}
#if WITH_EDITOR
				// The host authenticates this rule in its frozen consumer inputs.
				// Recheck physical ownership while engine sources are available;
				// packaged games consume the same compiled, validated module table.
				if (!FPaths::FileExists(FPaths::Combine(FPaths::EngineSourceDir(), Type, Name, Name + TEXT(".Build.cs"))))
				{
					OutError = TEXT("engine-owned module/type does not match installed engine rule");
					return false;
				}
#endif
				Modules.Add(FName(*Name), Type == TEXT("Editor"));
				ExpectedSections.Add(Section);
			}
			TSet<FString> ExpectedLower;
			for (const FString& Section : ExpectedSections) ExpectedLower.Add(Section.ToLower());
			for (const FString& Section : Sections)
			{
				if (!ExpectedLower.Contains(Section))
				{
					OutError = TEXT("unknown generated project module section; regenerate bindings");
					return false;
				}
			}
			bProjectRuntimeOnly = Policy == TEXT("Runtime");
			ProjectConfiguredModules = MoveTemp(Modules);
			return true;
		}

	}

	bool bGenericVoidOverrideInvocationActive = false;
	TMap<FObjectKey, TSet<FString>> ActiveVoidTargets;

	struct FAutoBindParsedConfig
	{
		bool bEnableAutoBind = false;
		FString GeneratedCommentTag;
		TMap<FName, EAutoBindModuleMode> ModuleModes;
		TMap<FName, bool> ModuleEnabled;
		TSet<FString> ExplicitKeys;
	};

	namespace
	{

		FString MakeRecordKey(FName Module, FName Symbol)
		{
			return FString::Printf(TEXT("%s::%s"), *Module.ToString(), *Symbol.ToString());
		}

		bool ParseBool(const FString& Value, bool& OutValue)
		{
			if (Value.Equals(TEXT("True"), ESearchCase::IgnoreCase))
			{
				OutValue = true;
				return true;
			}
			if (Value.Equals(TEXT("False"), ESearchCase::IgnoreCase))
			{
				OutValue = false;
				return true;
			}
			return false;
		}

		bool ParseMode(const FString& Value, EAutoBindModuleMode& OutMode)
		{
			if (Value.Equals(TEXT("Off"), ESearchCase::IgnoreCase))
			{
				OutMode = EAutoBindModuleMode::Off;
				return true;
			}
			if (Value.Equals(TEXT("Direct"), ESearchCase::IgnoreCase))
			{
				OutMode = EAutoBindModuleMode::Direct;
				return true;
			}
			if (Value.Equals(TEXT("ReflectedOnly"), ESearchCase::IgnoreCase))
			{
				OutMode = EAutoBindModuleMode::ReflectedOnly;
				return true;
			}
			return false;
		}

		bool ValidateGeneratedCommentTag(const FString& Value, FString& OutError)
		{
			if (Value.IsEmpty())
			{
				OutError = TEXT("GeneratedCommentTag is empty");
				return false;
			}
			if (Value.Contains(TEXT("\n")) || Value.Contains(TEXT("\r")))
			{
				OutError = TEXT("GeneratedCommentTag contains a newline");
				return false;
			}
			if (Value.Contains(TEXT("/*")) || Value.Contains(TEXT("*/")) || Value.Contains(TEXT("//")))
			{
				OutError = TEXT("GeneratedCommentTag contains a comment delimiter");
				return false;
			}
			if (Value.Contains(TEXT("\\")))
			{
				OutError = TEXT("GeneratedCommentTag contains a backslash");
				return false;
			}
			OutError.Reset();
			return true;
		}

		bool ParseConfigText(const FString& Text, FAutoBindParsedConfig& OutConfig, FString& OutError, bool bRequireComplete)
		{
			OutConfig = FAutoBindParsedConfig{};
			OutError.Reset();
			TArray<FString> Lines;
			Text.ParseIntoArrayLines(Lines, false);
			FString Section;
			TSet<FString> SeenSections;
			TSet<FName> SeenModuleSections;
			TSet<FString> SeenKeys;

			for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
			{
				FString Line = Lines[LineIndex];
				Line.TrimStartAndEndInline();
				if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#")))
				{
					continue;
				}

				if (Line.StartsWith(TEXT("[")))
				{
					if (!Line.EndsWith(TEXT("]")) || Line.Len() <= 2)
					{
						OutError = FString::Printf(TEXT("malformed section on line %d"), LineIndex + 1);
						return false;
					}
					Section = Line.Mid(1, Line.Len() - 2);
					// UE owns redirect entries and their array/section merge semantics.
					if (Section == TEXT("CoreRedirects"))
					{
						continue;
					}
					const FString ModulePrefix = FString(ConfigSection) + TEXT(".");
					if (Section != ConfigSection && Section != ApiTagsSection && Section != TEXT("AngelscriptAutoBind.Project")
						&& (!Section.StartsWith(ModulePrefix)
							|| !ConfiguredModules().Contains(FName(*Section.RightChop(ModulePrefix.Len())))))
					{
						OutError = FString::Printf(TEXT("unknown section/module %s on line %d"), *Section, LineIndex + 1);
						return false;
					}
					const bool bModuleSection = Section != ConfigSection && Section != ApiTagsSection && Section != TEXT("AngelscriptAutoBind.Project");
					const FName ModuleSectionName(*Section);
					if (bModuleSection && SeenModuleSections.Contains(ModuleSectionName))
					{
						OutError = FString::Printf(TEXT("duplicate module section on line %d"), LineIndex + 1);
						return false;
					}
					if (bModuleSection) SeenModuleSections.Add(ModuleSectionName);
					if (SeenSections.Contains(Section))
					{
						OutError = FString::Printf(TEXT("duplicate section on line %d"), LineIndex + 1);
						return false;
					}
					SeenSections.Add(Section);
					continue;
				}

				if (Section == TEXT("CoreRedirects"))
				{
					continue;
				}
				if (Section.IsEmpty())
				{
					OutError = FString::Printf(TEXT("key outside section on line %d"), LineIndex + 1);
					return false;
				}
				int32 Separator = INDEX_NONE;
				if (!Line.FindChar(TEXT('='), Separator) || Separator <= 0)
				{
					OutError = FString::Printf(TEXT("malformed key on line %d"), LineIndex + 1);
					return false;
				}
				FString Key = Line.Left(Separator);
				FString Value = Line.Mid(Separator + 1);
				Key.TrimStartAndEndInline();
				Value.TrimStartAndEndInline();
				const bool bArrayEntry = Section == ApiTagsSection
					&& (Key.StartsWith(TEXT("+")) || Key.StartsWith(TEXT(".")));
				if (bArrayEntry)
				{
					Key.RightChopInline(1);
				}
				const FString QualifiedKey = Section + TEXT("::") + Key;
				if (Key.IsEmpty() || (!bArrayEntry && SeenKeys.Contains(QualifiedKey)))
				{
					OutError = FString::Printf(TEXT("duplicate or empty key on line %d"), LineIndex + 1);
					return false;
				}
				if (!bArrayEntry)
				{
					SeenKeys.Add(QualifiedKey);
				}
				OutConfig.ExplicitKeys.Add(QualifiedKey);

				if (Section == TEXT("AngelscriptAutoBind.Project"))
				{
					if (bRequireComplete || (Key != TEXT("SchemaVersion") && Key != TEXT("Plugins") && Key != TEXT("TargetPolicy") && Key != TEXT("EngineModules")))
					{
						OutError = TEXT("unknown project selection key or selection in product defaults");
						return false;
					}
					if ((Key == TEXT("SchemaVersion") && Value != TEXT("1"))
						|| (Key == TEXT("TargetPolicy") && Value != TEXT("Runtime") && Value != TEXT("RuntimeAndEditor")))
					{
						OutError = TEXT("invalid project selection version or target policy");
						return false;
					}
				}
				else if (Section == ApiTagsSection)
				{
					if (Key != TEXT("Rule") && Key != TEXT("ModuleTier"))
					{
						OutError = FString::Printf(TEXT("unknown API tag key on line %d"), LineIndex + 1);
						return false;
					}
				}
				else if (Section == ConfigSection)
				{
					if (Key == TEXT("bEnableAutoBind"))
					{
						if (!ParseBool(Value, OutConfig.bEnableAutoBind))
						{
							OutError = TEXT("bEnableAutoBind is not True or False");
							return false;
						}
					}
					else if (Key == TEXT("bApiTiers"))
					{
						bool bIgnoredApiTierSwitch = false;
						if (!ParseBool(Value, bIgnoredApiTierSwitch))
						{
							OutError = TEXT("bApiTiers is not True or False");
							return false;
						}
					}
					else if (Key == TEXT("bBindExtendedNativeSignatures"))
					{
						bool bIgnoredExtendedSignatureSwitch = false;
						if (!ParseBool(Value, bIgnoredExtendedSignatureSwitch))
						{
							OutError = TEXT("bBindExtendedNativeSignatures is not True or False");
							return false;
						}
					}
					else if (Key == TEXT("GeneratedCommentTag"))
					{
						OutConfig.GeneratedCommentTag = Value;
						if (!ValidateGeneratedCommentTag(Value, OutError))
						{
							return false;
						}
					}
					else
					{
						OutError = FString::Printf(TEXT("unknown key on line %d"), LineIndex + 1);
						return false;
					}
				}
				else
				{
					const FName Module(*Section.RightChop(FString(ConfigSection).Len() + 1));
					if (Key == TEXT("bEnabled"))
					{
						bool bEnabled = false;
						if (!ParseBool(Value, bEnabled))
						{
							OutError = FString::Printf(TEXT("module bEnabled is invalid on line %d"), LineIndex + 1);
							return false;
						}
						OutConfig.ModuleEnabled.Add(Module, bEnabled);
					}
					else if (Key == TEXT("Mode"))
					{
						EAutoBindModuleMode Mode = EAutoBindModuleMode::Off;
						if (!ParseMode(Value, Mode))
						{
							OutError = FString::Printf(TEXT("module Mode is invalid on line %d"), LineIndex + 1);
							return false;
						}
						OutConfig.ModuleModes.Add(Module, Mode);
					}
					else if (Key == TEXT("bEditorOnly"))
					{
						bool bEditorOnly = false;
						if (!ParseBool(Value, bEditorOnly) || bEditorOnly != ConfiguredModules().FindChecked(Module))
						{
							OutError = FString::Printf(TEXT("module %s target scope differs from %s"), *Module.ToString(), ProjectConfiguredModules.IsSet() ? TEXT("descriptor Type") : TEXT("plugin baseline"));
							return false;
						}
					}
					else
					{
						OutError = FString::Printf(TEXT("unknown module key on line %d"), LineIndex + 1);
						return false;
					}
				}
			}

			for (const TPair<FName, bool>& Entry : OutConfig.ModuleEnabled)
			{
				if (!Entry.Value)
				{
					OutConfig.ModuleModes.Add(Entry.Key, EAutoBindModuleMode::Off);
				}
			}

			if (SeenSections.Contains(TEXT("AngelscriptAutoBind.Project")))
			{
				for (const TCHAR* Key : {TEXT("SchemaVersion"), TEXT("Plugins"), TEXT("TargetPolicy")})
				{
					if (!SeenKeys.Contains(FString(TEXT("AngelscriptAutoBind.Project::")) + Key))
					{
						OutError = TEXT("required project selection key is missing");
						return false;
					}
				}
			}
			const FString GameplaySection = FString::Printf(TEXT("%s.GameplayTags"), ConfigSection);
			const FString AssetSection = FString::Printf(TEXT("%s.AssetRegistry"), ConfigSection);
			const FString EnhancedSection = FString::Printf(TEXT("%s.EnhancedInput"), ConfigSection);
			const FString TargetDataSection = FString::Printf(TEXT("%s.GameplayAbilityTargetData"), ConfigSection);
			const FString GameplayEffectSection = FString::Printf(TEXT("%s.GameplayEffectFindComponent"), ConfigSection);
			const FString EngineSection = FString::Printf(TEXT("%s.Engine"), ConfigSection);
			if (bRequireComplete && (!SeenSections.Contains(ConfigSection) || !SeenSections.Contains(GameplaySection)
				|| !SeenSections.Contains(EngineSection)
				|| !SeenSections.Contains(AssetSection)
				|| !SeenKeys.Contains(FString(ConfigSection) + TEXT("::bEnableAutoBind"))
				|| !SeenKeys.Contains(FString(ConfigSection) + TEXT("::GeneratedCommentTag"))
				|| !SeenKeys.Contains(EngineSection + TEXT("::bEnabled"))
				|| !SeenKeys.Contains(EngineSection + TEXT("::Mode"))
				|| !SeenKeys.Contains(GameplaySection + TEXT("::bEnabled"))
				|| !SeenKeys.Contains(GameplaySection + TEXT("::Mode"))
				|| !SeenKeys.Contains(AssetSection + TEXT("::bEnabled"))
				|| !SeenKeys.Contains(AssetSection + TEXT("::Mode"))
				|| !SeenKeys.Contains(EnhancedSection + TEXT("::bEnabled"))
				|| !SeenKeys.Contains(EnhancedSection + TEXT("::Mode"))
				|| !SeenSections.Contains(TargetDataSection)
				|| !SeenKeys.Contains(TargetDataSection + TEXT("::bEnabled"))
				|| !SeenKeys.Contains(TargetDataSection + TEXT("::Mode"))
				|| !SeenSections.Contains(GameplayEffectSection)
				|| !SeenKeys.Contains(GameplayEffectSection + TEXT("::bEnabled"))
				|| !SeenKeys.Contains(GameplayEffectSection + TEXT("::Mode"))))
			{
				OutError = TEXT("required plugin configuration key is missing");
				return false;
			}
			return true;
		}
	}

	FAutoBindOverrideRegistry& FAutoBindOverrideRegistry::Get()
	{
		static FAutoBindOverrideRegistry Registry;
		return Registry;
	}

	FString FAutoBindOverrideRegistry::MakeKey(const FAutoBindOverrideDescriptor& Descriptor) const
	{
		return FString::Printf(
			TEXT("%s|%s|%s|%s|%s|%s"),
			*Descriptor.StableId,
			*Descriptor.NativeClassPath,
			*Descriptor.BridgeClassPath,
			*Descriptor.ScriptModule,
			*Descriptor.ScriptMethodName,
			*Descriptor.CanonicalSignature);
	}

	const FAutoBindOverrideDescriptor* FAutoBindOverrideRegistry::FindGeneratedVirtualOverride(
		const FString& StableId) const
	{
		if (StableId.IsEmpty())
		{
			return nullptr;
		}
		for (const TPair<FString, FAutoBindOverrideDescriptor>& Entry : Overrides)
		{
			if (Entry.Value.StableId == StableId)
			{
				return &Entry.Value;
			}
		}
		return nullptr;
	}

	void FAutoBindOverrideRegistry::AddDiagnostic(FString Diagnostic)
	{
		if (!IsInGameThread())
		{
			return;
		}
		UE_LOG(LogAngelscriptAutoBindCore, Log, TEXT("%s"), *Diagnostic);
		Diagnostics.Add(MoveTemp(Diagnostic));
	}

	bool FAutoBindOverrideRegistry::MarkWorldCleaned(UWorld* World)
	{
		if (!IsInGameThread() || World == nullptr || !IsValid(World))
		{
			return false;
		}
		// Do not retain a world identity here. The former CleanedWorlds set was
		// unbounded; the world owns its cleanup state and a retained FObjectKey
		// could incorrectly reject a later live world.
		LastLifecycleReason = EAutoBindLifecycleReason::WorldCleanup;
		return true;
	}

	bool FAutoBindOverrideRegistry::MarkObjectsReinstanced(const TMap<UObject*, UObject*>& Objects)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (bLifecycleTrackingOverflow)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::LifecycleTrackingOverflow;
			return false;
		}
		for (const TPair<UObject*, UObject*>& Pair : Objects)
		{
			// Never construct FObjectKey or inspect flags on a null/invalid object.
			// No predicate can protect a raw C++ virtual dispatch after its pointer
			// has already become a dangling address; callers must retain UObject life.
			if (Pair.Key != nullptr && IsValid(Pair.Key))
			{
				const FObjectKey Key(Pair.Key);
				if (ReinstancedObjects.Contains(Key))
				{
					continue;
				}
				if (ReinstancedObjects.Num() >= MaxReinstancedObjects)
				{
					bLifecycleTrackingOverflow = true;
					LastLifecycleReason = EAutoBindLifecycleReason::LifecycleTrackingOverflow;
					AddDiagnostic(TEXT("lifecycle tracking overflow: reinstanced object cap reached; AS dispatch and registration remain disabled"));
					return false;
				}
				ReinstancedObjects.Add(Key);
			}
		}
		LastLifecycleReason = EAutoBindLifecycleReason::ObjectsReinstanced;
		return true;
	}

	bool FAutoBindOverrideRegistry::IsObjectInvocationAllowed(const UObject* Object)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (State == EAutoBindOverrideRegistryState::Sealed
			|| State == EAutoBindOverrideRegistryState::Shutdown
			|| bShuttingDown || Object == nullptr || !IsValid(Object))
		{
			if (Object == nullptr || !IsValid(Object))
			{
				LastLifecycleReason = EAutoBindLifecycleReason::InvalidObject;
			}
			return false;
		}
		const FObjectKey ObjectKey(Object);
		if (ReinstancedObjects.Contains(ObjectKey))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::ObjectsReinstanced;
			return false;
		}
		if (Object->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidObject;
			return false;
		}
		if (Object->IsUnreachable() || Object->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::DestroyedObject;
			return false;
		}
		UWorld* World = Object->GetWorld();
		if (World == nullptr)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidWorld;
			return false;
		}
		if (!IsValid(World))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidWorld;
			return false;
		}
		if (World->IsBeingCleanedUp()
			|| SoloASBridge::Compat::IsWorldRetired(*World)
			|| World->bIsTearingDown
			|| World->IsUnreachable()
			|| World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::WorldCleanup;
			return false;
		}
		LastLifecycleReason = EAutoBindLifecycleReason::None;
		return true;
	}

	bool FAutoBindOverrideRegistry::IsGeneratedObjectInvocationAllowed(const UObject* Object)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (State == EAutoBindOverrideRegistryState::Shutdown || bShuttingDown)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
			return false;
		}
		if (State != EAutoBindOverrideRegistryState::Active || ActiveEpoch == 0)
		{
			LastLifecycleReason = State == EAutoBindOverrideRegistryState::Sealed
				? EAutoBindLifecycleReason::Sealed
				: EAutoBindLifecycleReason::InvalidEpoch;
			return false;
		}
		if (bLifecycleTrackingOverflow)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::LifecycleTrackingOverflow;
			return false;
		}
		if (Object == nullptr || !IsValid(Object))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidObject;
			return false;
		}
		if (ReinstancedObjects.Contains(FObjectKey(Object)))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::ObjectsReinstanced;
			return false;
		}
		if (Object->IsUnreachable()
			|| Object->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::DestroyedObject;
			return false;
		}
		const UObject* Outer = Object->GetOuter();
		if (Outer == nullptr || !IsValid(Outer)
			|| Outer->IsUnreachable()
			|| Outer->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidObject;
			return false;
		}
		if (Object->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::None;
			return true;
		}
		UWorld* World = Object->GetWorld();
		if (World == nullptr)
		{
			const UPackage* Package = Object->GetOutermost();
			if (Package != nullptr && IsValid(Package)
				&& Package != GetTransientPackage()
				&& !Package->HasAnyPackageFlags(PKG_TransientFlags))
			{
				LastLifecycleReason = EAutoBindLifecycleReason::None;
				return true;
			}
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidWorld;
			return false;
		}
		if (!IsValid(World)
			|| World->IsBeingCleanedUp()
			|| SoloASBridge::Compat::IsWorldRetired(*World)
			|| World->bIsTearingDown
			|| World->IsUnreachable()
			|| World->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::WorldCleanup;
			return false;
		}
		LastLifecycleReason = EAutoBindLifecycleReason::None;
		return true;
	}

	bool FAutoBindOverrideRegistry::IsGeneratedMethodInvocationAllowed(
		const FString& StableId, const UObject* Object)
	{
		if (!IsGeneratedObjectInvocationAllowed(Object))
		{
			return false;
		}
		if (StableId.IsEmpty() || !IsActiveEpoch(ActiveEpoch)
			|| !IsGeneratedMethodRegisteredForEpoch(StableId, ActiveEpoch))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::StaleEpoch;
			return false;
		}
		return true;
	}

	bool FAutoBindOverrideRegistry::IsGeneratedVirtualOverrideInvocationAllowed(
		const FString& StableId, const UObject* Object)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (bShuttingDown || State == EAutoBindOverrideRegistryState::Shutdown)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
			return false;
		}
		if (State == EAutoBindOverrideRegistryState::Sealed)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Sealed;
			return false;
		}
		if (StableId.IsEmpty()
			|| ActiveEpoch == 0)
		{
			return false;
		}
		if (!IsObjectInvocationAllowed(Object))
		{
			return false;
		}
		const FAutoBindOverrideDescriptor* Registered = FindGeneratedVirtualOverride(StableId);
		if (Registered == nullptr || Registered->Epoch != ActiveEpoch
			|| (!Registered->bPluginOwned && (!FAutoBindRegistry::Get().IsEnabled()
				|| FAutoBindRegistry::Get().GetModuleMode(FName(*Registered->ScriptModule)) != EAutoBindModuleMode::Direct))
			|| Registered->CanonicalSignature != Foundation::MakeSignature(Registered->ReturnDeclaration, Registered->ParameterDeclarations))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::StaleEpoch;
			return false;
		}
		return true;
	}

	EAutoBindOverrideInvocationResult FAutoBindOverrideRegistry::InvokeGeneratedVirtualOverride(
		const FString& StableId, UObject* Object)
	{
		return InvokeGeneratedVirtualOverride(StableId, Object, {});
	}

	EAutoBindOverrideInvocationResult FAutoBindOverrideRegistry::InvokeGeneratedVirtualOverride(
		const FString& StableId, UObject* Object,
		const TArray<Foundation::FScriptReferenceArgument>& Arguments,
		const Foundation::FScriptReturnStorage& Return)
	{
		if (!IsInGameThread())
		{
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		if (bShuttingDown || State == EAutoBindOverrideRegistryState::Shutdown)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
			AddDiagnostic(TEXT("generated virtual override invocation rejected: shutdown"));
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		if (State == EAutoBindOverrideRegistryState::Sealed)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Sealed;
			AddDiagnostic(TEXT("generated virtual override invocation rejected: sealed"));
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		const FAutoBindOverrideDescriptor* Registered = FindGeneratedVirtualOverride(StableId);
		if (Registered == nullptr || ActiveEpoch == 0
			|| (!Registered->bPluginOwned && (!FAutoBindRegistry::Get().IsEnabled()
				|| FAutoBindRegistry::Get().GetModuleMode(FName(*Registered->ScriptModule)) != EAutoBindModuleMode::Direct)))
		{
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (!IsGeneratedVirtualOverrideInvocationAllowed(StableId, Object))
		{
			if (LastLifecycleReason == EAutoBindLifecycleReason::StaleEpoch
				|| LastLifecycleReason == EAutoBindLifecycleReason::InvalidEpoch)
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override invocation rejected: stable id=%s stale or not materialized"),
					*StableId));
				return EAutoBindOverrideInvocationResult::LifecycleRejected;
			}
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		return InvokeOverride(*Registered, Object, Arguments, Return);
	}

	bool FAutoBindOverrideRegistry::RunInputTriggerSupportedEventsCoreRecursionGuard(
		TFunctionRef<bool(uint8&, FString&)> Callback,
		uint8& OutValue,
		FString& OutDiagnostic)
	{
		OutValue = 1;
		OutDiagnostic.Reset();
		if (bInputTriggerEventsInvocationActive)
		{
			OutDiagnostic = TEXT("input-trigger-events rejected: recursive-override");
			return false;
		}

		TGuardValue<bool> RecursionGuard(bInputTriggerEventsInvocationActive, true);
		if (!Callback(OutValue, OutDiagnostic) || OutValue > 7)
		{
			OutValue = 1;
			if (OutDiagnostic.IsEmpty())
			{
				OutDiagnostic = TEXT("input-trigger-events rejected: dword-return-invalid");
			}
			return false;
		}
		return true;
	}

	bool FAutoBindOverrideRegistry::TryInvokeInputTriggerSupportedEventsOverride(
		const UObject* Object,
		uint8& OutValue)
	{
		OutValue = 1;
		if (!IsInGameThread() || bShuttingDown || State != EAutoBindOverrideRegistryState::Active
			|| !FAutoBindRegistry::Get().IsEnabled()
			|| FAutoBindRegistry::Get().GetModuleMode(FName(TEXT("EnhancedInputTriggerEvents")))
				!= EAutoBindModuleMode::Direct
			|| ActiveEpoch == 0 || !IsObjectInvocationAllowed(Object))
		{
			return false;
		}
		if (GetAutoBindCallbackState() != EAdapterCallbackState::Succeeded)
		{
			return false;
		}

		FString Diagnostic;
		const bool bExecuted = RunInputTriggerSupportedEventsCoreRecursionGuard(
			[this, Object](uint8& GuardedValue, FString& GuardedDiagnostic)
			{
				return AngelscriptAutoBind::InvokeInputTriggerSupportedEventsOverride(
					Object, ActiveEpoch, GuardedValue, GuardedDiagnostic);
			},
			OutValue,
			Diagnostic);
		if (!bExecuted)
		{
			if (!Diagnostic.IsEmpty())
			{
				AddDiagnostic(Diagnostic);
			}
			return false;
		}
		return true;
	}

	bool TryInvokeInputTriggerSupportedEventsOverride(const UObject* Object, uint8& OutValue)
	{
		return FAutoBindOverrideRegistry::Get().TryInvokeInputTriggerSupportedEventsOverride(Object, OutValue);
	}

	bool FAutoBindOverrideRegistry::ActivateEpoch(uint64 Epoch)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (Epoch == 0)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::InvalidEpoch;
			AddDiagnostic(TEXT("override epoch activation rejected: invalid-epoch"));
			return false;
		}
		if (bShuttingDown || State == EAutoBindOverrideRegistryState::Shutdown)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
			AddDiagnostic(TEXT("override epoch activation rejected: shutdown"));
			return false;
		}
		if (bLifecycleTrackingOverflow)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::LifecycleTrackingOverflow;
			AddDiagnostic(TEXT("override epoch activation rejected: lifecycle-tracking-overflow"));
			return false;
		}
		if (State == EAutoBindOverrideRegistryState::Sealed && Epoch <= LastEpoch)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::StaleEpoch;
			AddDiagnostic(TEXT("override epoch activation rejected: stale-epoch after seal"));
			return false;
		}

		// Project Off/ReflectedOnly leaves only curated plugin overrides active.
		if (!HasPluginOwnedVirtualOverrides() && (!FAutoBindRegistry::Get().IsEnabled()
			|| !FAutoBindRegistry::Get().HasAnyDirectModule()))
		{
			ActiveEpoch = 0;
			Overrides.Empty();
			State = State == EAutoBindOverrideRegistryState::Sealed
				? EAutoBindOverrideRegistryState::Sealed
				: EAutoBindOverrideRegistryState::Closed;
			return true;
		}
		if (ActiveEpoch != 0 && Epoch < ActiveEpoch)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::StaleEpoch;
			AddDiagnostic(FString::Printf(TEXT("override epoch %llu is older than active epoch %llu"), Epoch, ActiveEpoch));
			return false;
		}
		if (ActiveEpoch != Epoch)
		{
			Overrides.Empty();
			ActiveEpoch = Epoch;
		}
		LastEpoch = FMath::Max(LastEpoch, Epoch);
		State = EAutoBindOverrideRegistryState::Active;
		LastLifecycleReason = EAutoBindLifecycleReason::None;
		return true;
	}

	bool FAutoBindOverrideRegistry::RegisterOverride(const FAutoBindOverrideDescriptor& Descriptor)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (bShuttingDown || State == EAutoBindOverrideRegistryState::Shutdown)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
			AddDiagnostic(TEXT("override registration rejected: shutdown"));
			return false;
		}
		if (bLifecycleTrackingOverflow)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::LifecycleTrackingOverflow;
			AddDiagnostic(TEXT("override registration rejected: lifecycle-tracking-overflow"));
			return false;
		}
		if (State == EAutoBindOverrideRegistryState::Sealed)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Sealed;
			AddDiagnostic(TEXT("override registration rejected: sealed"));
			return false;
		}
		if (!Descriptor.IsValid())
		{
			AddDiagnostic(TEXT("override registration rejected invalid descriptor"));
			return false;
		}
		if (!Descriptor.bPluginOwned && (!FAutoBindRegistry::Get().IsEnabled()
			|| FAutoBindRegistry::Get().GetModuleMode(FName(*Descriptor.ScriptModule)) != EAutoBindModuleMode::Direct))
		{
			AddDiagnostic(TEXT("override registration rejected because descriptor module direct mode is disabled"));
			return false;
		}
		if (Descriptor.ScriptModule == TEXT("GameplayTags")
			&& (Descriptor.ScriptMethodName != TEXT("GetOwnedGameplayTags_Native")
				|| Descriptor.CanonicalSignature != TEXT("void(FGameplayTagContainer&) const")))
		{
			AddDiagnostic(TEXT("override registration rejected unsupported GameplayTags descriptor"));
			return false;
		}
		if (ActiveEpoch == 0 || Descriptor.Epoch != ActiveEpoch)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::StaleEpoch;
			AddDiagnostic(TEXT("override registration rejected stale or inactive epoch"));
			return false;
		}
		if (!Descriptor.StableId.IsEmpty())
		{
			if (const FAutoBindOverrideDescriptor* ExistingByStableId = FindGeneratedVirtualOverride(Descriptor.StableId))
			{
				if (ExistingByStableId->Epoch != Descriptor.Epoch
					|| ExistingByStableId->NativeClassPath != Descriptor.NativeClassPath
					|| ExistingByStableId->BridgeClassPath != Descriptor.BridgeClassPath
					|| ExistingByStableId->ScriptModule != Descriptor.ScriptModule
					|| ExistingByStableId->ScriptMethodName != Descriptor.ScriptMethodName
					|| ExistingByStableId->CanonicalSignature != Descriptor.CanonicalSignature
					|| ExistingByStableId->ReturnKind != Descriptor.ReturnKind
					|| ExistingByStableId->bPluginOwned != Descriptor.bPluginOwned
					|| ExistingByStableId->Fingerprint != Descriptor.Fingerprint
					|| ExistingByStableId->Provenance != Descriptor.Provenance)
				{
					AddDiagnostic(FString::Printf(
						TEXT("override registration rejected stable id collision: %s"), *Descriptor.StableId));
					return false;
				}
				return true;
			}
		}

		const FString Key = MakeKey(Descriptor);
		if (const FAutoBindOverrideDescriptor* Existing = Overrides.Find(Key))
		{
			if (Existing->Fingerprint != Descriptor.Fingerprint || Existing->Provenance != Descriptor.Provenance
				|| Existing->bPluginOwned != Descriptor.bPluginOwned)
			{
				AddDiagnostic(TEXT("override registration rejected descriptor fingerprint collision"));
				return false;
			}
			return true;
		}
		Overrides.Add(Key, Descriptor);
		return true;
	}

	EAutoBindOverrideInvocationResult FAutoBindOverrideRegistry::InvokeOverride(
		const FAutoBindOverrideDescriptor& Descriptor, UObject* Object)
	{
		return InvokeOverride(Descriptor, Object, {});
	}

	EAutoBindOverrideInvocationResult FAutoBindOverrideRegistry::InvokeOverride(
		const FAutoBindOverrideDescriptor& Descriptor, UObject* Object,
		const TArray<Foundation::FScriptReferenceArgument>& Arguments,
		const Foundation::FScriptReturnStorage& Return)
	{
		auto RejectLifecycle = [this](EAutoBindLifecycleReason Reason)
		{
			LastLifecycleReason = Reason;
			AddDiagnostic(FString::Printf(
				TEXT("override invocation rejected: lifecycle reason=%s"),
				GetAutoBindLifecycleReasonName(Reason)));
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		};
		if (!IsInGameThread())
		{
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		if (bShuttingDown || State == EAutoBindOverrideRegistryState::Shutdown)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::Shutdown);
		}
		if (State == EAutoBindOverrideRegistryState::Sealed)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::Sealed);
		}
		if (Descriptor.ScriptModule == TEXT("GameplayTags"))
		{
			AddDiagnostic(TEXT("generic override invocation rejected: GameplayTags requires the explicit typed interface path"));
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (Descriptor.ScriptModule.IsEmpty() || (!Descriptor.bPluginOwned && (!FAutoBindRegistry::Get().IsEnabled()
			|| FAutoBindRegistry::Get().GetModuleMode(FName(*Descriptor.ScriptModule)) != EAutoBindModuleMode::Direct)))
		{
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (!IsObjectInvocationAllowed(Object))
		{
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		if (bLifecycleTrackingOverflow)
		{
			// Existing reinstanced identities were rejected above. For a new/live
			// object, fail closed to NotExecuted so the generated bridge may use its
			// native no-override fallback while AS dispatch remains disabled.
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (!Descriptor.IsValid() || Descriptor.CanonicalSignature != Foundation::MakeSignature(Descriptor.ReturnDeclaration, Descriptor.ParameterDeclarations))
		{
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (ActiveEpoch == 0 || Descriptor.Epoch != ActiveEpoch)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::StaleEpoch);
		}
		if (GetAutoBindCallbackState() != EAdapterCallbackState::Succeeded)
		{
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}

		const FAutoBindOverrideDescriptor* Registered = Overrides.Find(MakeKey(Descriptor));
		if (Registered == nullptr || Registered->Epoch != ActiveEpoch
			|| Registered->Fingerprint != Descriptor.Fingerprint
			|| Registered->Provenance != Descriptor.Provenance
			|| Registered->bPluginOwned != Descriptor.bPluginOwned)
		{
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}

		FAdapterOverrideInvocationRequest Request;
		Request.NativeClassPath = Registered->NativeClassPath;
		Request.StableId = Registered->StableId;
		Request.BridgeClassPath = Registered->BridgeClassPath;
		Request.ScriptModule = Registered->ScriptModule;
		Request.ScriptMethodName = Registered->ScriptMethodName;
		Request.CanonicalSignature = Registered->CanonicalSignature;
		Request.ParameterDeclarations = Registered->ParameterDeclarations;
		Request.Arguments = Arguments;
		Request.ReturnDeclaration = Registered->ReturnDeclaration;
		Request.ReturnKind = Registered->ReturnKind;
		Request.Return = Return;
		Request.Provenance = Registered->Provenance;
		Request.Fingerprint = Registered->Fingerprint;
		Request.Epoch = Registered->Epoch;
		Request.Object = Object;
		const FObjectKey ObjectKey(Object);
		const FString TargetKey = MakeKey(Descriptor);
		if (ActiveVoidTargets.FindOrAdd(ObjectKey).Contains(TargetKey))
		{
			AddDiagnostic(TEXT("generic void override invocation rejected: recursive-override"));
			return EAutoBindOverrideInvocationResult::Failed;
		}
		ActiveVoidTargets.FindOrAdd(ObjectKey).Add(TargetKey);
		ON_SCOPE_EXIT
		{
			if (auto* Targets = ActiveVoidTargets.Find(ObjectKey))
			{
				Targets->Remove(TargetKey);
				if (Targets->IsEmpty()) ActiveVoidTargets.Remove(ObjectKey);
			}
		};
		const EAdapterOverrideInvocationResult Result = AngelscriptAutoBind::InvokeOverride(Request);
		if (Result == EAdapterOverrideInvocationResult::Executed)
		{
			return EAutoBindOverrideInvocationResult::Executed;
		}
		if (Result == EAdapterOverrideInvocationResult::Failed)
		{
			AddDiagnostic(TEXT("override was found but AngelScript execution failed; native fallback is not replayed"));
			return EAutoBindOverrideInvocationResult::Failed;
		}
		if (Result == EAdapterOverrideInvocationResult::LifecycleRejected)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::HotReload);
		}
		return EAutoBindOverrideInvocationResult::NotExecuted;
	}

	EAutoBindOverrideInvocationResult FAutoBindOverrideRegistry::InvokeGameplayTagAssetInterfaceOverride(
		const FAutoBindOverrideDescriptor& Descriptor,
		const UObject* Object,
		FGameplayTagContainer& OutTags,
		FString& OutDiagnostic)
	{
		// The typed public entry point owns the failure contract. Clear caller
		// storage before any lifecycle, configuration, descriptor, or registry
		// guard can reject the request.
		ResetProjectOutReference(FName(*Descriptor.ScriptModule), &OutTags);
		OutDiagnostic.Reset();
		auto RejectLifecycle = [this, &OutDiagnostic](EAutoBindLifecycleReason Reason)
		{
			LastLifecycleReason = Reason;
			OutDiagnostic = FString::Printf(TEXT("gameplay-tag-interface invocation rejected: lifecycle reason=%s"),
				GetAutoBindLifecycleReasonName(Reason));
			AddDiagnostic(OutDiagnostic);
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		};
		if (!IsInGameThread())
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: off-thread");
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		if (bShuttingDown || State == EAutoBindOverrideRegistryState::Shutdown)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::Shutdown);
		}
		if (State == EAutoBindOverrideRegistryState::Sealed)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::Sealed);
		}
		if (!FAutoBindRegistry::Get().IsEnabled()
			|| Descriptor.ScriptModule != TEXT("GameplayTags")
			|| FAutoBindRegistry::Get().GetModuleMode(GameplayTagsModule) != EAutoBindModuleMode::Direct)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: gameplay-tags-direct-disabled");
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (!IsObjectInvocationAllowed(Object))
		{
			OutDiagnostic = FString::Printf(TEXT("gameplay-tag-interface invocation rejected: lifecycle reason=%s"),
				GetAutoBindLifecycleReasonName(LastLifecycleReason));
			return EAutoBindOverrideInvocationResult::LifecycleRejected;
		}
		if (bLifecycleTrackingOverflow)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: lifecycle-tracking-overflow");
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (!Descriptor.IsValid() || Descriptor.ScriptModule != TEXT("GameplayTags")
			|| Descriptor.ScriptMethodName != TEXT("GetOwnedGameplayTags_Native")
			|| Descriptor.CanonicalSignature != TEXT("void(FGameplayTagContainer&) const")
			|| ActiveEpoch == 0 || Descriptor.Epoch != ActiveEpoch)
		{
			if (Descriptor.Epoch != ActiveEpoch)
			{
				return RejectLifecycle(EAutoBindLifecycleReason::StaleEpoch);
			}
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: invalid-descriptor");
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (GetAutoBindCallbackState() != EAdapterCallbackState::Succeeded)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: callback-not-succeeded");
			AddDiagnostic(OutDiagnostic);
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}

		const FAutoBindOverrideDescriptor* Registered = Overrides.Find(MakeKey(Descriptor));
		if (Registered == nullptr || Registered->Epoch != ActiveEpoch
			|| Registered->Fingerprint != Descriptor.Fingerprint
			|| Registered->Provenance != Descriptor.Provenance
			|| Registered->bPluginOwned != Descriptor.bPluginOwned)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: override-not-registered");
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}

		FAdapterOverrideInvocationRequest Request;
		Request.NativeClassPath = Registered->NativeClassPath;
		Request.BridgeClassPath = Registered->BridgeClassPath;
		Request.ScriptModule = Registered->ScriptModule;
		Request.ScriptMethodName = Registered->ScriptMethodName;
		Request.CanonicalSignature = Registered->CanonicalSignature;
		Request.Provenance = Registered->Provenance;
		Request.Fingerprint = Registered->Fingerprint;
		Request.Epoch = Registered->Epoch;
		Request.Object = nullptr;
		static bool bGameplayTagInterfaceCallActive = false;
		if (bGameplayTagInterfaceCallActive)
		{
			OutDiagnostic = TEXT("gameplay-tag-interface invocation rejected: recursive-override");
			AddDiagnostic(OutDiagnostic);
			return EAutoBindOverrideInvocationResult::Failed;
		}
		bGameplayTagInterfaceCallActive = true;
		const EAdapterOverrideInvocationResult Result = AngelscriptAutoBind::InvokeGameplayTagAssetInterfaceOverride(
			Request, Object, OutTags, OutDiagnostic);
		bGameplayTagInterfaceCallActive = false;
		if (Result == EAdapterOverrideInvocationResult::Executed)
		{
			return EAutoBindOverrideInvocationResult::Executed;
		}
		// Adapter/Foundation may have received an AS out-ref write before
		// reporting failure. The Core boundary also owns the all-failures-empty
		// contract, so do not leak partial script output to the native caller.
		ResetProjectOutReference(FName(*Descriptor.ScriptModule), &OutTags);
		if (Result == EAdapterOverrideInvocationResult::Failed)
		{
			AddDiagnostic(OutDiagnostic.IsEmpty()
				? TEXT("gameplay-tag-interface invocation failed: script-execution-failed")
				: OutDiagnostic);
			return EAutoBindOverrideInvocationResult::Failed;
		}
		if (Result == EAdapterOverrideInvocationResult::LifecycleRejected)
		{
			return RejectLifecycle(EAutoBindLifecycleReason::HotReload);
		}
		return EAutoBindOverrideInvocationResult::NotExecuted;
	}

	bool FAutoBindOverrideRegistry::SealForLifecycleEvent(EAutoBindLifecycleReason Reason)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (State == EAutoBindOverrideRegistryState::Shutdown || bShuttingDown)
		{
			LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
			return false;
		}
		if (Reason == EAutoBindLifecycleReason::None
			|| Reason == EAutoBindLifecycleReason::WorldCleanup
			|| Reason == EAutoBindLifecycleReason::ObjectsReinstanced)
		{
			return false;
		}
		StopGeneratedTargetRegistrations();
		ActiveEpoch = 0;
		Overrides.Empty();
		State = EAutoBindOverrideRegistryState::Sealed;
		LastLifecycleReason = Reason == EAutoBindLifecycleReason::None
			? EAutoBindLifecycleReason::Sealed
			: Reason;
		AddDiagnostic(FString::Printf(
			TEXT("override registry sealed for lifecycle reason=%s"),
			GetAutoBindLifecycleReasonName(LastLifecycleReason)));
		return true;
	}

	void FAutoBindOverrideRegistry::BeginShutdown()
	{
		if (!IsInGameThread())
		{
			return;
		}
		StopGeneratedTargetRegistrations();
		bShuttingDown = true;
		ActiveEpoch = 0;
		Overrides.Empty();
		State = EAutoBindOverrideRegistryState::Shutdown;
		LastLifecycleReason = EAutoBindLifecycleReason::Shutdown;
		AddDiagnostic(TEXT("override registry entered shutdown"));
	}

	bool FAutoBindOverrideRegistry::MaterializeSubmittedGeneratedVirtualOverrides(uint64 Epoch)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		const TArray<FGeneratedVirtualOverrideDescriptor>& Submitted =
			GetSubmittedGeneratedVirtualOverrideDescriptors();
		if (!FAutoBindRegistry::Get().IsEnabled() && !HasPluginOwnedVirtualOverrides())
		{
			if (Submitted.Num() != 0)
			{
				for (const FGeneratedVirtualOverrideDescriptor& Descriptor : Submitted)
				{
					AddDiagnostic(FString::Printf(
						TEXT("generated virtual override descriptor rejected while disabled: %s"),
						*Descriptor.StableId));
				}
				return false;
			}
			return true;
		}
		// Project overrides wait for Direct; plugin overrides have their own owner.
		if (!FAutoBindRegistry::Get().HasAnyDirectModule() && !HasPluginOwnedVirtualOverrides())
		{
			return true;
		}
		// A plan may legitimately have no generated virtual lane, including when
		// every direct module is Off/ReflectedOnly. In that case ActivateEpoch
		// intentionally leaves the override registry closed and there is nothing
		// to materialize.
		if (Submitted.Num() == 0)
		{
			return true;
		}
		if (!IsActiveEpoch(Epoch))
		{
			LastLifecycleReason = EAutoBindLifecycleReason::StaleEpoch;
			AddDiagnostic(TEXT("generated virtual override materialization rejected: stale or inactive epoch"));
			return false;
		}

		TSet<FString> StableIds;
		TSet<FString> RoutingIdentities;
		for (const FGeneratedVirtualOverrideDescriptor& Descriptor : Submitted)
		{
			if (!Descriptor.bPluginOwned && !FAutoBindRegistry::Get().IsEnabled()) continue;
			const FString RoutingIdentity = FString::Printf(
				TEXT("%s|%s|%s|%s|%s"),
				*Descriptor.NativeClassPath,
				*Descriptor.BridgeClassPath,
				*Descriptor.ScriptModule,
				*Descriptor.ScriptMethodName,
				*Descriptor.CanonicalSignature);
			if (!Descriptor.IsValid())
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override descriptor rejected as invalid: %s"),
					*Descriptor.StableId));
				return false;
			}
			if (Descriptor.ScriptModule == TEXT("GameplayTags")
				|| (Descriptor.ScriptModule == TEXT("GameplayAbilityTargetData")
					&& Descriptor.ReturnKind == Foundation::EScriptReturnKind::None))
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override descriptor rejected: %s is not a generic virtual override lane"),
					*Descriptor.StableId));
				return false;
			}
			if (!Descriptor.bPluginOwned && FAutoBindRegistry::Get().GetModuleMode(FName(*Descriptor.ScriptModule))
				!= EAutoBindModuleMode::Direct)
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override descriptor rejected for non-direct module: %s module=%s"),
					*Descriptor.StableId, *Descriptor.ScriptModule));
				return false;
			}
			if (StableIds.Contains(Descriptor.StableId))
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override descriptor rejected as duplicate: %s"),
					*Descriptor.StableId));
				return false;
			}
			StableIds.Add(Descriptor.StableId);
			if (RoutingIdentities.Contains(RoutingIdentity))
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override descriptor rejected for duplicate routing identity: %s"),
					*Descriptor.StableId));
				return false;
			}
			RoutingIdentities.Add(RoutingIdentity);
		}

		for (const FGeneratedVirtualOverrideDescriptor& Descriptor : Submitted)
		{
			if (!Descriptor.bPluginOwned && !FAutoBindRegistry::Get().IsEnabled()) continue;
			FAutoBindOverrideDescriptor Materialized;
			Materialized.StableId = Descriptor.StableId;
			Materialized.NativeClassPath = Descriptor.NativeClassPath;
			Materialized.BridgeClassPath = Descriptor.BridgeClassPath;
			Materialized.ScriptModule = Descriptor.ScriptModule;
			Materialized.ScriptMethodName = Descriptor.ScriptMethodName;
			Materialized.CanonicalSignature = Descriptor.CanonicalSignature;
			Materialized.ParameterDeclarations = Descriptor.ParameterDeclarations;
			Materialized.ReturnDeclaration = Descriptor.ReturnDeclaration;
			Materialized.ReturnKind = Descriptor.ReturnKind;
			Materialized.Provenance = Descriptor.Provenance;
			Materialized.Fingerprint = Descriptor.Fingerprint;
			Materialized.bPluginOwned = Descriptor.bPluginOwned;
			Materialized.Epoch = Epoch;
			if (!RegisterOverride(Materialized))
			{
				AddDiagnostic(FString::Printf(
					TEXT("generated virtual override descriptor rejected during epoch materialization: %s epoch=%llu"),
					*Descriptor.StableId, Epoch));
				return false;
			}
		}
		return true;
	}

	#if WITH_DEV_AUTOMATION_TESTS
	TFunction<void()> FAutoBindOverrideRegistry::PreserveStateForTesting()
	{
		return [this, SavedActiveEpoch = ActiveEpoch,
			SavedLastEpoch = LastEpoch,
			SavedbShuttingDown = bShuttingDown,
			SavedState = State,
			SavedLastLifecycleReason = LastLifecycleReason,
			SavedOverrides = Overrides,
			SavedDiagnostics = Diagnostics,
			SavedReinstancedObjects = ReinstancedObjects,
			SavedbLifecycleTrackingOverflow = bLifecycleTrackingOverflow,
			SavedbInputTriggerEventsInvocationActive = bInputTriggerEventsInvocationActive,
			SavedGenericInvocation = bGenericVoidOverrideInvocationActive,
			RestoreTargets = PreserveGeneratedTargetRegistrationsForTesting()]() mutable
		{
			RestoreTargets();
			ActiveEpoch = MoveTemp(SavedActiveEpoch);
			LastEpoch = MoveTemp(SavedLastEpoch);
			bShuttingDown = MoveTemp(SavedbShuttingDown);
			State = MoveTemp(SavedState);
			LastLifecycleReason = MoveTemp(SavedLastLifecycleReason);
			Overrides = MoveTemp(SavedOverrides);
			Diagnostics = MoveTemp(SavedDiagnostics);
			ReinstancedObjects = MoveTemp(SavedReinstancedObjects);
			bLifecycleTrackingOverflow = MoveTemp(SavedbLifecycleTrackingOverflow);
			bInputTriggerEventsInvocationActive = MoveTemp(SavedbInputTriggerEventsInvocationActive);
			bGenericVoidOverrideInvocationActive = SavedGenericInvocation;
		};
	}

	void FAutoBindOverrideRegistry::ResetForTesting()
	{
		if (!IsInGameThread())
		{
			return;
		}
		StopGeneratedTargetRegistrations();
		ActiveEpoch = 0;
		LastEpoch = 0;
		bShuttingDown = false;
		State = EAutoBindOverrideRegistryState::Closed;
		LastLifecycleReason = EAutoBindLifecycleReason::None;
		Overrides.Empty();
		Diagnostics.Empty();
		ReinstancedObjects.Empty();
		bLifecycleTrackingOverflow = false;
		bGenericVoidOverrideInvocationActive = false;
		bInputTriggerEventsInvocationActive = false;
	}

	EAutoBindOverrideInvocationResult
		FAutoBindOverrideRegistry::RunGenericVoidOverrideRecursionGuardForTesting(
			FGenericVoidOverrideTestCallback Callback)
	{
		if (!IsInGameThread() || !Callback)
		{
			return EAutoBindOverrideInvocationResult::NotExecuted;
		}
		if (bGenericVoidOverrideInvocationActive)
		{
			AddDiagnostic(TEXT("generic void override invocation rejected: recursive-override"));
			return EAutoBindOverrideInvocationResult::Failed;
		}
		bGenericVoidOverrideInvocationActive = true;
		const EAutoBindOverrideInvocationResult Result = Callback();
		bGenericVoidOverrideInvocationActive = false;
		return Result;
	}

	bool FAutoBindOverrideRegistry::ExerciseInputTriggerSupportedEventsCoreProductionRouteForTesting(
		FInputTriggerSupportedEventsTestCallback Callback,
		uint8& OutValue,
		FString& OutDiagnostic)
	{
		if (!IsInGameThread() || !Callback)
		{
			OutValue = 1;
			OutDiagnostic = TEXT("input-trigger-events rejected: callback-unavailable");
			return false;
		}
		return RunInputTriggerSupportedEventsCoreRecursionGuard(Callback, OutValue, OutDiagnostic);
	}
	#endif

	bool IsValidPlanCommentTag(const FString& Tag)
	{
		if (Tag.IsEmpty() || Tag.TrimStartAndEnd().IsEmpty())
		{
			return false;
		}
		return !Tag.Contains(TEXT("\n"))
			&& !Tag.Contains(TEXT("\r"))
			&& !Tag.Contains(TEXT("\\"))
			&& !Tag.Contains(TEXT("/*"))
			&& !Tag.Contains(TEXT("*/"))
			&& !Tag.Contains(TEXT("//"));
	}

	namespace
	{
		int32 GetStageIndex(EAutoBindStage Stage)
		{
			switch (Stage)
			{
			case EAutoBindStage::TypeDeclaration:
				return 0;
			case EAutoBindStage::TypeRelationship:
				return 1;
			case EAutoBindStage::Function:
				return 2;
			case EAutoBindStage::DataMember:
				return 3;
			case EAutoBindStage::Finalize:
				return 4;
			default:
				return INDEX_NONE;
			}
		}

		EAutoBindBindingKind GetExpectedKind(EAutoBindStage Stage)
		{
			switch (Stage)
			{
			case EAutoBindStage::TypeDeclaration:
				return EAutoBindBindingKind::TypeDeclaration;
			case EAutoBindStage::TypeRelationship:
				return EAutoBindBindingKind::TypeRelationship;
			case EAutoBindStage::Function:
				return EAutoBindBindingKind::Function;
			case EAutoBindStage::DataMember:
				return EAutoBindBindingKind::DataMember;
			case EAutoBindStage::Finalize:
				return EAutoBindBindingKind::Finalize;
			default:
				return EAutoBindBindingKind::Unclassified;
			}
		}

		bool IsExecutableEntry(const FAutoBindPlanEntry& Entry)
		{
			return Entry.bEnabled
				&& Entry.bExecutable
				&& Entry.Disposition == EAutoBindDisposition::Executable;
		}

		bool SatisfiesRequirement(const FAutoBindPlanEntry& Entry)
		{
			// Exact Manual/Existing claims are already present in the Runtime and
			// therefore satisfy requirements without becoming executable work.
			return Entry.bEnabled
				&& (IsExecutableEntry(Entry)
					|| (Entry.Disposition == EAutoBindDisposition::Suppressed
						&& (Entry.Source == EAutoBindSource::Manual || Entry.Source == EAutoBindSource::Existing)));
		}

		bool IsAdapterKindCompatible(const FAutoBindPlanEntry& Entry)
		{
			const FString Module = Entry.Module.ToString();
			if (Entry.ScriptModule.IsEmpty() || Entry.ScriptModule != Module)
			{
				return false;
			}
			if (Entry.AdapterKind == TEXT("TypeEvidence"))
			{
				return Entry.Kind == EAutoBindBindingKind::TypeDeclaration
					&& (Module == TEXT("GameplayTags") || Module == TEXT("AssetRegistry")
						|| Module == TEXT("EnhancedInput"));
			}
			if (Entry.AdapterKind == TEXT("GameplayTagsMethod"))
			{
				return Module == TEXT("GameplayTags") && Entry.Kind == EAutoBindBindingKind::Function;
			}
			if (Entry.AdapterKind == TEXT("AssetRegistryMethod"))
			{
				return Module == TEXT("AssetRegistry") && Entry.Kind == EAutoBindBindingKind::Function;
			}
			if (Entry.AdapterKind == TEXT("EnhancedInputMethod"))
			{
				return Module == TEXT("EnhancedInput") && Entry.Kind == EAutoBindBindingKind::Function;
			}
			return false;
		}
	}

	FAutoBindPreflightResult FAutoBindScheduler::Preflight(const FAutoBindPlan& Plan) const
	{
		FAutoBindPreflightResult Result;
		if (!Plan.bEnabled)
		{
			Result.bSuccess = true;
			return Result;
		}

		const int32 EntryCount = Plan.Entries.Num();
		TMap<FString, int32> BindingIndices;
		TMap<FString, int32> RegistrationIndices;
		TArray<TArray<int32>> Dependents;
		TArray<int32> Indegrees;
		TArray<int32> StageIndices;
		Dependents.SetNum(EntryCount);
		Indegrees.Init(0, EntryCount);
		StageIndices.Init(INDEX_NONE, EntryCount);

		for (int32 Index = 0; Index < EntryCount; ++Index)
		{
			const FAutoBindPlanEntry& Entry = Plan.Entries[Index];
			if (IsSoloASBuiltInModule(Entry.Module) || IsSoloASBuiltInModule(FName(*Entry.ScriptModule)))
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("SoloAS built-in modules cannot be AutoBind plan targets: %s/%s"),
					*Entry.Module.ToString(), *Entry.ScriptModule));
			}
			if (Entry.Disposition == EAutoBindDisposition::UnverifiableExisting)
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("unverifiable existing claim: %s"), *Entry.BindingId));
			}
			if (Entry.BindingId.IsEmpty() || Entry.BindingId.TrimStartAndEnd().IsEmpty())
			{
				Result.Diagnostics.Add(TEXT("empty BindingId"));
			}
			else if (BindingIndices.Contains(Entry.BindingId))
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("duplicate BindingId: %s"), *Entry.BindingId));
			}
			else
			{
				BindingIndices.Add(Entry.BindingId, Index);
			}

			if (Entry.RegistrationKey.IsEmpty() || Entry.RegistrationKey.TrimStartAndEnd().IsEmpty())
			{
				if (Entry.Source == EAutoBindSource::GeneratedDirect || Entry.Source == EAutoBindSource::Reflected)
				{
					Result.Diagnostics.Add(FString::Printf(TEXT("missing final AS identity: %s"), *Entry.BindingId));
				}
				else
				{
					Result.Diagnostics.Add(FString::Printf(TEXT("empty RegistrationKey: %s"), *Entry.BindingId));
				}
			}
			else if (RegistrationIndices.Contains(Entry.RegistrationKey))
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("registration key collision: %s"), *Entry.RegistrationKey));
			}
			else
			{
				RegistrationIndices.Add(Entry.RegistrationKey, Index);
			}

			if (Entry.Fingerprint.IsEmpty())
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("empty Fingerprint: %s"), *Entry.BindingId));
			}

			const int32 StageIndex = GetStageIndex(Entry.Stage);
			StageIndices[Index] = StageIndex;
			if (Entry.Kind == EAutoBindBindingKind::Unclassified
				|| StageIndex == INDEX_NONE
				|| Entry.Kind != GetExpectedKind(Entry.Stage))
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("unclassified or stage-mismatched entry: %s"), *Entry.BindingId));
			}

			if (!Entry.GeneratedCommentTagReference.IsEmpty()
				&& !IsValidPlanCommentTag(Entry.GeneratedCommentTagReference))
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("invalid generated comment tag: %s"), *Entry.BindingId));
			}
			if ((Entry.Source == EAutoBindSource::GeneratedDirect || Entry.Source == EAutoBindSource::Reflected)
				&& !IsValidPlanCommentTag(Entry.GeneratedCommentTagReference))
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("missing generated comment tag: %s"), *Entry.BindingId));
			}
			if (Entry.FallbackFor == Entry.BindingId && !Entry.BindingId.IsEmpty())
			{
				Result.Diagnostics.Add(FString::Printf(TEXT("self-referential FallbackFor: %s"), *Entry.BindingId));
			}
		}

		for (int32 Index = 0; Index < EntryCount; ++Index)
		{
			const FAutoBindPlanEntry& Entry = Plan.Entries[Index];
			for (const FString& RequiredId : Entry.Requires)
			{
				const int32* RequiredIndex = BindingIndices.Find(RequiredId);
				if (RequiredId.IsEmpty() || RequiredIndex == nullptr)
				{
					Result.Diagnostics.Add(FString::Printf(TEXT("missing requirement %s for %s"), *RequiredId, *Entry.BindingId));
					continue;
				}

				const FAutoBindPlanEntry& RequiredEntry = Plan.Entries[*RequiredIndex];
				if (!RequiredEntry.bEnabled)
				{
					Result.Diagnostics.Add(FString::Printf(TEXT("disabled dependency %s for %s"), *RequiredId, *Entry.BindingId));
				}
				if (!SatisfiesRequirement(RequiredEntry))
				{
					Result.Diagnostics.Add(FString::Printf(TEXT("non-executable dependency %s for %s"), *RequiredId, *Entry.BindingId));
				}
				if (StageIndices[Index] != INDEX_NONE && StageIndices[*RequiredIndex] != INDEX_NONE
					&& StageIndices[*RequiredIndex] > StageIndices[Index])
				{
					Result.Diagnostics.Add(FString::Printf(TEXT("reverse-stage edge %s requires %s"), *Entry.BindingId, *RequiredId));
				}
				if (StageIndices[Index] == StageIndices[*RequiredIndex])
				{
					Dependents[*RequiredIndex].Add(Index);
					++Indegrees[Index];
				}
			}
		}

		TArray<TArray<int32>> ByStage;
		ByStage.SetNum(5);
		for (int32 Index = 0; Index < EntryCount; ++Index)
		{
			if (StageIndices[Index] != INDEX_NONE)
			{
				ByStage[StageIndices[Index]].Add(Index);
			}
		}
		for (TArray<int32>& StageEntries : ByStage)
		{
			StageEntries.Sort([&Plan](int32 Left, int32 Right)
			{
				return Plan.Entries[Left].BindingId < Plan.Entries[Right].BindingId;
			});
		}

		TArray<bool> Processed;
		Processed.Init(false, EntryCount);
		for (const TArray<int32>& StageEntries : ByStage)
		{
			int32 ProcessedInStage = 0;
			while (ProcessedInStage < StageEntries.Num())
			{
				int32 Selected = INDEX_NONE;
				for (const int32 Candidate : StageEntries)
				{
					if (!Processed[Candidate] && Indegrees[Candidate] == 0)
					{
						Selected = Candidate;
						break;
					}
				}
				if (Selected == INDEX_NONE)
				{
					Result.Diagnostics.Add(TEXT("cycle in same-stage requirements"));
					break;
				}

				Processed[Selected] = true;
				++ProcessedInStage;
				if (IsExecutableEntry(Plan.Entries[Selected]))
				{
					Result.OrderedPlan.Add(Plan.Entries[Selected]);
				}
				for (const int32 Dependent : Dependents[Selected])
				{
					--Indegrees[Dependent];
				}
			}
		}

		if (Result.Diagnostics.Num() > 0)
		{
			Result.bSuccess = false;
			Result.OrderedPlan.Empty();
			return Result;
		}
		Result.bSuccess = true;
		return Result;
	}

	FAutoBindExecutionResult FAutoBindScheduler::Execute(
		const FAutoBindPlan& Plan,
		IAutoBindRegistrationSink& Sink,
		uint64 Epoch
	)
	{
		FAutoBindExecutionResult Result;
		if (!IsInGameThread())
		{
			Result.Diagnostics.Add(TEXT("scheduler execution rejected off game thread"));
			return Result;
		}
		if (!Plan.bEnabled)
		{
			Result.bSuccess = true;
			Result.bSkippedDisabled = true;
			return Result;
		}

		if (const FAutoBindExecutionResult* PreviousResult = EpochResults.Find(Epoch))
		{
			Result = *PreviousResult;
			Result.bAlreadyExecuted = true;
			return Result;
		}

		const FAutoBindPreflightResult PreflightResult = Preflight(Plan);
		if (!PreflightResult.bSuccess)
		{
			Result.Diagnostics = PreflightResult.Diagnostics;
			EpochResults.Add(Epoch, Result);
			return Result;
		}
		// Install a failed placeholder before the first sink call. Besides making a
		// partial failure non-replayable, this makes a reentrant Execute for the same
		// epoch fail closed instead of recursively replaying the plan.
		FAutoBindExecutionResult InFlightResult;
		InFlightResult.Diagnostics.Add(TEXT("epoch execution is in flight"));
		EpochResults.Add(Epoch, InFlightResult);
		for (const FAutoBindPlanEntry& Entry : PreflightResult.OrderedPlan)
		{
			if (!Sink.Register(Entry, Epoch))
			{
				Result.FailureBindingId = Entry.BindingId;
				Result.CommittedCount = Result.ExecutedCount;
				Result.bPartialCommit = Result.ExecutedCount > 0;
				Result.Diagnostics.Add(FString::Printf(TEXT("registration sink rejected %s"), *Entry.BindingId));
				EpochResults[Epoch] = Result;
				return Result;
			}
			++Result.ExecutedCount;
			++Result.CommittedCount;
		}
		Result.bSuccess = true;
		EpochResults[Epoch] = Result;
		return Result;
	}

	void FAutoBindScheduler::ResetEpochsForTesting()
	{
		if (!IsInGameThread())
		{
			return;
		}
		EpochResults.Empty();
	}

	bool FAutoBindMockRegistrationSink::Register(const FAutoBindPlanEntry& Entry, uint64 Epoch)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		FAutoBindMockRegistrationCall Call;
		Call.BindingId = Entry.BindingId;
		Call.Epoch = Epoch;
		Calls.Add(MoveTemp(Call));
		return bAcceptRegistrations && (FailureIndex == INDEX_NONE || Calls.Num() < FailureIndex);
	}

	void FAutoBindMockRegistrationSink::Reset()
	{
		if (!IsInGameThread())
		{
			return;
		}
		Calls.Empty();
		bAcceptRegistrations = true;
		FailureIndex = INDEX_NONE;
	}

	FAutoBindPlanRegistry& FAutoBindPlanRegistry::Get()
	{
		static FAutoBindPlanRegistry Registry;
		return Registry;
	}

	bool IsSoloASBuiltInModule(FName Module)
	{
		static const FName BuiltInModules[] = {
			FName(TEXT("AngelscriptCode")),
			FName(TEXT("AngelscriptEditor")),
			FName(TEXT("AngelscriptLoader")),
			FName(TEXT("SoloASBridge")),
			FName(TEXT("SoloASBridgeEditor")),
			FName(TEXT("SoloASCoreExtensions")),
			FName(TEXT("AngelscriptGAS")),
			FName(TEXT("AngelscriptEnhancedInput")),
			FName(TEXT("AngelscriptManualBindCoreFoundation")),
			FName(TEXT("AngelscriptManualBindCoreAdapter")),
			FName(TEXT("AngelscriptManualBindCoreRegistry")),
			FName(TEXT("AngelscriptAutoBindGenerator")),
			FName(TEXT("AngelscriptAutoBindGenerated")),
			FName(TEXT("AngelscriptAutoBindMcpProvider")),
			FName(TEXT("AngelscriptAutoBindRuntime")),
			FName(TEXT("AngelscriptModKit"))
		};
		for (const FName BuiltInModule : BuiltInModules)
		{
			if (Module == BuiltInModule)
			{
				return true;
			}
		}
		return false;
	}

	bool FAutoBindPlanRegistry::SubmitPlanEntries(const TArray<FAutoBindPlanEntry>& Entries)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (State != EAutoBindPlanState::Collecting)
		{
			AddDiagnostic(TEXT("plan submission rejected after freeze"));
			return false;
		}
		if (Entries.Num() == 0)
		{
			AddDiagnostic(TEXT("empty plan batch rejected"));
			State = EAutoBindPlanState::Failed;
			return false;
		}

		TSet<FString> BindingIds;
		TSet<FString> RegistrationKeys;
		for (const FAutoBindPlanEntry& Existing : Snapshot)
		{
			BindingIds.Add(Existing.BindingId);
			RegistrationKeys.Add(Existing.RegistrationKey);
		}
		for (const FAutoBindPlanEntry& Entry : Entries)
		{
			if (IsSoloASBuiltInModule(Entry.Module) || IsSoloASBuiltInModule(FName(*Entry.ScriptModule)))
			{
				AddDiagnostic(FString::Printf(TEXT("SoloAS built-in modules cannot be AutoBind plan targets: %s/%s"),
					*Entry.Module.ToString(), *Entry.ScriptModule));
				State = EAutoBindPlanState::Failed;
				return false;
			}
			if (Entry.BindingId.IsEmpty() || BindingIds.Contains(Entry.BindingId)
				|| Entry.RegistrationKey.IsEmpty() || RegistrationKeys.Contains(Entry.RegistrationKey)
				|| Entry.Fingerprint.IsEmpty()
				|| (Entry.AdapterKind != TEXT("TypeEvidence")
					&& Entry.AdapterKind != TEXT("GameplayTagsMethod")
					&& Entry.AdapterKind != TEXT("AssetRegistryMethod")
					&& Entry.AdapterKind != TEXT("EnhancedInputMethod"))
				|| !IsAdapterKindCompatible(Entry))
			{
				AddDiagnostic(FString::Printf(TEXT("duplicate or invalid plan identity: %s"), *Entry.BindingId));
				State = EAutoBindPlanState::Failed;
				return false;
			}
			BindingIds.Add(Entry.BindingId);
			RegistrationKeys.Add(Entry.RegistrationKey);
		}
		Snapshot.Append(Entries);
		Snapshot.Sort([](const FAutoBindPlanEntry& Left, const FAutoBindPlanEntry& Right)
		{
			if (Left.Stage != Right.Stage)
			{
				return static_cast<uint16>(Left.Stage) < static_cast<uint16>(Right.Stage);
			}
			return Left.BindingId < Right.BindingId;
		});
		return true;
	}

	bool FAutoBindPlanRegistry::Freeze()
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (State != EAutoBindPlanState::Collecting)
		{
			AddDiagnostic(TEXT("plan freeze rejected after first freeze"));
			return false;
		}
		State = EAutoBindPlanState::Frozen;
		return true;
	}

	void FAutoBindPlanRegistry::ResetForTesting()
	{
		if (!IsInGameThread())
		{
			return;
		}
		State = EAutoBindPlanState::Collecting;
		Snapshot.Empty();
		Diagnostics.Empty();
		CommitRecords.Empty();
	}

	void FAutoBindPlanRegistry::RecordCommit(const FAutoBindPlanEntry& Entry, uint64 Epoch, EAutoBindCommitStatus Status, FString Reason, int32 Order)
	{
		if (!IsInGameThread())
		{
			return;
		}
		FAutoBindCommitRecord Record;
		Record.BindingId = Entry.BindingId;
		Record.RegistrationKey = Entry.RegistrationKey;
		Record.Fingerprint = Entry.Fingerprint;
		Record.Epoch = Epoch;
		Record.Status = Status;
		Record.Reason = MoveTemp(Reason);
		Record.Order = Order;
		CommitRecords.Add(MoveTemp(Record));
	}

	void FAutoBindPlanRegistry::AddDiagnostic(FString Diagnostic)
	{
		if (!IsInGameThread())
		{
			return;
		}
		UE_LOG(LogAngelscriptAutoBindCore, Log, TEXT("%s"), *Diagnostic);
		Diagnostics.Add(MoveTemp(Diagnostic));
	}

	namespace
	{
		bool MakeAdapterRequest(const FAutoBindPlanEntry& Entry, FAdapterBindingRequest& OutRequest)
		{
			if (!IsAdapterKindCompatible(Entry))
			{
				return false;
			}
			OutRequest.BindingId = Entry.BindingId;
			OutRequest.RegistrationKey = Entry.RegistrationKey;
			OutRequest.Fingerprint = Entry.Fingerprint;
			OutRequest.ScriptModule = Entry.ScriptModule;
			OutRequest.ScriptQualifiedName = Entry.ScriptQualifiedName;
			OutRequest.ScriptSignature = Entry.ScriptSignature;
			if (Entry.AdapterKind == TEXT("TypeEvidence"))
			{
				OutRequest.Kind = EAdapterBindingKind::TypeEvidence;
				OutRequest.bTypeEvidence = true;
				return !OutRequest.ScriptQualifiedName.IsEmpty();
			}
			if (Entry.AdapterKind == TEXT("GameplayTagsMethod"))
			{
				OutRequest.Kind = EAdapterBindingKind::GameplayTagsMethod;
				return !OutRequest.ScriptQualifiedName.IsEmpty();
			}
			if (Entry.AdapterKind == TEXT("AssetRegistryMethod"))
			{
				OutRequest.Kind = EAdapterBindingKind::AssetRegistryMethod;
				return !OutRequest.ScriptQualifiedName.IsEmpty();
			}
			if (Entry.AdapterKind == TEXT("EnhancedInputMethod"))
			{
				OutRequest.Kind = EAdapterBindingKind::EnhancedInputMethod;
				return !OutRequest.ScriptQualifiedName.IsEmpty();
			}
			return false;
		}

		class FAdapterPlanSink final : public IAutoBindRegistrationSink
		{
		public:
			TArray<FString> Diagnostics;
			int32 CommittedCount = 0;

			virtual bool Register(const FAutoBindPlanEntry& Entry, uint64 Epoch) override
			{
				FAdapterBindingRequest Request;
				if (!MakeAdapterRequest(Entry, Request))
				{
					Diagnostics.Add(FString::Printf(TEXT("sink request conversion failed: %s"), *Entry.BindingId));
					FAutoBindPlanRegistry::Get().RecordCommit(Entry, Epoch, EAutoBindCommitStatus::Failed, Diagnostics.Last(), CommittedCount);
					return false;
				}
				FString Reason;
				const bool bRegistered = RegisterAutoBindRequest(Request, Epoch, Reason);
				if (!Reason.IsEmpty())
				{
					Diagnostics.Add(FString::Printf(TEXT("sink %s: %s"), *Entry.BindingId, *Reason));
				}
				FAutoBindPlanRegistry::Get().RecordCommit(Entry, Epoch,
					bRegistered ? EAutoBindCommitStatus::Committed
						: (CommittedCount > 0 ? EAutoBindCommitStatus::FailedPartial : EAutoBindCommitStatus::Failed),
					Reason, CommittedCount);
				if (bRegistered)
				{
					++CommittedCount;
				}
				return bRegistered;
			}
		};
	}

#if WITH_EDITOR && !IS_MONOLITHIC
	static TFunction<bool(uint64)> EditorGeneratedBackend;
	bool InstallEditorGeneratedBackend(TFunction<bool(uint64)> Backend)
	{
		if (!IsInGameThread() || !Backend || EditorGeneratedBackend
			|| FAutoBindPlanRegistry::Get().GetState() != EAutoBindPlanState::Collecting) return false;
		EditorGeneratedBackend = MoveTemp(Backend);
		return true;
	}
#endif

	bool ExecuteRegisteredAutoBindPlan(uint64 Epoch)
	{
		FAutoBindPlanRegistry& Registry = FAutoBindPlanRegistry::Get();
		if (Registry.GetState() == EAutoBindPlanState::Succeeded)
		{
#if WITH_EDITOR && !IS_MONOLITHIC
			if (EditorGeneratedBackend && !EditorGeneratedBackend(Epoch))
			{
				Registry.AddDiagnostic(TEXT("Editor generated backend rejected the refreshed binding epoch"));
				Registry.SetState(EAutoBindPlanState::Failed);
				return false;
			}
#endif
			return FAutoBindOverrideRegistry::Get().ActivateEpoch(Epoch)
				&& FAutoBindOverrideRegistry::Get().MaterializeSubmittedGeneratedVirtualOverrides(Epoch);
		}
		// The project switch gates plan probes. Curated plugin descriptors do not
		// require a project plan or a selected Direct module.
		if (!FAutoBindRegistry::Get().IsEnabled())
		{
			if (Registry.GetState() == EAutoBindPlanState::Collecting
				|| Registry.GetState() == EAutoBindPlanState::Frozen)
			{
				if (HasPluginOwnedVirtualOverrides()
					&& (!FAutoBindOverrideRegistry::Get().ActivateEpoch(Epoch)
						|| !FAutoBindOverrideRegistry::Get().MaterializeSubmittedGeneratedVirtualOverrides(Epoch)))
				{
					Registry.SetState(EAutoBindPlanState::Failed);
					return false;
				}
				Registry.SetState(EAutoBindPlanState::Succeeded);
				Registry.AddDiagnostic(TEXT("global auto-bind disabled; execution skipped before adapter probes"));
				return true;
			}
			return Registry.GetState() == EAutoBindPlanState::Succeeded;
		}
		if (!Registry.IsFrozen() && !Registry.Freeze())
		{
			Registry.SetState(EAutoBindPlanState::Failed);
			return false;
		}
		if (Registry.GetState() == EAutoBindPlanState::Running
			|| Registry.GetState() == EAutoBindPlanState::Failed)
		{
			Registry.AddDiagnostic(TEXT("plan execution rejected after terminal/in-flight state"));
			return false;
		}
		FAutoBindPlan Plan;
		Plan.bEnabled = FAutoBindRegistry::Get().IsEnabled();
		Plan.Entries = Registry.GetSnapshot();
		for (FAutoBindPlanEntry& Entry : Plan.Entries)
		{
			const EAutoBindModuleMode ModuleMode = FAutoBindRegistry::Get().GetModuleMode(Entry.Module);
			if (ModuleMode == EAutoBindModuleMode::Off
				|| (ModuleMode == EAutoBindModuleMode::ReflectedOnly
					&& Entry.Source == EAutoBindSource::GeneratedDirect))
			{
				Entry.Disposition = EAutoBindDisposition::Suppressed;
				Entry.bExecutable = false;
				Registry.AddDiagnostic(FString::Printf(TEXT("module mode suppressed direct claim: %s"), *Entry.BindingId));
				Registry.RecordCommit(Entry, Epoch, EAutoBindCommitStatus::SuppressedExisting, TEXT("module mode suppression"), INDEX_NONE);
				continue;
			}
			FAdapterBindingRequest Request;
			if (!MakeAdapterRequest(Entry, Request))
			{
				Registry.AddDiagnostic(FString::Printf(TEXT("adapter request conversion failed: %s"), *Entry.BindingId));
				Registry.SetState(EAutoBindPlanState::Failed);
				return false;
			}
			const FAdapterProbeResult Probe = ProbeAutoBindRequest(Request);
			if (!Probe.Reason.IsEmpty())
			{
				Registry.AddDiagnostic(FString::Printf(TEXT("probe %s: %s"), *Entry.BindingId, *Probe.Reason));
			}
			if (Probe.State == EAdapterProbeState::ExactExisting)
			{
				Entry.Source = EAutoBindSource::Existing;
				Entry.Disposition = EAutoBindDisposition::Suppressed;
				Entry.bExecutable = false;
				Registry.RecordCommit(Entry, Epoch, EAutoBindCommitStatus::SuppressedExisting, Probe.Reason, INDEX_NONE);
			}
			else if (Probe.State == EAdapterProbeState::UnknownOwner)
			{
				Entry.Source = EAutoBindSource::Existing;
				Entry.Disposition = EAutoBindDisposition::Suppressed;
				Entry.bExecutable = false;
				Registry.AddDiagnostic(FString::Printf(TEXT("unknown owner suppressed: %s"), *Entry.BindingId));
				Registry.RecordCommit(Entry, Epoch, EAutoBindCommitStatus::SuppressedExisting, Probe.Reason, INDEX_NONE);
			}
			else if (Probe.State == EAdapterProbeState::InvalidRequest
				|| Probe.State == EAdapterProbeState::Unsupported
				|| (Request.bTypeEvidence && Probe.State == EAdapterProbeState::Missing))
			{
				Registry.SetState(EAutoBindPlanState::Failed);
				return false;
			}
		}

		FAutoBindScheduler Scheduler;
		const FAutoBindPreflightResult Preflight = Scheduler.Preflight(Plan);
		if (!Preflight.bSuccess)
		{
			for (const FString& Diagnostic : Preflight.Diagnostics)
			{
				Registry.AddDiagnostic(FString::Printf(TEXT("preflight: %s"), *Diagnostic));
			}
			Registry.SetState(EAutoBindPlanState::Failed);
			return false;
		}
		Registry.SetState(EAutoBindPlanState::Running);
		FAdapterPlanSink Sink;
		const FAutoBindExecutionResult Execution = Scheduler.Execute(Plan, Sink, Epoch);
		for (const FString& Diagnostic : Sink.Diagnostics)
		{
			Registry.AddDiagnostic(Diagnostic);
		}
		for (const FString& Diagnostic : Execution.Diagnostics)
		{
			Registry.AddDiagnostic(FString::Printf(TEXT("execution: %s"), *Diagnostic));
		}
		if (!Execution.bSuccess)
		{
			Registry.AddDiagnostic(FString::Printf(
				TEXT("terminal failure epoch=%llu committed=%d failed=%s partial=%s; no Runtime unregister"),
				Epoch,
				Execution.CommittedCount,
				*Execution.FailureBindingId,
				Execution.bPartialCommit ? TEXT("true") : TEXT("false")));
		}
#if WITH_EDITOR && !IS_MONOLITHIC
		if (Execution.bSuccess && EditorGeneratedBackend && !EditorGeneratedBackend(Epoch))
		{
			Registry.AddDiagnostic(TEXT("Editor generated backend registration failed; restart after correcting inputs"));
			Registry.SetState(EAutoBindPlanState::Failed);
			return false;
		}
#endif
		if (Execution.bSuccess && !FAutoBindOverrideRegistry::Get().ActivateEpoch(Epoch))
		{
			Registry.AddDiagnostic(TEXT("override registry rejected the completed binding epoch"));
			Registry.SetState(EAutoBindPlanState::Failed);
			return false;
		}
		if (Execution.bSuccess
			&& !FAutoBindOverrideRegistry::Get().MaterializeSubmittedGeneratedVirtualOverrides(Epoch))
		{
			Registry.AddDiagnostic(TEXT("override registry rejected submitted generated virtual descriptors"));
			Registry.SetState(EAutoBindPlanState::Failed);
			return false;
		}
		Registry.SetState(Execution.bSuccess ? EAutoBindPlanState::Succeeded : EAutoBindPlanState::Failed);
		return Execution.bSuccess;
	}

	FAutoBindRegistry& FAutoBindRegistry::Get()
	{
		static FAutoBindRegistry Registry;
		return Registry;
	}

	void FAutoBindRegistry::ResetConfiguration()
	{
		bEnableAutoBind = false;
		GeneratedCommentTag.Reset();
		ModuleEnabled.Empty();
		ModuleModes.Empty();
		for (const auto& Module : ConfiguredModules())
		{
			ModuleEnabled.Add(Module.Key, false);
			ModuleModes.Add(Module.Key, EAutoBindModuleMode::Off);
		}
		Records.Empty();
		Diagnostics.Empty();
		LastDiagnostic = FAutoBindDiagnostic{};
		NextGeneration = 1;
	}

	bool FAutoBindRegistry::ApplyParsedConfig(
		const FAutoBindParsedConfig& Parsed,
		bool bOverlay,
		const FString& SourceDescription)
	{
		if (!bOverlay)
		{
			bEnableAutoBind = Parsed.bEnableAutoBind;
			GeneratedCommentTag = Parsed.GeneratedCommentTag;
			ModuleEnabled = Parsed.ModuleEnabled;
			ModuleModes = Parsed.ModuleModes;
		}
		else
		{
			const FString GlobalSection(ConfigSection);
			if (Parsed.ExplicitKeys.Contains(GlobalSection + TEXT("::bEnableAutoBind")))
			{
				bEnableAutoBind = Parsed.bEnableAutoBind;
			}
			if (Parsed.ExplicitKeys.Contains(GlobalSection + TEXT("::GeneratedCommentTag")))
			{
				GeneratedCommentTag = Parsed.GeneratedCommentTag;
			}
			for (const TPair<FName, bool>& Entry : Parsed.ModuleEnabled)
			{
				ModuleEnabled.Add(Entry.Key, Entry.Value);
			}
			for (const TPair<FName, EAutoBindModuleMode>& Entry : Parsed.ModuleModes)
			{
				ModuleModes.Add(Entry.Key, Entry.Value);
			}
		}

		Records.Empty();
		Diagnostics.Empty();
		LastDiagnostic = FAutoBindDiagnostic{};
		NextGeneration = 1;
		const FAdapterCapabilities Capabilities = GetAdapterCapabilities();
		UE_LOG(
			LogAngelscriptAutoBindCore,
			Log,
			TEXT("Loaded AngelscriptAutoBind config: source=%s, bEnableAutoBind=%s, reflected-dispatch=%s, generated-direct=%s"),
			*SourceDescription,
			bEnableAutoBind ? TEXT("true") : TEXT("false"),
			Capabilities.bReflectedDispatch ? TEXT("available") : TEXT("unavailable"),
			Capabilities.bGeneratedDirect ? TEXT("available") : TEXT("unavailable")
		);
		return true;
	}

	void FAutoBindRegistry::LoadConfig()
	{
		if (!IsInGameThread())
		{
			return;
		}
		ResetConfiguration();
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AngelscriptManualBindCore"));
		if (!Plugin.IsValid())
		{
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("AngelscriptAutoBind plugin was not found; configuration disabled"));
			return;
		}
		const FString Filename = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Config"), TEXT("DefaultAngelscriptManualBindCore.ini"));
		if (!LoadConfig(Filename))
		{
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("AngelscriptAutoBind configuration failed; configuration disabled"));
		}
	}

	bool FAutoBindRegistry::LoadConfig(const FString& IniFilename)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		ProjectConfiguredModules.Reset();
		bProjectRuntimeOnly = false;
		ResetConfiguration();
		FString Text;
		if (IniFilename.IsEmpty() || !FFileHelper::LoadFileToString(Text, *IniFilename))
		{
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Unable to load AngelscriptAutoBind plugin configuration: %s"), *IniFilename);
			return false;
		}

		FAutoBindParsedConfig PluginConfig;
		FString ParseError;
		if (!ParseConfigText(Text, PluginConfig, ParseError, true))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Invalid plugin configuration: %s"), *ParseError);
			return false;
		}
		ApplyParsedConfig(PluginConfig, false, FString::Printf(TEXT("plugin baseline (%s)"), *IniFilename));
        // AutoBind is opt-in through the plugin; a project override can still disable it.
        const TSharedPtr<IPlugin> AutoBindPlugin = IPluginManager::Get().FindPlugin(TEXT("AngelscriptAutoBind"));
        const bool bAutoBindPluginEnabled = AutoBindPlugin.IsValid() && AutoBindPlugin->IsEnabled();
        if (bAutoBindPluginEnabled) bEnableAutoBind = true;

		const FString ProjectFilename = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultAngelscriptAutoBind.ini"));
		if (!IFileManager::Get().FileExists(*ProjectFilename))
		{
			return true;
		}

		FString ProjectText;
		if (!FFileHelper::LoadFileToString(ProjectText, *ProjectFilename))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Unable to load AngelscriptAutoBind project override: %s"), *ProjectFilename);
			return false;
		}
		FString ModuleListText;
		#if WITH_EDITOR
		const FString EditorModuleList = FPaths::ProjectConfigDir() / TEXT("AngelscriptAutoBind/AutoBindModules.ini");
		if (IFileManager::Get().FileExists(*EditorModuleList))
			FFileHelper::LoadFileToString(ModuleListText, *EditorModuleList);
		else
#endif
			FFileHelper::LoadFileToString(ModuleListText, *FPaths::Combine(FPaths::ProjectPluginsDir(), TEXT("AngelscriptProjectBindings/Config/AutoBindModules.ini")));
		if (!LoadProjectModules(ProjectText, ModuleListText, ParseError))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Invalid project module list: %s"), *ParseError);
			return false;
		}
		if (ProjectConfiguredModules.IsSet())
		{
			ResetConfiguration();
            bEnableAutoBind = bAutoBindPluginEnabled;
			GeneratedCommentTag = PluginConfig.GeneratedCommentTag;
		}
		FAutoBindParsedConfig ProjectConfig;
		if (!ParseConfigText(ProjectText, ProjectConfig, ParseError, false))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Invalid project configuration override: %s"), *ParseError);
			return false;
		}
		ApplyParsedConfig(ProjectConfig, true, FString::Printf(TEXT("project override (%s)"), *ProjectFilename));
		return true;
	}

	bool RegisterProjectBindings(uint32 SupportVersion, const FString& ProjectConfigText,
		const FString& ModuleListText, FString& OutReason)
	{
		OutReason.Reset();
		if (!IsInGameThread())
		{
			OutReason = TEXT("project bindings must register on the game thread");
			return false;
		}
		FAutoBindRegistry& Registry = FAutoBindRegistry::Get();
		if (FAutoBindPlanRegistry::Get().GetState() != EAutoBindPlanState::Collecting
			|| !FAutoBindPlanRegistry::Get().GetSnapshot().IsEmpty() || Registry.GetRegistrationCount() != 0)
		{
			OutReason = TEXT("project config must register before binding claims and epoch execution");
			return false;
		}
		ProjectConfiguredModules = TMap<FName, bool>();
		bProjectRuntimeOnly = false;
		Registry.ResetConfiguration();
		if (SupportVersion != ProjectBindingsSupportVersion)
		{
			OutReason = TEXT("AutoBind support ABI mismatch; regenerate project bindings");
			return false;
		}
		if (!LoadProjectModules(ProjectConfigText, ModuleListText, OutReason)) return false;
		// Compiled project output never falls back to the legacy module whitelist.
		FConfigFile Selection;
		Selection.ProcessInputFileContents(ProjectConfigText, TEXT("AutoBind compiled project config"));
		if (!Selection.Contains(TEXT("AngelscriptAutoBind.Project")))
		{
			OutReason = TEXT("compiled project selection is missing; regenerate project bindings");
			return false;
		}
		Registry.ResetConfiguration();
        const TSharedPtr<IPlugin> AutoBindPlugin = IPluginManager::Get().FindPlugin(TEXT("AngelscriptAutoBind"));
        Registry.bEnableAutoBind = AutoBindPlugin.IsValid() && AutoBindPlugin->IsEnabled();
		Registry.GeneratedCommentTag = TEXT("CS.AngelscriptAutoBind.Generated");
		FAutoBindParsedConfig Parsed;
		if (!ParseConfigText(ProjectConfigText, Parsed, OutReason, false))
		{
			Registry.ResetConfiguration();
			return false;
		}
		Registry.ApplyParsedConfig(Parsed, true, TEXT("compiled project bindings"));
		return true;
	}

	bool FAutoBindRegistry::LoadConfigTextForTesting(const FString& ConfigText)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		ProjectConfiguredModules.Reset();
		bProjectRuntimeOnly = false;
		FAutoBindParsedConfig Parsed;
		FString ParseError;
		if (!ParseConfigText(ConfigText, Parsed, ParseError, true))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Invalid plugin configuration: %s"), *ParseError);
			return false;
		}

		return ApplyParsedConfig(Parsed, false, TEXT("plugin baseline (testing text)"));
	}

	#if WITH_DEV_AUTOMATION_TESTS
	bool FAutoBindRegistry::LoadConfigLayersForTesting(
		const FString& PluginConfigText,
		const FString& ProjectConfigText)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		ProjectConfiguredModules.Reset();
		bProjectRuntimeOnly = false;
		ResetConfiguration();
		FAutoBindParsedConfig PluginConfig;
		FString ParseError;
		if (!ParseConfigText(PluginConfigText, PluginConfig, ParseError, true))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Invalid plugin configuration: %s"), *ParseError);
			return false;
		}
		ApplyParsedConfig(PluginConfig, false, TEXT("plugin baseline (testing text)"));
		if (ProjectConfigText.IsEmpty())
		{
			return true;
		}
		FAutoBindParsedConfig ProjectConfig;
		if (!ParseConfigText(ProjectConfigText, ProjectConfig, ParseError, false))
		{
			ResetConfiguration();
			UE_LOG(LogAngelscriptAutoBindCore, Error, TEXT("Invalid project configuration override: %s"), *ParseError);
			return false;
		}
		ApplyParsedConfig(ProjectConfig, true, TEXT("project override (testing text)"));
		return true;
	}
	#endif

	bool FAutoBindRegistry::HasAnyDirectModule() const
	{
		for (const TPair<FName, EAutoBindModuleMode>& Entry : ModuleModes)
		{
			if (Entry.Value == EAutoBindModuleMode::Direct
				&& GetModuleMode(Entry.Key) == EAutoBindModuleMode::Direct)
			{
				return true;
			}
		}
		return false;
	}

	EAutoBindModuleMode FAutoBindRegistry::GetModuleMode(FName Module) const
	{
		if (IsSoloASBuiltInModule(Module))
		{
			return EAutoBindModuleMode::Off;
		}
		if (bProjectRuntimeOnly && ConfiguredModules().FindRef(Module)) return EAutoBindModuleMode::Off;
		#if WITH_EDITOR
		// Match Runtime's owner-type availability, including commandlets and simulate-cooked mode.
		if (ConfiguredModules().FindRef(Module) && !FAngelscriptManager::bUseEditorScripts)
			return EAutoBindModuleMode::Off;
		#else
		if (ConfiguredModules().FindRef(Module)) return EAutoBindModuleMode::Off;
		#endif
		const EAutoBindModuleMode* Mode = ModuleModes.Find(Module);
		const bool* bEnabled = ModuleEnabled.Find(Module);
		return Mode != nullptr && (bEnabled == nullptr || *bEnabled) ? *Mode : EAutoBindModuleMode::Off;
	}

	bool FAutoBindRegistry::IsSourceAllowed(
		FName Module,
		EAutoBindSource Source,
		FString& OutReason
	) const
	{
		if (IsSoloASBuiltInModule(Module))
		{
			OutReason = TEXT("SoloAS built-in modules are not AutoBind sources or targets");
			return false;
		}
		if (!bEnableAutoBind)
		{
			OutReason = TEXT("automatic binding and claim recording disabled by bEnableAutoBind");
			return false;
		}

		if (Source == EAutoBindSource::Manual || Source == EAutoBindSource::Existing)
		{
			OutReason = TEXT("manual claim");
			return true;
		}

		const EAutoBindModuleMode Mode = GetModuleMode(Module);
		if (Mode == EAutoBindModuleMode::Off)
		{
			OutReason = TEXT("target module mode is Off");
			return false;
		}
		if (Mode == EAutoBindModuleMode::ReflectedOnly && Source != EAutoBindSource::ReflectedDispatch)
		{
			OutReason = TEXT("target module mode is ReflectedOnly");
			return false;
		}
		if (Mode == EAutoBindModuleMode::Direct
			&& Source != EAutoBindSource::GeneratedDirect
			&& Source != EAutoBindSource::ReflectedDispatch)
		{
			OutReason = TEXT("target module mode does not accept this automatic source");
			return false;
		}

		OutReason = TEXT("automatic claim allowed by module mode");
		return true;
	}

	bool FAutoBindRegistry::TryRegister(FName Module, FName Symbol, EAutoBindSource Source)
	{
		if (!IsInGameThread())
		{
			return false;
		}
		FString PolicyReason;
		const FString Key = MakeRecordKey(Module, Symbol);
		const FAutoBindRecord* Existing = Records.Find(Key);
		const EAutoBindSource ExistingSource = Existing != nullptr
			? Existing->Source
			: EAutoBindSource::ReflectedDispatch;

		if (!IsSourceAllowed(Module, Source, PolicyReason))
		{
			AddDiagnostic(Module, Symbol, Source, ExistingSource, false, MoveTemp(PolicyReason));
			return false;
		}

		if (Existing != nullptr && GetSourcePriority(Existing->Source) >= GetSourcePriority(Source))
		{
			const FString Reason = FString::Printf(
				TEXT("conservative conflict suppression: existing %s claim outranks or equals %s"),
				GetSourceName(Existing->Source),
				GetSourceName(Source)
			);
			AddDiagnostic(Module, Symbol, Source, Existing->Source, false, Reason);
			return false;
		}

		FAutoBindRecord Record;
		Record.Module = Module;
		Record.Symbol = Symbol;
		Record.Source = Source;
		Record.Generation = NextGeneration++;
		Records.Add(Key, Record);

		const FString Reason = Existing == nullptr
			? FString::Printf(TEXT("accepted %s claim"), GetSourceName(Source))
			: FString::Printf(
				TEXT("accepted %s claim over lower-priority %s claim"),
				GetSourceName(Source),
				GetSourceName(ExistingSource)
			);
		AddDiagnostic(Module, Symbol, Source, ExistingSource, true, Reason);
		return true;
	}

	bool FAutoBindRegistry::RejectRegistration(const FAutoBindRecord& Claim, const TOptional<FAutoBindRecord>& Previous)
	{
		if (!IsInGameThread()) return false;
		const FString Key = MakeRecordKey(Claim.Module, Claim.Symbol);
		const FAutoBindRecord* Current = Records.Find(Key);
		if (!Current || Current->Generation != Claim.Generation || Current->Source != Claim.Source) return false;
		if (Previous.IsSet())
		{
			if (Previous->Module != Claim.Module || Previous->Symbol != Claim.Symbol) return false;
			Records.Add(Key, Previous.GetValue());
		}
		else Records.Remove(Key);
		AddDiagnostic(Claim.Module, Claim.Symbol, Claim.Source,
			Previous.IsSet() ? Previous->Source : EAutoBindSource::ReflectedDispatch, false,
			TEXT("registration failed; claim rolled back"));
		return true;
	}

	const FAutoBindRecord* FAutoBindRegistry::Find(FName Module, FName Symbol) const
	{
		return Records.Find(MakeRecordKey(Module, Symbol));
	}

	#if WITH_DEV_AUTOMATION_TESTS
	TFunction<void()> FAutoBindRegistry::PreserveStateForTesting()
	{
		return [this, SavedbEnableAutoBind = bEnableAutoBind,
			SavedGeneratedCommentTag = GeneratedCommentTag,
			SavedModuleEnabled = ModuleEnabled,
			SavedModuleModes = ModuleModes,
			SavedRecords = Records,
			SavedDiagnostics = Diagnostics,
			SavedLastDiagnostic = LastDiagnostic,
			SavedNextGeneration = NextGeneration,
			SavedProjectModules = ProjectConfiguredModules, SavedRuntimeOnly = bProjectRuntimeOnly,
			SavedPlan = FAutoBindPlanRegistry::Get(),
			RestoreOverrides = FAutoBindOverrideRegistry::Get().PreserveStateForTesting()]() mutable
		{
			RestoreOverrides();
			bEnableAutoBind = MoveTemp(SavedbEnableAutoBind);
			GeneratedCommentTag = MoveTemp(SavedGeneratedCommentTag);
			ModuleEnabled = MoveTemp(SavedModuleEnabled);
			ModuleModes = MoveTemp(SavedModuleModes);
			Records = MoveTemp(SavedRecords);
			Diagnostics = MoveTemp(SavedDiagnostics);
			LastDiagnostic = MoveTemp(SavedLastDiagnostic);
			NextGeneration = MoveTemp(SavedNextGeneration);
			ProjectConfiguredModules = MoveTemp(SavedProjectModules);
			bProjectRuntimeOnly = SavedRuntimeOnly;
			FAutoBindPlanRegistry::Get() = MoveTemp(SavedPlan);
		};
	}

	void FAutoBindRegistry::ResetForTesting()
	{
		if (!IsInGameThread())
		{
			return;
		}
		ProjectConfiguredModules.Reset();
		bProjectRuntimeOnly = false;
		ResetConfiguration();
		// This is deliberately the only production-visible reset of the
		// override registry. Module shutdown uses BeginShutdown instead so a
		// later config reload cannot reopen the sealed execution lane.
		FAutoBindOverrideRegistry::Get().ResetForTesting();
	}
	#endif

	#if WITH_DEV_AUTOMATION_TESTS
	void FAutoBindRegistry::SetEnabledForTesting(bool bEnabled)
	{
		if (!IsInGameThread())
		{
			return;
		}
		bEnableAutoBind = bEnabled;
	}

	void FAutoBindRegistry::SetModuleModeForTesting(FName Module, EAutoBindModuleMode Mode)
	{
		if (!IsInGameThread())
		{
			return;
		}
		ModuleModes.Add(Module, Mode);
		ModuleEnabled.Add(Module, true);
	}
	#endif

	int32 FAutoBindRegistry::GetSourcePriority(EAutoBindSource Source)
	{
		switch (Source)
		{
		case EAutoBindSource::Manual:
			return 4;
		case EAutoBindSource::Existing:
			return 3;
		case EAutoBindSource::GeneratedDirect:
			return 2;
		case EAutoBindSource::Reflected:
			return 1;
		default:
			return 0;
		}
	}

	const TCHAR* FAutoBindRegistry::GetSourceName(EAutoBindSource Source)
	{
		switch (Source)
		{
		case EAutoBindSource::Manual:
			return TEXT("manual");
		case EAutoBindSource::Existing:
			return TEXT("existing");
		case EAutoBindSource::GeneratedDirect:
			return TEXT("generated-direct");
		case EAutoBindSource::Reflected:
			return TEXT("reflected");
		default:
			return TEXT("unknown");
		}
	}

	const TCHAR* FAutoBindRegistry::GetModuleModeName(EAutoBindModuleMode Mode)
	{
		switch (Mode)
		{
		case EAutoBindModuleMode::Off:
			return TEXT("Off");
		case EAutoBindModuleMode::Direct:
			return TEXT("Direct");
		case EAutoBindModuleMode::ReflectedOnly:
			return TEXT("ReflectedOnly");
		default:
			return TEXT("Off");
		}
	}

	void FAutoBindRegistry::AddDiagnostic(
		FName Module,
		FName Symbol,
		EAutoBindSource CandidateSource,
		EAutoBindSource ExistingSource,
		bool bAccepted,
		FString Reason
	)
	{
		FAutoBindDiagnostic Diagnostic;
		Diagnostic.Module = Module;
		Diagnostic.Symbol = Symbol;
		Diagnostic.CandidateSource = CandidateSource;
		Diagnostic.ExistingSource = ExistingSource;
		Diagnostic.bAccepted = bAccepted;
		Diagnostic.Reason = MoveTemp(Reason);
		LastDiagnostic = Diagnostic;
		Diagnostics.Add(Diagnostic);

		UE_LOG(
			LogAngelscriptAutoBindCore,
			Verbose,
			TEXT("%s %s::%s (%s): %s"),
			bAccepted ? TEXT("accepted") : TEXT("suppressed"),
			*Module.ToString(),
			*Symbol.ToString(),
			GetSourceName(CandidateSource),
			*Diagnostic.Reason
		);
	}
}

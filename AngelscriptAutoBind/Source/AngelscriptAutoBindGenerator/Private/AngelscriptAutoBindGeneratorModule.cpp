// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "Modules/ModuleManager.h"
#include "AngelscriptAutoBindDynamicNative.h"
#include "AngelscriptAutoBindSettings.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "ISettingsContainer.h"
#include "ISettingsCategory.h"
#include "PropertyEditorModule.h"
#include "ISettingsModule.h"
#include "ToolMenus.h"
#include "Async/Async.h"
#include "HAL/PlatformProcess.h"
#include "Dom/JsonObject.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Base64.h"
#include "Misc/MessageDialog.h"
#include "Misc/MonitoredProcess.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/ConfigCacheIni.h"
#include "HAL/FileManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Views/SListView.h"
#include "IDesktopPlatform.h"
#include "DesktopPlatformModule.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Misc/AutomationTest.h"

namespace AutoBindSettings
{
const TCHAR* ProjectSection = TEXT("AngelscriptAutoBind.Project");
FString PythonExecutable()
{
#if PLATFORM_WINDOWS
    const FString PythonRoot = FPaths::ConvertRelativePathToFull(FPaths::EngineDir() / TEXT("Binaries/ThirdParty/Python3"));
    const FString Direct = PythonRoot / TEXT("Win64/python.exe");
    if (FPaths::FileExists(Direct))
    {
        return Direct;
    }
    TArray<FString> VersionDirs;
    IFileManager::Get().FindFiles(VersionDirs, *(PythonRoot / TEXT("*")), false, true);
    VersionDirs.Sort([](const FString& A, const FString& B) { return A > B; });
    for (const FString& Dir : VersionDirs)
    {
        const FString Candidate = PythonRoot / Dir / TEXT("Win64/python.exe");
        if (FPaths::FileExists(Candidate))
        {
            return Candidate;
        }
    }
    return TEXT("python.exe");
#else
    return TEXT("python3");
#endif
}
FString ConfigPath() { return FPaths::ProjectConfigDir() / TEXT("DefaultAngelscriptAutoBind.ini"); }

TSharedPtr<FJsonObject> ReadJson(const FString& Path)
{
    FString Text;
    TSharedPtr<FJsonObject> Object;
    if (FFileHelper::LoadFileToString(Text, *Path))
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object);
    return Object;
}

FString RefreshArguments()
{
    const FString Tool = IPluginManager::Get().FindPlugin(TEXT("AngelscriptAutoBind"))->GetBaseDir()
        / TEXT("Build/AutoBindBuildTool/project_bindings.py");
    return FString::Printf(TEXT("-B \"%s\" refresh --project-root \"%s\" --engine-root \"%s\""),
        *Tool, *FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), *FPaths::ConvertRelativePathToFull(FPaths::RootDir()));
}

void SetSelection(FConfigFile& Config, const TArray<FString>& Plugins, const TArray<FString>& EngineModules)
{
    bool bEnabled;
    if (!Config.GetBool(TEXT("AngelscriptAutoBind"), TEXT("bEnableAutoBind"), bEnabled))
        Config.SetBool(TEXT("AngelscriptAutoBind"), TEXT("bEnableAutoBind"), true);
    Config.SetString(ProjectSection, TEXT("SchemaVersion"), TEXT("1"));
    FString Policy;
    if (!Config.GetString(ProjectSection, TEXT("TargetPolicy"), Policy))
        Config.SetString(ProjectSection, TEXT("TargetPolicy"), TEXT("RuntimeAndEditor"));
    Config.SetString(ProjectSection, TEXT("Plugins"), *FString::Join(Plugins, TEXT(",")));
    Config.SetString(ProjectSection, TEXT("EngineModules"), *FString::Join(EngineModules, TEXT(",")));
}

bool StaticArguments(const FJsonObject& Manifest, FString& Arguments)
{
    const TSharedPtr<FJsonObject>* Project = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
    FString Name, Target, Type, Platform, Configuration;
    if (!Manifest.TryGetObjectField(TEXT("projectBindings"), Project)
        || !(*Project)->TryGetArrayField(TEXT("inputs"), Inputs) || Inputs->IsEmpty()
        || !Manifest.TryGetStringField(TEXT("project"), Name)
        || !Manifest.TryGetStringField(TEXT("target"), Target)
        || !Manifest.TryGetStringField(TEXT("targetType"), Type) || Type != TEXT("Editor")
        || !Manifest.TryGetStringField(TEXT("platform"), Platform)
        || !Manifest.TryGetStringField(TEXT("configuration"), Configuration)) return false;
    // Configure appends its authenticated generation input list after plan/tool inputs.
    const auto Last = Inputs->Last()->AsObject();
    FString InputList, Root;
    if (!Last.IsValid() || !Last->TryGetStringField(TEXT("path"), InputList)
        || !Last->TryGetStringField(TEXT("root"), Root) || Root != TEXT("project")
        || !FPaths::IsRelative(InputList) || InputList.Contains(TEXT(".."))) return false;
    const FString Tool = IPluginManager::Get().FindPlugin(TEXT("AngelscriptAutoBind"))->GetBaseDir()
        / TEXT("Build/AutoBindBuildTool/project_bindings.py");
    Arguments = FString::Printf(TEXT("-B \"%s\" --project-root \"%s\" --engine-root \"%s\" --project-name \"%s\" --target \"%s\" --target-type Editor --platform \"%s\" --configuration \"%s\" --input-list \"%s\" --build-static"),
        *Tool, *FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), *FPaths::ConvertRelativePathToFull(FPaths::RootDir()),
        *Name, *Target, *Platform, *Configuration, *InputList);
    return true;
}

FString SymbolLine(const FJsonObject& Symbol, const FString& Target)
{
    auto Field = [&Symbol](const TCHAR* Name) { FString Value; Symbol.TryGetStringField(Name, Value); return Value; };
    FString State = Field(TEXT("status"));
    FString Reason = Field(TEXT("statusReason"));
    if (State.IsEmpty()) State = Field(TEXT("disposition"));
    if (Reason.IsEmpty()) Reason = Field(TEXT("reason"));
    const TArray<TSharedPtr<FJsonValue>>* Reasons = nullptr;
    if (Symbol.TryGetArrayField(TEXT("unsupportedReasons"), Reasons))
        for (const auto& Value : *Reasons) Reason += TEXT(" ") + Value->AsString();
    const TArray<TSharedPtr<FJsonValue>>* Sources = nullptr;
    FString SourceText;
    if (Symbol.TryGetArrayField(TEXT("sources"), Sources))
        for (const auto& Source : *Sources) SourceText += Source->AsString() + TEXT(" ");
    if (Reason.IsEmpty()) Reason = TEXT("No activation evidence in this classifier report; inspect the published script declaration.");
    return Target + TEXT(" | ") + Field(TEXT("declaringModule")) + TEXT(" | ")
        + Field(TEXT("canonicalName")) + TEXT(" ") + Field(TEXT("nativeSignature"))
        + TEXT(" | ") + State + TEXT(" | ") + Reason + TEXT(" | sources: ") + SourceText;
}
}


class FAutoBindSettingsCustomization : public IDetailCustomization
{
    TSharedPtr<FConfigFile> Config;
    TSharedPtr<TArray<FString>> Selected;
    TSharedPtr<TArray<FString>> Engines;
    TFunction<TSharedRef<SWidget>()> BuildActions;

    bool Save(const FConfigFile& Next)
    {
        FConfigFile Copy = Next;
        Copy.Dirty = true;
        if (!Copy.Write(AutoBindSettings::ConfigPath()))
        {
            FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Cannot save Config/DefaultAngelscriptAutoBind.ini. Make it writable and retry.")));
            return false;
        }
        *Config = MoveTemp(Copy);
        return true;
    }

    static TArray<FString> Modules(const TSharedRef<IPlugin>& Plugin)
    {
        TArray<FString> Result;
        const auto& Descriptor = Plugin->GetDescriptor();
        if ((Descriptor.bHasExplicitPlatforms && Descriptor.SupportedTargetPlatforms.IsEmpty())
            || (!Descriptor.SupportedTargetPlatforms.IsEmpty() && !Descriptor.SupportedTargetPlatforms.Contains(TEXT("Win64")))) return Result;
        for (const auto& Module : Descriptor.Modules)
        {
            const auto Type = Module.Type;
            const bool bRuntime = Type == EHostType::Runtime || Type == EHostType::RuntimeNoCommandlet || Type == EHostType::RuntimeAndProgram;
            const bool bEditor = Type == EHostType::Editor || Type == EHostType::EditorNoCommandlet || Type == EHostType::EditorAndProgram || Type == EHostType::UncookedOnly;
            if ((!bRuntime && !bEditor && Type != EHostType::DeveloperTool)
                || (!Module.PlatformAllowList.IsEmpty() && !Module.PlatformAllowList.Contains(TEXT("Win64")))
                || Module.PlatformDenyList.Contains(TEXT("Win64"))
                || (!Module.TargetConfigurationAllowList.IsEmpty() && !Module.TargetConfigurationAllowList.Contains(EBuildConfiguration::Development))
                || Module.TargetConfigurationDenyList.Contains(EBuildConfiguration::Development)) continue;
            const auto Allows = [&Module](EBuildTargetType Target)
            { return (Module.TargetAllowList.IsEmpty() || Module.TargetAllowList.Contains(Target)) && !Module.TargetDenyList.Contains(Target); };
            if (Allows(EBuildTargetType::Editor) || (bRuntime && Allows(EBuildTargetType::Game))) Result.AddUnique(Module.Name.ToString());
        }
        return Result;
    }

    static bool IsCorePreset(const TSharedRef<IPlugin>& Plugin)
    {
        if (!FPaths::IsUnderDirectory(Plugin->GetDescriptorFileName(), FPaths::EngineDir() / TEXT("Plugins"))) return false;
        FString Relative = Plugin->GetDescriptorFileName();
        FPaths::MakePathRelativeTo(Relative, *(FPaths::EngineDir() / TEXT("Plugins")));
        TArray<FString> Parts;
        Relative.ParseIntoArray(Parts, TEXT("/"), true);
        for (int32 Index = 0; Index + 1 < Parts.Num(); ++Index)
            if (Parts[Index].Equals(TEXT("Marketplace"), ESearchCase::IgnoreCase)
                || Parts[Index].Equals(TEXT("ThirdParty"), ESearchCase::IgnoreCase)
                || Parts[Index].Equals(TEXT("Third-Party"), ESearchCase::IgnoreCase)) return false;
        if (Plugin->GetDescriptor().EnabledByDefault != EPluginEnabledByDefault::Enabled) return false;
        for (const auto& Module : Plugin->GetDescriptor().Modules)
        {
            const auto Type = Module.Type;
            if (Type == EHostType::Runtime || Type == EHostType::RuntimeNoCommandlet || Type == EHostType::RuntimeAndProgram
                || Type == EHostType::Editor || Type == EHostType::EditorNoCommandlet || Type == EHostType::EditorAndProgram
                || Type == EHostType::UncookedOnly) return true;
        }
        return false;
    }

public:
    static void SetPlugin(FConfigFile& Next, TArray<FString>& Names, const TSharedRef<IPlugin>& Plugin, bool bChecked)
    {
        if (bChecked) Names.AddUnique(Plugin->GetName()); else Names.Remove(Plugin->GetName());
        for (const FString& Module : Modules(Plugin))
        {
            const FString Section = TEXT("AngelscriptAutoBind.") + Module;
            if (bChecked)
            {
                Next.SetString(*Section, TEXT("bEnabled"), TEXT("True"));
                FString Mode;
                if (!Next.GetString(*Section, TEXT("Mode"), Mode))
                    Next.SetString(*Section, TEXT("Mode"), TEXT("Direct"));
            }
            else Next.SetString(*Section, TEXT("bEnabled"), TEXT("False"));
        }
    }

public:
    static bool ExcludeProjectPlugin(const TSharedRef<IPlugin>& Plugin)
    {
        if (Plugin->GetType() != EPluginType::Project || !FPaths::IsUnderDirectory(
            FPaths::ConvertRelativePathToFull(Plugin->GetDescriptorFileName()),
            FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir()))) return true;
        const FString Name = Plugin->GetName();
        static const TSet<FString> ProductNames = {
            TEXT("Angelscript"), TEXT("AngelscriptGAS"), TEXT("AngelscriptEnhancedInput"),
            TEXT("AngelscriptGameFeaturesBindings"), TEXT("AngelscriptPCGBindings"),
            TEXT("AngelscriptNiagaraBindings"), TEXT("AngelscriptCommonUIBindings"),
            TEXT("AngelscriptEnhancedInputBindings"), TEXT("AngelscriptGameplayGraphBindings"),
            TEXT("AngelscriptGameplayAbilitiesBindings"), TEXT("AngelscriptModularGameplayBindings"),
            TEXT("AngelscriptPropertyBindingUtilsBindings"), TEXT("AngelscriptAutoBind"),
            TEXT("AngelscriptManualBindCore"), TEXT("AngelscriptModKit"), TEXT("SoloASBridge"),
            TEXT("SoloASCoreExtensions"), TEXT("SoloASDeveloperTools"), TEXT("AngelscriptProjectBindings"), TEXT("ProjectBindings") };
        if (ProductNames.Contains(Name)) return true;
        const auto Descriptor = AutoBindSettings::ReadJson(Plugin->GetDescriptorFileName());
        bool bFeatureMod = false;
        if (Descriptor.IsValid() && Descriptor->TryGetBoolField(TEXT("FeatureMod"), bFeatureMod) && bFeatureMod) return true;
        for (const auto& Module : Plugin->GetDescriptor().Modules)
            if (Module.Type == EHostType::Runtime || Module.Type == EHostType::RuntimeNoCommandlet
                || Module.Type == EHostType::RuntimeAndProgram) return false;
        return true;
    }

    explicit FAutoBindSettingsCustomization(TFunction<TSharedRef<SWidget>()> InBuildActions) : BuildActions(MoveTemp(InBuildActions)) {}
    virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
    {
        Config = MakeShared<FConfigFile>();
        Config->Read(AutoBindSettings::ConfigPath());
        Selected = MakeShared<TArray<FString>>();
        Engines = MakeShared<TArray<FString>>();
        FString Value;
        Config->GetString(AutoBindSettings::ProjectSection, TEXT("Plugins"), Value);
        Value.ParseIntoArray(*Selected, TEXT(","), true);
        Value.Reset();
        Config->GetString(AutoBindSettings::ProjectSection, TEXT("EngineModules"), Value);
        Value.ParseIntoArray(*Engines, TEXT(","), true);
        for (FString& Name : *Selected) Name.TrimStartAndEndInline();
        for (FString& Name : *Engines) Name.TrimStartAndEndInline();

        auto Plugins = IPluginManager::Get().GetDiscoveredPlugins();
        Plugins.RemoveAll([](const TSharedRef<IPlugin>& Plugin) { return Plugin->GetType() != EPluginType::Engine || Plugin->GetDescriptor().Modules.IsEmpty(); });
        auto ProjectPlugins = IPluginManager::Get().GetDiscoveredPlugins();
        ProjectPlugins.RemoveAll([](const TSharedRef<IPlugin>& Plugin) { return ExcludeProjectPlugin(Plugin); });
        Plugins.Sort([](const TSharedRef<IPlugin>& A, const TSharedRef<IPlugin>& B) { return A->GetName() < B->GetName(); });
        ProjectPlugins.Sort([](const TSharedRef<IPlugin>& A, const TSharedRef<IPlugin>& B) { return A->GetName() < B->GetName(); });
        TSharedRef<SVerticalBox> Choices = SNew(SVerticalBox);
        auto AddPlugin = [this](const TSharedRef<SVerticalBox>& List, const TSharedRef<IPlugin>& Plugin)
        {
            const FString Name = Plugin->GetName();
            const FString Label = Plugin->GetDescriptor().FriendlyName + TEXT(" (") + Name + TEXT(")");
            List->AddSlot().AutoHeight()[SNew(SCheckBox)
                .IsChecked_Lambda([this, Name]() { return Selected->Contains(Name) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                .OnCheckStateChanged_Lambda([this, Plugin](ECheckBoxState State)
                {
                    FConfigFile Next = *Config;
                    TArray<FString> Names = *Selected;
                    SetPlugin(Next, Names, Plugin, State == ECheckBoxState::Checked);
                    AutoBindSettings::SetSelection(Next, Names, *Engines);
                    if (Save(Next)) *Selected = MoveTemp(Names);
                })[SNew(STextBlock).Text(FText::FromString(Label))]];
        };
        Choices->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Engine plugins")))];
        for (const auto& Plugin : Plugins) AddPlugin(Choices, Plugin);
        Choices->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Project plugins")))];
        for (const auto& Plugin : ProjectPlugins) AddPlugin(Choices, Plugin);
        TArray<FString> CoreModules;
        for (const FString Name : {FString(TEXT("Core")), FString(TEXT("CoreUObject")), FString(TEXT("Engine")), FString(TEXT("GameplayTags")), FString(TEXT("InputCore"))})
            if (IFileManager::Get().FileExists(*(FPaths::EngineSourceDir() / TEXT("Runtime") / Name / (Name + TEXT(".Build.cs"))))) CoreModules.Add(Name);
        Choices->InsertSlot(0).AutoHeight()[SNew(SCheckBox)
            .IsEnabled(!CoreModules.IsEmpty())
            .IsChecked_Lambda([this, CoreModules]()
            {
                int32 Count = 0;
                for (const FString& Name : CoreModules) if (Engines->Contains(Name)) ++Count;
                return Count == 0 ? ECheckBoxState::Unchecked : Count == CoreModules.Num() ? ECheckBoxState::Checked : ECheckBoxState::Undetermined;
            })
            .OnCheckStateChanged_Lambda([this, CoreModules](ECheckBoxState State)
            {
                FConfigFile Next = *Config;
                TArray<FString> Names = *Engines;
                for (const FString& Name : CoreModules)
                {
                    const FString Section = TEXT("AngelscriptAutoBind.") + Name;
                    if (State == ECheckBoxState::Checked)
                    {
                        Names.AddUnique(Name);
                        Next.SetString(*Section, TEXT("bEnabled"), TEXT("True"));
                        Next.SetString(*Section, TEXT("Mode"), TEXT("Direct"));
                    }
                    else { Names.Remove(Name); Next.Remove(Section); }
                }
                AutoBindSettings::SetSelection(Next, *Selected, Names);
                if (Save(Next)) *Engines = MoveTemp(Names);
            })[SNew(STextBlock).Text(FText::FromString(TEXT("Engine core modules")))]];
        auto& Category = Layout.EditCategory(TEXT("AutoBind"));
        Category.AddCustomRow(FText::FromString(TEXT("AutoBind"))).WholeRowContent()
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("Changes save to Config/DefaultAngelscriptAutoBind.ini. Refresh project bindings, compile, then restart the Editor to apply them.")))]
            + SVerticalBox::Slot().AutoHeight()[SNew(SCheckBox)
                .IsChecked_Lambda([this]() { bool bEnabled = true; Config->GetBool(TEXT("AngelscriptAutoBind"), TEXT("bEnableAutoBind"), bEnabled); return bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                .OnCheckStateChanged_Lambda([this](ECheckBoxState State) { FConfigFile Next = *Config; Next.SetBool(TEXT("AngelscriptAutoBind"), TEXT("bEnableAutoBind"), State == ECheckBoxState::Checked); Save(Next); })
                [SNew(STextBlock).Text(FText::FromString(TEXT("Enable AutoBind")))]]
            + SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Apply engine core preset")))
                .OnClicked_Lambda([this, Plugins]()
                {
                    FConfigFile Next = *Config;
                    TArray<FString> Names = *Selected;
                    for (const auto& Plugin : Plugins) SetPlugin(Next, Names, Plugin, IsCorePreset(Plugin));
                    AutoBindSettings::SetSelection(Next, Names, *Engines);
                    if (Save(Next)) *Selected = MoveTemp(Names);
                    return FReply::Handled();
                })]
            + SVerticalBox::Slot().AutoHeight().MaxHeight(600)[SNew(SScrollBox) + SScrollBox::Slot()[Choices]]];
        Category.AddCustomRow(FText::FromString(TEXT("Binding declarations"))).WholeRowContent()[BuildActions()];
    }
};


class FAngelscriptAutoBindGeneratorModule final : public FDefaultModuleImpl
{
public:
	TSharedPtr<FMonitoredProcess> StaticBuild;
	bool bBusy = false;
    TArray<FString> DeclarationLines;
    TArray<TSharedPtr<FString>> FilteredDeclarations;
    TSharedPtr<SListView<TSharedPtr<FString>>> DeclarationList;

    bool IsBusy() const { return bBusy; }
    void RunRefresh(bool bCompile)
    {
        if (IsBusy()) return;
        bBusy = true;
        const FString Python = AutoBindSettings::PythonExecutable();
        StaticBuild = MakeShared<FMonitoredProcess>(Python, AutoBindSettings::RefreshArguments(), true);
        StaticBuild->OnOutput().BindLambda([](FString Line) { UE_LOG(LogTemp, Display, TEXT("AutoBind refresh: %s"), *Line); });
        StaticBuild->OnCompleted().BindLambda([this, bCompile](int32 Code)
        {
            AsyncTask(ENamedThreads::GameThread, [this, bCompile, Code]()
            {
                bBusy = false;
                if (Code == 0 && bCompile) { CompileRefreshedBindings(); return; }
                FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Code == 0
                    ? TEXT("Bindings refreshed. Restart the Editor for the new selection, or Compile project bindings for static bindings. Game must be built separately.")
                    : TEXT("Refresh failed. Open the Output Log, address the reported prerequisite and use its Next command, then retry. No restart is needed after failure.")));
            });
        });
        if (!StaticBuild->Launch())
        {
            bBusy = false;
            FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Unable to start Python. Install Python 3 and make it available on PATH, then retry.")));
        }
    }
    void RefreshProjectBindings() { RunRefresh(false); }
    void CompileProjectBindings() { RunRefresh(true); }
	void CompileRefreshedBindings()
	{
        if (IsBusy()) return;
		FString Text;
		TSharedPtr<FJsonObject> Manifest;
		if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectConfigDir() / TEXT("AngelscriptAutoBind/AutoBindGenerated.manifest.json")))
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Manifest) || !Manifest.IsValid())
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Refresh completed without a valid Editor manifest. See the Output Log; retry Refresh project bindings after fixing its diagnostic.")));
			return;
		}
        FString Arguments;
        if (!AutoBindSettings::StaticArguments(*Manifest, Arguments))
        {
            FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Refresh did not produce a complete Editor manifest. Inspect the refresh diagnostic and retry; no static build was started.")));
            return;
        }
		const FString Python = AutoBindSettings::PythonExecutable();
        bBusy = true;
		StaticBuild = MakeShared<FMonitoredProcess>(Python, Arguments, true);
		StaticBuild->OnOutput().BindLambda([](FString Line) { UE_LOG(LogTemp, Display, TEXT("AutoBind compile: %s"), *Line); });
		StaticBuild->OnCompleted().BindLambda([this](int32 Code)
		{
			AsyncTask(ENamedThreads::GameThread, [this, Code]()
			{
                bBusy = false;
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Code == 0
					? TEXT("Static project bindings compiled and verified. Restart the Editor to use them.")
					: TEXT("Project binding compilation failed. See the Output Log, fix the diagnostic and retry. Dynamic availability is limited to verified Windows Editor declarations.")));
			});
		});
        if (!StaticBuild->Launch())
        {
            bBusy = false;
            FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Unable to start Python for project binding compilation. Check Python on PATH and retry.")));
        }
	}
    void FilterDeclarations(const FText& Search)
    {
        FilteredDeclarations.Reset();
        const FString Query = Search.ToString();
        for (const FString& Line : DeclarationLines)
            if (Query.IsEmpty() || Line.Contains(Query)) FilteredDeclarations.Add(MakeShared<FString>(Line));
        DeclarationList->RequestListRefresh();
    }
    void OpenCoverageReport()
    {
        auto* Desktop = FDesktopPlatformModule::Get();
        TArray<FString> Files;
        if (!Desktop || !Desktop->OpenFileDialog(nullptr, TEXT("Open AutoBind plugin coverage report"),
            FPaths::ProjectSavedDir() / TEXT("AngelscriptAutoBind"), TEXT(""), TEXT("Coverage JSON|*.json"), 0, Files) || Files.IsEmpty()) return;
        const auto Report = AutoBindSettings::ReadJson(Files[0]);
        const TArray<TSharedPtr<FJsonValue>>* Plugins = nullptr;
        if (!Report.IsValid() || !Report->TryGetArrayField(TEXT("plugins"), Plugins))
        {
            FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Not an AutoBind plugin_coverage JSON report. Use the existing HeaderCollector plugin_coverage.py report output.")));
            return;
        }
        DeclarationLines.Reset();
        DeclarationLines.Add(TEXT("Report: ") + Files[0] + TEXT(". Source routes are a lower bound, not proof of runtime activation. Report inputs may precede your current selection."));
        for (const auto& Value : *Plugins)
        {
            const auto Plugin = Value->AsObject();
            if (!Plugin.IsValid()) continue;
            const TSharedPtr<FJsonObject>* Targets = nullptr;
            if (Plugin->TryGetObjectField(TEXT("targets"), Targets))
            {
                for (const auto& Target : (*Targets)->Values)
                    if (Target.Value->AsObject().IsValid()) AppendCoverage(*Target.Value->AsObject(), FString(*Target.Key));
            }
            else AppendCoverage(*Plugin, TEXT("Target unverified / aggregate"));
        }
        FilterDeclarations(FText::GetEmpty());
    }
    void AppendCoverage(const FJsonObject& Plugin, const FString& Target)
    {
        FString Name;
        bool bComplete = false;
        Plugin.TryGetStringField(TEXT("plugin"), Name);
        Plugin.TryGetBoolField(TEXT("denominatorComplete"), bComplete);
        DeclarationLines.Add(Name + TEXT(" | ") + Target + (bComplete ? TEXT(" | collected modules complete") : TEXT(" | INCOMPLETE: whole-plugin coverage unknown")));
        const TArray<TSharedPtr<FJsonValue>>* Symbols = nullptr;
        if (Plugin.TryGetArrayField(TEXT("declarations"), Symbols))
            for (const auto& Symbol : *Symbols)
                if (Symbol->AsObject().IsValid()) DeclarationLines.Add(AutoBindSettings::SymbolLine(*Symbol->AsObject(), Target));
    }
    void LoadDeclarations()
    {
        DeclarationLines.Reset();
        const auto Manifest = AutoBindSettings::ReadJson(FPaths::ProjectConfigDir() / TEXT("AngelscriptAutoBind/AutoBindGenerated.manifest.json"));
        if (Manifest.IsValid())
        {
            const TSharedPtr<FJsonObject>* Project = nullptr;
            const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
            if (Manifest->TryGetObjectField(TEXT("projectBindings"), Project) && (*Project)->TryGetArrayField(TEXT("inputs"), Inputs))
            {
                for (const auto& Input : *Inputs)
                {
                    const auto Item = Input->AsObject();
                    FString Role, Root, Path;
                    if (!Item.IsValid() || !Item->TryGetStringField(TEXT("role"), Role) || Role != TEXT("binding-ir")) continue;
                    if (!Item->TryGetStringField(TEXT("root"), Root) || !Item->TryGetStringField(TEXT("path"), Path)) continue;
                    if ((Root != TEXT("engine") && Root != TEXT("project")) || FPaths::IsRelative(Path) == false || Path.Contains(TEXT(".."))) continue;
                    const auto Report = AutoBindSettings::ReadJson((Root == TEXT("engine") ? FPaths::RootDir() : FPaths::ProjectDir()) / Path);
                    const TArray<TSharedPtr<FJsonValue>>* Symbols = nullptr;
                    if (!Report.IsValid() || !Report->TryGetArrayField(TEXT("symbols"), Symbols))
                    { DeclarationLines.Add(TEXT("Report unavailable: ") + Path + TEXT(". Run Refresh project bindings.")); continue; }
                    // A classifier is source eligibility, not proof of an activated script API.
                    DeclarationLines.Add(TEXT("Classifier report: ") + Path + TEXT(" (observed declarations only; no whole-plugin coverage claim)"));
                    for (const auto& Value : *Symbols)
                    {
                        const auto Symbol = Value->AsObject();
                        if (!Symbol.IsValid()) continue;
                        FString Target;
                        const TArray<TSharedPtr<FJsonValue>>* Targets = nullptr;
                        if (Symbol->TryGetArrayField(TEXT("targetAvailability"), Targets))
                            for (const auto& T : *Targets) Target += T->AsString() + TEXT(" ");
                        if (Target.IsEmpty()) Target = TEXT("Target unverified");
                        DeclarationLines.Add(AutoBindSettings::SymbolLine(*Symbol, Target));
                    }
                }
            }
        }
        if (DeclarationLines.IsEmpty()) DeclarationLines.Add(TEXT("No collected declaration report. Select plugins and Refresh project bindings. Missing or incomplete collection is not zero coverage."));
        FilterDeclarations(FText::GetEmpty());
    }
    TSharedRef<SWidget> BuildSettingsActions()
    {
        TSharedRef<SVerticalBox> Actions = SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Refresh project bindings"))).IsEnabled_Lambda([this]() { return !IsBusy(); }).OnClicked_Lambda([this]() { RefreshProjectBindings(); return FReply::Handled(); })]
            + SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Compile project bindings"))).IsEnabled_Lambda([this]() { return !IsBusy(); }).OnClicked_Lambda([this]() { CompileProjectBindings(); return FReply::Handled(); })]
            + SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Reload declaration reports"))).OnClicked_Lambda([this]() { LoadDeclarations(); return FReply::Handled(); })]
            + SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Open detailed coverage JSON"))).OnClicked_Lambda([this]() { OpenCoverageReport(); return FReply::Handled(); })]
            + SVerticalBox::Slot().AutoHeight()[SNew(SSearchBox).HintText(FText::FromString(TEXT("Search declarations"))).OnTextChanged_Lambda([this](const FText& Text) { FilterDeclarations(Text); })]
            + SVerticalBox::Slot().AutoHeight().MaxHeight(350)[SAssignNew(DeclarationList, SListView<TSharedPtr<FString>>)
                .ListItemsSource(&FilteredDeclarations)
                .OnGenerateRow_Lambda([](TSharedPtr<FString> Line, const TSharedRef<STableViewBase>& Owner)
                { return SNew(STableRow<TSharedPtr<FString>>, Owner)[SNew(STextBlock).Text(FText::FromString(*Line)).AutoWrapText(true)]; })];
        LoadDeclarations();
        return Actions;
    }
    void OpenSettings()
    {
        FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings")).ShowViewer(TEXT("Project"), TEXT("Plugins"), TEXT("AutoBind"));
    }

	void StartupModule() override
	{
        FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
            .RegisterCustomClassLayout(UAngelscriptAutoBindSettings::StaticClass()->GetFName(),
                FOnGetDetailCustomizationInstance::CreateLambda([this]() -> TSharedRef<IDetailCustomization>
                { return MakeShared<FAutoBindSettingsCustomization>([this]() { return BuildSettingsActions(); }); }));
        FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings")).RegisterSettings(TEXT("Project"), TEXT("Plugins"), TEXT("AutoBind"),
            FText::FromString(TEXT("AutoBind")), FText::FromString(TEXT("Choose engine and project plugins for AutoBind.")), GetMutableDefault<UAngelscriptAutoBindSettings>());
		AngelscriptAutoBind::DynamicNative::Install();
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this,
			&FAngelscriptAutoBindGeneratorModule::RegisterMenus));
	}
	void ShutdownModule() override
	{
        if (auto* Settings = FModuleManager::GetModulePtr<ISettingsModule>(TEXT("Settings")))
            Settings->UnregisterSettings(TEXT("Project"), TEXT("Plugins"), TEXT("AutoBind"));
        if (auto* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
            PropertyEditor->UnregisterCustomClassLayout(UAngelscriptAutoBindSettings::StaticClass()->GetFName());
        if (StaticBuild.IsValid())
        {
            StaticBuild->OnCompleted().Unbind();
            StaticBuild->OnOutput().Unbind();
            StaticBuild->Cancel(true);
            StaticBuild.Reset();
        }
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
	}
	void RegisterMenus()
	{
		FToolMenuOwnerScoped Owner(this);
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.SoloAS"));
		Menu->FindOrAddSection(TEXT("AutoBind")).AddSubMenu(TEXT("AutoBind"),
			FText::FromString(TEXT("AutoBind")), FText::FromString(TEXT("Editor binding coverage and remaining declarations")),
			FNewToolMenuDelegate::CreateLambda([this](UToolMenu* Sub)
			{
				FToolMenuSection& Section = Sub->AddSection(TEXT("BindingCoverage"), FText::FromString(TEXT("Binding coverage")));
                Section.AddMenuEntry(TEXT("AutoBindSettings"), FText::FromString(TEXT("Settings")),
                    FText::FromString(TEXT("Open AutoBind project settings")), FSlateIcon(),
                    FUIAction(FExecuteAction::CreateRaw(this, &FAngelscriptAutoBindGeneratorModule::OpenSettings)));
				Section.AddMenuEntry(TEXT("RefreshProjectBindings"), FText::FromString(TEXT("Refresh project bindings")),
					FText::FromString(TEXT("Collect the project selection and regenerate bindings before compiling")),
					FSlateIcon(), FUIAction(FExecuteAction::CreateRaw(this, &FAngelscriptAutoBindGeneratorModule::RefreshProjectBindings)));
				Section.AddMenuEntry(TEXT("CompileProjectBindings"), FText::FromString(TEXT("Compile project bindings")),
					FText::FromString(TEXT("Compile with the selected C++ toolchain, then restart for static bindings")),
					FSlateIcon(), FUIAction(FExecuteAction::CreateRaw(this, &FAngelscriptAutoBindGeneratorModule::CompileProjectBindings)));
				int32 Index = 0;
				for (const FString& Line : AngelscriptAutoBind::DynamicNative::CoverageSummary())
					Section.AddMenuEntry(FName(*FString::Printf(TEXT("Coverage%d"), Index++)),
						FText::FromString(Line), FText::FromString(Line), FSlateIcon(), FUIAction());
			}));
	}
	bool SupportsDynamicReloading() override { return false; }
};

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindSettingsPersistenceTest, "AngelscriptAutoBind.Settings.Persistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindSettingsPersistenceTest::RunTest(const FString&)
{
    const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("AutoBindSettings"), TEXT(".ini"));
    FConfigFile Config;
    Config.SetString(TEXT("CoreRedirects"), TEXT("KeepOtherSection"), TEXT("unchanged"));
    Config.SetString(AutoBindSettings::ProjectSection, TEXT("TargetPolicy"), TEXT("Runtime"));
    Config.SetString(TEXT("AngelscriptAutoBind"), TEXT("bEnableAutoBind"), TEXT("False"));
    const TSharedPtr<IPlugin> SelectedPlugin = IPluginManager::Get().FindPlugin(TEXT("EnhancedInput"));
    if (!TestTrue(TEXT("representative engine plugin is available"), SelectedPlugin.IsValid())) return false;
    TArray<FString> SelectedPlugins;
    FAutoBindSettingsCustomization::SetPlugin(Config, SelectedPlugins, SelectedPlugin.ToSharedRef(), true);
    AutoBindSettings::SetSelection(Config, SelectedPlugins, {TEXT("Engine")});
    Config.Dirty = true;
    TestTrue(TEXT("selection saves"), Config.Write(Path));
    FConfigFile Restarted;
    Restarted.Read(Path);
    FString Value;
    Restarted.GetString(AutoBindSettings::ProjectSection, TEXT("Plugins"), Value);
    TestEqual(TEXT("plugin selection survives restart read"), Value, FString(TEXT("EnhancedInput")));
    Restarted.GetString(AutoBindSettings::ProjectSection, TEXT("EngineModules"), Value);
    TestEqual(TEXT("engine selection survives restart read"), Value, FString(TEXT("Engine")));
    Restarted.GetString(AutoBindSettings::ProjectSection, TEXT("TargetPolicy"), Value);
    TestEqual(TEXT("explicit target policy preserved"), Value, FString(TEXT("Runtime")));
    Restarted.GetString(TEXT("CoreRedirects"), TEXT("KeepOtherSection"), Value);
    TestEqual(TEXT("unrelated configuration preserved"), Value, FString(TEXT("unchanged")));
    const FString Collector = IPluginManager::Get().FindPlugin(TEXT("AngelscriptAutoBind"))->GetBaseDir() / TEXT("Tools/HeaderCollector");
    const FString Python = AutoBindSettings::PythonExecutable();
    const FString Arguments = FString::Printf(TEXT("-B -c \"import sys;sys.path.insert(0,sys.argv[1]);from project_selection import selection,project_ini;t=open(sys.argv[2],encoding='utf-8-sig').read();s=selection(t);assert s['plugins']==['EnhancedInput'] and s['engineModules']==['Engine'] and not project_ini(t).getboolean('AngelscriptAutoBind','bEnableAutoBind')\" \"%s\" \"%s\""), *Collector, *Path);
    int32 ExitCode = -1;
    FString Output, Error;
    TestTrue(TEXT("project selection tool starts"), FPlatformProcess::ExecProcess(*Python, *Arguments, &ExitCode, &Output, &Error));
    TestEqual(TEXT("project selection tool reads the saved config"), ExitCode, 0);
    if (ExitCode != 0) AddError(Error);
    AutoBindSettings::SetSelection(Restarted, {}, {});
    Restarted.Dirty = true;
    TestTrue(TEXT("empty selection saves"), Restarted.Write(Path));
    FConfigFile Disabled;
    Disabled.Read(Path);
    Disabled.GetString(AutoBindSettings::ProjectSection, TEXT("Plugins"), Value);
    TestTrue(TEXT("unchecking persists an explicit empty selection"), Value.IsEmpty());
    IFileManager::Get().Delete(*Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindProjectPluginSelectionTest, "AngelscriptAutoBind.Settings.ProjectPlugin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindProjectPluginSelectionTest::RunTest(const FString&)
{
    const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MatchRules"));
    if (!TestTrue(TEXT("project plugin discovered"), Plugin.IsValid())) return false;
    TestFalse(TEXT("project plugin appears in settings"), FAutoBindSettingsCustomization::ExcludeProjectPlugin(Plugin.ToSharedRef()));
    FConfigFile Config;
    Config.Read(AutoBindSettings::ConfigPath());
    FString Value;
    Config.GetString(AutoBindSettings::ProjectSection, TEXT("Plugins"), Value);
    TArray<FString> Names;
    Value.ParseIntoArray(Names, TEXT(","), true);
    for (FString& Name : Names) Name.TrimStartAndEndInline();
    if (!TestFalse(TEXT("project plugin initially unselected"), Names.Contains(TEXT("MatchRules")))) return false;
    Value.Reset();
    Config.GetString(AutoBindSettings::ProjectSection, TEXT("EngineModules"), Value);
    TArray<FString> Engines;
    Value.ParseIntoArray(Engines, TEXT(","), true);
    FAutoBindSettingsCustomization::SetPlugin(Config, Names, Plugin.ToSharedRef(), true);
    AutoBindSettings::SetSelection(Config, Names, Engines);
    Config.Dirty = true;
    if (!TestTrue(TEXT("project selection saved"), Config.Write(AutoBindSettings::ConfigPath()))) return false;
    FString Saved;
    if (!TestTrue(TEXT("saved selection readable"), FFileHelper::LoadFileToString(Saved, *AutoBindSettings::ConfigPath()))) return false;
    UE_LOG(LogTemp, Display, TEXT("AUTOBIND_SETTINGS_INI_BASE64=%s"), *FBase64::Encode(Saved));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindSettingsToolMockTest, "AngelscriptAutoBind.Settings.ToolMock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindSettingsToolMockTest::RunTest(const FString&)
{
    FString Arguments;
    FJsonObject Missing;
    TestFalse(TEXT("missing first-run manifest never starts configure directly"), AutoBindSettings::StaticArguments(Missing, Arguments));
    const FString Refresh = AutoBindSettings::RefreshArguments();
    TestTrue(TEXT("first-run entry refreshes without a manifest or input-list"), Refresh.Contains(TEXT("refresh --project-root")) && !Refresh.Contains(TEXT("--input-list")));
    const auto Manifest = MakeShared<FJsonObject>();
    Manifest->SetStringField(TEXT("project"), TEXT("Project With Spaces"));
    Manifest->SetStringField(TEXT("target"), TEXT("ConsumerEditor"));
    Manifest->SetStringField(TEXT("targetType"), TEXT("Editor"));
    Manifest->SetStringField(TEXT("platform"), TEXT("Win64"));
    Manifest->SetStringField(TEXT("configuration"), TEXT("Development"));
    const auto Project = MakeShared<FJsonObject>();
    const auto Input = MakeShared<FJsonObject>();
    Input->SetStringField(TEXT("root"), TEXT("project"));
    Input->SetStringField(TEXT("path"), TEXT("Config/Input List.json"));
    Project->SetArrayField(TEXT("inputs"), {MakeShared<FJsonValueObject>(Input)});
    Manifest->SetObjectField(TEXT("projectBindings"), Project);
    TestTrue(TEXT("refreshed manifest builds static arguments"), AutoBindSettings::StaticArguments(*Manifest, Arguments));
    TestTrue(TEXT("authenticated input path quoted"), Arguments.Contains(TEXT("--input-list \"Config/Input List.json\"")));
    TestTrue(TEXT("static build requested"), Arguments.EndsWith(TEXT("--build-static")));
    Manifest->SetStringField(TEXT("targetType"), TEXT("Game"));
    TestFalse(TEXT("Game manifest cannot be reused for Editor compilation"), AutoBindSettings::StaticArguments(*Manifest, Arguments));
    FJsonObject Declaration;
    Declaration.SetStringField(TEXT("canonicalName"), TEXT("TestOwner::Query"));
    Declaration.SetStringField(TEXT("status"), TEXT("not-exported"));
    Declaration.SetStringField(TEXT("statusReason"), TEXT("native-export-missing"));
    const FString Line = AutoBindSettings::SymbolLine(Declaration, TEXT("Game"));
    TestTrue(TEXT("declaration includes target, state and exact cause"), Line.Contains(TEXT("Game")) && Line.Contains(TEXT("not-exported")) && Line.Contains(TEXT("native-export-missing")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindSettingsWidgetTest, "AngelscriptAutoBind.Settings.Widget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoBindSettingsWidgetTest::RunTest(const FString&)
{
    if (!FSlateApplication::IsInitialized())
    {
        AddError(TEXT("Slate is not initialized; run this representative in the Editor."));
        return false;
    }
    auto& Settings = FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings"));
    TestTrue(TEXT("AutoBind project settings are registered"), Settings.GetContainer(TEXT("Project"))->GetCategory(TEXT("Plugins"))->GetSection(TEXT("AutoBind")).IsValid());
    Settings.ShowViewer(TEXT("Project"), TEXT("Plugins"), TEXT("AutoBind"));
    return true;
}
#endif

IMPLEMENT_MODULE(FAngelscriptAutoBindGeneratorModule, AngelscriptAutoBindGenerator);

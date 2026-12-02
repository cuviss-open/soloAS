// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "VSCodeWorkspace.h"
#include "AngelscriptManager.h"
#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "HAL/PlatformMisc.h"
#include "Misc/OutputDevice.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Culture.h"

namespace SoloASDeveloperTools
{
namespace
{
FString Normalize(const FString& Path)
{
    FString Result = FPaths::ConvertRelativePathToFull(Path);
    FPaths::NormalizeDirectoryName(Result);
    return Result;
}

class FRootOutput : public FOutputDevice
{
public:
    TArray<FString> Roots;
    void Serialize(const TCHAR* Text, ELogVerbosity::Type, const FName&) override { Roots.Add(Normalize(Text)); }
};

bool IsFeatureMod(const FString& Root)
{
    for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetDiscoveredPlugins())
    {
        if (!Normalize(Plugin->GetBaseDir() / TEXT("Script")).Equals(Root, ESearchCase::IgnoreCase)) continue;
        FString Content;
        TSharedPtr<FJsonObject> Descriptor;
        bool bFeature = false;
        if (FFileHelper::LoadFileToString(Content, *Plugin->GetDescriptorFileName()) &&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), Descriptor) && Descriptor.IsValid())
            Descriptor->TryGetBoolField(TEXT("FeatureMod"), bFeature);
        return bFeature;
    }
    return false;
}
}

bool WriteVSCodeWorkspace(const FString& File, FString& Error)
{
    FRootOutput Active;
    if (IConsoleObject* Object = IConsoleManager::Get().FindConsoleObject(TEXT("ModKit.DeveloperTools.ActiveScriptRoots")))
        if (IConsoleCommand* Command = Object->AsCommand()) Command->Execute({}, nullptr, Active);

    const FString ProjectRoot = Normalize(FPaths::ProjectDir());
    const FString GameRoot = Normalize(ProjectRoot / TEXT("Script"));
    TArray<FString> Roots = FAngelscriptManager::MakeAllScriptRoots();
    Roots.Append(Active.Roots);
    TArray<TPair<FString, FString>> Folders;
    TSet<FString> Seen;
    for (const FString& Raw : Roots)
    {
        const FString Root = Normalize(Raw);
        const FString Identity = Root.ToLower();
        if (Seen.Contains(Identity)) continue;
        Seen.Add(Identity);
        if (IsFeatureMod(Root) && !Active.Roots.ContainsByPredicate([&Root](const FString& ActiveRoot)
            { return ActiveRoot.Equals(Root, ESearchCase::IgnoreCase); })) continue;
        FString Relative = Root;
        const FString Base = ProjectRoot + TEXT("/");
        FPaths::MakePathRelativeTo(Relative, *Base);
        FString Name = TEXT("Game");
        if (!Root.Equals(GameRoot, ESearchCase::IgnoreCase))
        {
            Name = FPaths::GetPath(Relative);
            if (Name.IsEmpty()) Name = Relative;
        }
        Folders.Emplace(Name, Relative);
    }
    Folders.Sort([](const auto& A, const auto& B) {
        const auto Rank = [](const FString& Name) {
            if (Name == TEXT("Game")) return 0;
            if (Name.StartsWith(TEXT("Plugins/GameFeatures/"))) return 2;
            if (Name.StartsWith(TEXT("Plugins/FeatureMods/"))) return 3;
            if (Name.StartsWith(TEXT("FeatureMods/"))) return 4;
            return 1;
        };
        const int32 ARank = Rank(A.Key), BRank = Rank(B.Key);
        if (ARank != BRank) return ARank < BRank;
        return A.Key < B.Key;
    });
    TSharedPtr<FJsonObject> Workspace;
    if (FPaths::FileExists(File))
    {
        FString Existing;
        if (!FFileHelper::LoadFileToString(Existing, *File) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Existing), Workspace) || !Workspace.IsValid())
        { Error = TEXT("Could not read existing workspace JSON: ") + File; return false; }
    }
    else Workspace = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> JsonFolders;
    for (const auto& Folder : Folders)
    {
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("name"), Folder.Key);
        Item->SetStringField(TEXT("path"), Folder.Value);
        JsonFolders.Add(MakeShared<FJsonValueObject>(Item));
    }
    Workspace->SetArrayField(TEXT("folders"), JsonFolders);
    FString Text;
    if (!FJsonSerializer::Serialize(Workspace.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)) ||
        !FFileHelper::SaveStringToFile(Text, *File))
    { Error = TEXT("Could not write workspace: ") + File; return false; }
    return true;
}

void OpenVSCodeWorkspace()
{
    const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / (FString(FApp::GetProjectName()) + TEXT(".code-workspace")));
    FString Error;
    bool bWritten = WriteVSCodeWorkspace(File, Error);
    FString Code;
#if PLATFORM_WINDOWS
    FString Path = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
    TArray<FString> Paths;
    Path.ParseIntoArray(Paths, TEXT(";"), true);
    Paths.Add(FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA")) / TEXT("Programs/Microsoft VS Code/bin"));
    Paths.Add(FPlatformMisc::GetEnvironmentVariable(TEXT("ProgramFiles")) / TEXT("Microsoft VS Code/bin"));
    for (const FString& Dir : Paths) if (FPaths::FileExists(Dir / TEXT("code.cmd"))) { Code = Dir / TEXT("code.cmd"); break; }
#else
    FString Path = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
    TArray<FString> Paths;
    Path.ParseIntoArray(Paths, TEXT(":"), true);
    for (const FString& Dir : Paths) if (FPaths::FileExists(Dir / TEXT("code"))) { Code = Dir / TEXT("code"); break; }
#endif
    if (bWritten && !Code.IsEmpty())
    {
#if PLATFORM_WINDOWS
        const FString Shell = FPlatformMisc::GetEnvironmentVariable(TEXT("COMSPEC"));
        FProcHandle Process = FPlatformProcess::CreateProc(*Shell, *(TEXT("/c \"\"") + Code + TEXT("\" \"") + File + TEXT("\"\"")), true, true, true, nullptr, 0, nullptr, nullptr);
#else
        FProcHandle Process = FPlatformProcess::CreateProc(*Code, *(TEXT("\"") + File + TEXT("\"")), true, true, true, nullptr, 0, nullptr, nullptr);
#endif
        if (Process.IsValid()) { FPlatformProcess::CloseProc(Process); return; }
        Error = TEXT("Could not launch VS Code: ") + File;
    }
    else if (bWritten)
    {
        const bool Chinese = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName() == TEXT("zh");
        Error = (Chinese ? TEXT("请安装 VS Code，然后打开工作区：") : TEXT("Install VS Code and open the workspace: ")) + File;
    }
    FNotificationInfo Info(FText::FromString(Error));
    Info.ExpireDuration = 8.0f;
    FSlateNotificationManager::Get().AddNotification(Info);
}
}

// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "Editor/SoloASMaintenance.h"
#include "Editor/SoloASMaintenanceInternal.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformMisc.h"
#include "Containers/Ticker.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/EngineVersion.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Misc/Guid.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ToolMenus.h"
#include "Internationalization/PolyglotTextData.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Text/STextBlock.h"

namespace SoloASBridge::Maintenance
{
                                                                                               
namespace
{
const FName MenuOwner(TEXT("SoloASBridge.Maintenance"));
TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request;
FDelegateHandle MenuHandle;
FDelegateHandle LoadedHandle;
FTSTicker::FDelegateHandle UpdateTicker;
FProcHandle UpdateProcess;
FString UpdateWork;
bool UpdatePending = false;

TSharedPtr<FJsonObject> ReadJson(const FString& Json)
{
    TSharedPtr<FJsonObject> Object;
    FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object);
    return Object;
}

bool VersionParts(FString Version, TArray<int32>& Parts)
{
    Version.RemoveFromStart(TEXT("v"));
    Version = Version.Left(Version.Find(TEXT("+")) == INDEX_NONE ? Version.Len() : Version.Find(TEXT("+")));
    TArray<FString> Strings;
    Version.ParseIntoArray(Strings, TEXT("."), false);
    if (Strings.Num() != 3) return false;
    for (const FString& Part : Strings)
    {
        if (Part.IsEmpty()) return false;
        int32 Value = 0;
        for (TCHAR Digit : Part)
        {
            if (Digit < '0' || Digit > '9' || Value > (MAX_int32 - (Digit - '0')) / 10) return false;
            Value = Value * 10 + Digit - '0';
        }
        Parts.Add(Value);
    }
    return true;
}

bool IsReleaseUrl(const FString& Url)
{
    return Url.StartsWith(TEXT("https://github.com/cuviss-open/soloAS/releases/"));
}

FString EngineVersion()
{
    const auto& Version = FEngineVersion::Current();
    return FString::Printf(TEXT("%d.%d.%d"), Version.GetMajor(), Version.GetMinor(), Version.GetPatch());
}

void Show(const FText& Message)
{
    FMessageDialog::Open(EAppMsgType::Ok, Message);
}

void About()
{
    FString Text = TEXT("soloAS\n\n");
    TArray<TSharedRef<IPlugin>> Plugins = IPluginManager::Get().GetDiscoveredPlugins();
    Plugins.Sort([](const TSharedRef<IPlugin>& A, const TSharedRef<IPlugin>& B) { return A->GetName() < B->GetName(); });
    TSet<FString> Family = {TEXT("SoloASBridge")};
    bool Added;
    do
    {
        Added = false;
        for (const auto& Plugin : Plugins)
            if (!Family.Contains(Plugin->GetName()))
                for (const auto& Dependency : Plugin->GetDescriptor().Plugins)
                    if (Family.Contains(Dependency.Name))
                    {
                        Family.Add(Plugin->GetName());
                        Added = true;
                        break;
                    }
    } while (Added);
    for (const auto& Plugin : Plugins)
    {
        if (!Family.Contains(Plugin->GetName())) continue;
        FString Json, Version;
        if (FFileHelper::LoadFileToString(Json, *Plugin->GetDescriptorFileName()) && ReadDescriptorVersion(Json, Version))
            Text += Plugin->GetName() + TEXT(": ") + Version + TEXT("\n");
    }
    const auto Bridge = IPluginManager::Get().FindPlugin(TEXT("SoloASBridge"));
    FString Profile;
    const bool Loaded = Bridge.IsValid() && FFileHelper::LoadFileToString(Profile,
        *FPaths::Combine(Bridge->GetBaseDir(), TEXT("Config/EngineCompatibility.json")));
    const auto Object = Loaded ? ReadJson(Profile) : nullptr;
    Text += TEXT("\nUnreal Engine: ") + EngineVersion() + TEXT("\n");
    Text += !Object.IsValid() ? TEXT("Support list unavailable.") :
        SupportsEngine(Object, EngineVersion()) ? TEXT("This UE version is supported.") : TEXT("This UE version is not in the support list.");
    Show(FText::FromString(Text));
}

FString InstalledManifestPath()
{
    const auto Bridge = IPluginManager::Get().FindPlugin(TEXT("SoloASBridge"));
    return Bridge.IsValid() ? FPaths::Combine(FPaths::GetPath(Bridge->GetBaseDir()), TEXT("soloAS-manifest.json")) : FString();
}

bool IsSourceInstallation()
{
    FString Json;
    FString Kind;
    if (FFileHelper::LoadFileToString(Json, *InstalledManifestPath()))
    {
        const auto Manifest = ReadJson(Json);
        if (Manifest.IsValid() && Manifest->TryGetStringField(TEXT("packageKind"), Kind)) return Kind == TEXT("source");
    }
    return false;
}

bool ConfirmPackageKindSwitch(const FString& TargetKind)
{
    if (TargetKind == TEXT("source"))
    {
        return FMessageDialog::Open(
            EAppMsgType::YesNo,
            NSLOCTEXT(
                "SoloAS",
                "ConfirmSwitchToSource",
                "Switch soloAS from precompiled Win64 binaries to the source package? "
                "This requires a C++ project with a local Visual Studio (MSVC) toolchain to compile on restart "
                "(and AutoBind bundled libffi if AutoBind is enabled). Existing precompiled binaries and debug symbols "
                "will be backed up and replaced; if compilation or startup fails, soloAS will roll back automatically. Continue?"))
            == EAppReturnType::Yes;
    }
    return FMessageDialog::Open(
        EAppMsgType::YesNo,
        NSLOCTEXT(
            "SoloAS",
            "ConfirmSwitchToWin64",
            "Switch soloAS from the source package to the precompiled Win64 package? "
            "Locally compiled plugin binaries will be backed up and replaced with official precompiled binaries, "
            "while user-modified config/source files are preserved. If startup fails, soloAS will roll back automatically. Continue?"))
        == EAppReturnType::Yes;
}

void InstallUpdate(const FUpdate& Update, bool bSwitchPackageKind = false)
{
    const FString& TargetUrl = bSwitchPackageKind ? Update.AlternateDownloadUrl : Update.DownloadUrl;
    const FString& TargetAsset = bSwitchPackageKind ? Update.AlternateAssetName : Update.AssetName;
    const FString& TargetKind = bSwitchPackageKind ? Update.AlternatePackageKind : Update.PackageKind;
    if (TargetUrl.IsEmpty() || TargetAsset.IsEmpty()) return;
#if PLATFORM_WINDOWS
    if (UpdatePending) return;
    const auto Bridge = IPluginManager::Get().FindPlugin(TEXT("SoloASBridge"));
    if (!Bridge.IsValid() || Update.ChecksumsUrl.IsEmpty() || !FPaths::FileExists(InstalledManifestPath()) || FPaths::GetProjectFilePath().IsEmpty())
    {
        Show(NSLOCTEXT("SoloAS", "UpdateManifestMissing",
            "Automatic update requires a release installation with soloAS-manifest.json beside the plugin directories and an open project. "
            "Download and install this release manually first."));
        return;
    }
    if (bSwitchPackageKind && !ConfirmPackageKindSwitch(TargetKind)) return;
    const FString Work = FPaths::ConvertRelativePathToFull(
        FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloASUpdates"), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    if (!IFileManager::Get().MakeDirectory(*Work, true)) return;
    const auto Object = MakeShared<FJsonObject>();
    Object->SetStringField(TEXT("downloadUrl"), TargetUrl);
    Object->SetStringField(TEXT("checksumsUrl"), Update.ChecksumsUrl);
    Object->SetStringField(TEXT("assetName"), TargetAsset);
    Object->SetStringField(TEXT("version"), Update.Version.StartsWith(TEXT("v")) ? Update.Version.Mid(1) : Update.Version);
    Object->SetStringField(TEXT("ueVersion"), EngineVersion());
    Object->SetStringField(TEXT("workRoot"), Work);
    Object->SetStringField(TEXT("packageRoot"), FString());
    Object->SetStringField(TEXT("installRoot"), FPaths::ConvertRelativePathToFull(FPaths::GetPath(Bridge->GetBaseDir())));
    Object->SetStringField(TEXT("installedManifestRoot"), FPaths::ConvertRelativePathToFull(FPaths::GetPath(Bridge->GetBaseDir())));
    Object->SetStringField(TEXT("installedManifestFile"), FPaths::ConvertRelativePathToFull(InstalledManifestPath()));
    Object->SetStringField(TEXT("project"), FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()));
    Object->SetStringField(TEXT("editor"), FPlatformProcess::ExecutablePath());
    Object->SetNumberField(TEXT("editorPid"), FPlatformProcess::GetCurrentProcessId());
    Object->SetNumberField(TEXT("editorStartTicks"), 0);
    Object->SetStringField(TEXT("token"), FGuid::NewGuid().ToString(EGuidFormats::Digits));
    Object->SetBoolField(TEXT("allowPackageKindSwitch"), bSwitchPackageKind);
    if (!TargetKind.IsEmpty())
    {
        Object->SetStringField(TEXT("targetPackageKind"), TargetKind);
    }
    FString Json;
    FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&Json));
    const FString RequestFile = FPaths::Combine(Work, TEXT("request.json"));
    if (!FFileHelper::SaveStringToFile(Json, *RequestFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return;
    const FString Script = FPaths::ConvertRelativePathToFull(FPaths::Combine(Bridge->GetBaseDir(), TEXT("Resources/Update/Prepare-SoloASUpdate.ps1")));
    const FString Arguments = FString::Printf(TEXT("-NoProfile -ExecutionPolicy Bypass -File \"%s\" -RequestFile \"%s\""), *Script, *RequestFile);
    const FString PowerShell = FPaths::Combine(
        FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot")),
        TEXT("System32/WindowsPowerShell/v1.0/powershell.exe"));
    UpdateProcess = FPlatformProcess::CreateProc(*PowerShell, *Arguments, true, true, true, nullptr, 0, nullptr, nullptr);
    if (!UpdateProcess.IsValid())
    {
        Show(NSLOCTEXT("SoloAS", "UpdaterStartFailed", "Could not start the soloAS updater. Download and install the package manually."));
    }
    else
    {
        UpdateWork = Work;
        UpdatePending = true;
    }
#else
    Show(NSLOCTEXT("SoloAS", "ManualUpdate",
        "On macOS, download and install the matching source package manually. Save your work and close the editor before replacing plugins."));
    FPlatformProcess::LaunchURL(*TargetUrl, nullptr, nullptr);
#endif
}

bool PollUpdate(float)
{
    if (!UpdateProcess.IsValid() || FPlatformProcess::IsProcRunning(UpdateProcess)) return true;
    int32 Code = -1;
    FPlatformProcess::GetProcReturnCode(UpdateProcess, &Code);
    FPlatformProcess::CloseProc(UpdateProcess);
    UpdateProcess = FProcHandle();
    if (Code != 0)
    {
        UpdatePending = false;
        Show(FText::Format(
            NSLOCTEXT("SoloAS", "UpdatePreparationFailed",
                "The update was cancelled or could not be prepared. Nothing was installed. See {0} for details."),
            FText::FromString(FPaths::Combine(UpdateWork, TEXT("download.log")))));
    }
    return true;
}

void ConfirmLoaded()
{
    FString Receipt, Token;
    if (!FParse::Value(FCommandLine::Get(), TEXT("SoloASUpdateReceipt="), Receipt) ||
        !FParse::Value(FCommandLine::Get(), TEXT("SoloASUpdateToken="), Token) || Token.Len() != 32) return;
    FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloASUpdates"))) + TEXT("/");
    Receipt = FPaths::ConvertRelativePathToFull(Receipt);
    FPaths::NormalizeFilename(Receipt);
    if (Receipt.StartsWith(Root) && FPaths::GetCleanFilename(Receipt) == TEXT("loaded.txt"))
        FFileHelper::SaveStringToFile(Token, *Receipt, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void ShowUpdateWindow(const FUpdate& Update, const FText& Header)
{
    const bool bCanPrimary = Update.State == EUpdateState::Available && !Update.DownloadUrl.IsEmpty();
    const bool bCanSwitch = !Update.AlternateDownloadUrl.IsEmpty() && !Update.AlternatePackageKind.IsEmpty();
    const FText SwitchLabel = Update.AlternatePackageKind == TEXT("source")
        ? NSLOCTEXT("SoloAS", "SwitchToSource", "Switch to source package (requires C++ / MSVC)")
        : NSLOCTEXT("SoloAS", "SwitchToWin64", "Switch to precompiled Win64 package");

    const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(16)
        [SNew(STextBlock).Text(Header).AutoWrapText(true)]
        + SVerticalBox::Slot().AutoHeight().Padding(16, 0)
        [SNew(SHyperlink).Text(NSLOCTEXT("SoloAS", "ReleaseNotes", "Read release notes"))
            .OnNavigate_Lambda([Url = Update.ReleaseUrl] { FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); })];

    if (bCanPrimary)
    {
        Box->AddSlot().AutoHeight().Padding(16, 12, 16, 0)
        [
            SNew(SButton).Text(NSLOCTEXT("SoloAS", "InstallUpdate", "Update (restart editor to finish)"))
            .IsEnabled_Lambda([] { return !UpdatePending; })
            .OnClicked_Lambda([Update]
            {
                InstallUpdate(Update, false);
                return FReply::Handled();
            })
        ];
    }

    if (bCanSwitch)
    {
        Box->AddSlot().AutoHeight().Padding(16, 10, 16, 0)
        [
            SNew(SButton).Text(SwitchLabel)
            .IsEnabled_Lambda([] { return !UpdatePending; })
            .OnClicked_Lambda([Update]
            {
                InstallUpdate(Update, true);
                return FReply::Handled();
            })
        ];
    }

    Box->AddSlot().AutoHeight().Padding(16, 10, 16, 16)
    [
        SNew(SButton).Text(NSLOCTEXT("SoloAS", "CancelDownload", "Cancel download"))
        .IsEnabled_Lambda([] { return UpdateProcess.IsValid(); })
        .OnClicked_Lambda([]
        {
            FFileHelper::SaveStringToFile(TEXT("cancel"), *FPaths::Combine(UpdateWork, TEXT("cancel.request")));
            return FReply::Handled();
        })
    ];

    const float Height = (bCanPrimary && bCanSwitch) ? 260.0f : 220.0f;
    const TSharedRef<SWindow> Window = SNew(SWindow)
        .Title(NSLOCTEXT("SoloAS", "UpdateTitle", "soloAS update"))
        .ClientSize(FVector2D(480, Height)).SupportsMaximize(false).SupportsMinimize(false)
        [Box];
    FSlateApplication::Get().AddModalWindow(Window, FSlateApplication::Get().GetActiveTopLevelWindow());
}

void CheckUpdates()
{
    if (Request.IsValid()) return;
    const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("SoloASBridge"));
    const FString Installed = Plugin.IsValid() ? Plugin->GetDescriptor().VersionName : FString();
    Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(TEXT("https://api.github.com/repos/cuviss-open/soloAS/releases/latest"));
    Request->SetVerb(TEXT("GET"));
    Request->SetHeader(TEXT("Accept"), TEXT("application/vnd.github+json"));
    Request->SetHeader(TEXT("User-Agent"), TEXT("soloAS-update-check"));
    Request->SetTimeout(15.0f);
    Request->OnProcessRequestComplete().BindLambda([Installed](FHttpRequestPtr, FHttpResponsePtr Response, bool Connected)
    {
        Request.Reset();
        const FUpdate Update = ParseRelease(
            Connected && Response.IsValid(),
            Response.IsValid() ? Response->GetResponseCode() : 0,
            Response.IsValid() ? Response->GetContentAsString() : FString(),
            Installed, EngineVersion(), IsSourceInstallation());
        switch (Update.State)
        {
        case EUpdateState::Available:
            ShowUpdateWindow(Update, FText::Format(
                NSLOCTEXT("SoloAS", "NewVersion", "soloAS {0} is available."), FText::FromString(Update.Version)));
            break;
        case EUpdateState::NoCompatiblePackage:
#if PLATFORM_WINDOWS
            if (!Update.AlternateDownloadUrl.IsEmpty())
            {
                ShowUpdateWindow(Update, FText::Format(
                    NSLOCTEXT("SoloAS", "NoPackageCanSwitch",
                        "soloAS {0} is available, but has no matching {1} package for UE {2}. You can switch package type below."),
                    FText::FromString(Update.Version),
                    FText::FromString(Update.bInstalledIsSource ? TEXT("source") : TEXT("precompiled Win64")),
                    FText::FromString(EngineVersion())));
                break;
            }
#endif
            if (FMessageDialog::Open(EAppMsgType::YesNo, FText::Format(
                NSLOCTEXT("SoloAS", "NoPackage", "soloAS {0} is available, but has no package for UE {1}. Open release notes?"),
                FText::FromString(Update.Version), FText::FromString(EngineVersion()))) == EAppReturnType::Yes)
            {
                FPlatformProcess::LaunchURL(*Update.ReleaseUrl, nullptr, nullptr);
            }
            break;
        case EUpdateState::Current:
#if PLATFORM_WINDOWS
            if (!Update.AlternateDownloadUrl.IsEmpty())
            {
                ShowUpdateWindow(Update, FText::Format(
                    NSLOCTEXT("SoloAS", "UpToDateCanSwitch", "soloAS {0} is up to date. You can switch package type below."),
                    FText::FromString(Update.Version)));
                break;
            }
#endif
            Show(NSLOCTEXT("SoloAS", "UpToDate", "soloAS is up to date."));
            break;
        case EUpdateState::Ignored:
            Show(NSLOCTEXT("SoloAS", "NoStableRelease", "No newer stable soloAS release is available."));
            break;
        case EUpdateState::RateLimited:
            Show(NSLOCTEXT("SoloAS", "RateLimited", "GitHub has temporarily limited update checks. Please try again later."));
            break;
        default:
            Show(NSLOCTEXT("SoloAS", "UpdateFailed", "Could not check for soloAS updates. Check your connection and try again later."));
            break;
        }
    });
    if (!Request->ProcessRequest())
    {
        Request->OnProcessRequestComplete().Unbind();
        Request.Reset();
        Show(NSLOCTEXT("SoloAS", "UpdateStartFailed", "Could not start the update check. Please try again later."));
    }
}
}

bool ReadDescriptorVersion(const FString& Json, FString& Version)
{
    const auto Object = ReadJson(Json);
    return Object.IsValid() && Object->TryGetStringField(TEXT("VersionName"), Version) && !Version.IsEmpty();
}

bool SupportsEngine(const TSharedPtr<FJsonObject>& Profile, const FString& Engine)
{
    TArray<int32> Parts;
    if (!Profile.IsValid() || !VersionParts(Engine, Parts)) return false;
    const TSharedPtr<FJsonObject>* Support = nullptr;
    const TSharedPtr<FJsonObject>* Line = nullptr;
    if (!Profile->TryGetObjectField(TEXT("support"), Support) ||
        !(*Support)->TryGetObjectField(FString::Printf(TEXT("%d.%d"), Parts[0], Parts[1]), Line)) return false;
    bool Supported = true;
    (*Line)->TryGetBoolField(TEXT("supported"), Supported);
    if (!Supported) return false;
    double Minimum = 0;
    if (!(*Line)->TryGetNumberField(TEXT("minimumPatch"), Minimum) || Parts[2] < Minimum) return false;
    FString Policy;
    (*Line)->TryGetStringField(TEXT("policy"), Policy);
    if (Policy == TEXT("track-all-patches")) return true;
    const TSharedPtr<FJsonObject>* Patches = nullptr;
    if (Policy != TEXT("last-patch-only") || !(*Line)->TryGetObjectField(TEXT("patches"), Patches)) return false;
    int32 Latest = -1;
    for (const auto& Patch : (*Patches)->Values) Latest = FMath::Max(Latest, FCString::Atoi(*Patch.Key));
    return Parts[2] == Latest;
}

FUpdate ParseRelease(
    bool Connected, int32 Status, const FString& Json,
    const FString& Installed, const FString& Engine, bool SourcePackage)
{
    FUpdate Result;
    Result.bInstalledIsSource = SourcePackage;
    if (!Connected) return Result;
    if (Status == 403 || Status == 429) { Result.State = EUpdateState::RateLimited; return Result; }
    if (Status != 200) return Result;
    const auto Object = ReadJson(Json);
    bool Draft = false, Prerelease = false;
    if (!Object.IsValid() || !Object->TryGetBoolField(TEXT("draft"), Draft) ||
        !Object->TryGetBoolField(TEXT("prerelease"), Prerelease)) return Result;
    if (Draft || Prerelease) { Result.State = EUpdateState::Ignored; return Result; }
    if (!Object->TryGetStringField(TEXT("tag_name"), Result.Version) ||
        !Object->TryGetStringField(TEXT("html_url"), Result.ReleaseUrl) || !IsReleaseUrl(Result.ReleaseUrl)) return Result;
    TArray<int32> Current, Latest;
    if (!VersionParts(Installed, Current) || !VersionParts(Result.Version, Latest)) return Result;
    int32 Cmp = 0;
    for (int32 Index = 0; Index < 3; ++Index)
    {
        if (Latest[Index] != Current[Index]) { Cmp = Latest[Index] > Current[Index] ? 1 : -1; break; }
    }
    if (Cmp < 0) { Result.State = EUpdateState::Current; return Result; }
    const bool bIsNewer = Cmp > 0;
    Result.bIsNewer = bIsNewer;
    Result.State = bIsNewer ? EUpdateState::NoCompatiblePackage : EUpdateState::Current;
    const TArray<TSharedPtr<FJsonValue>>* Assets = nullptr;
    if (!Object->TryGetArrayField(TEXT("assets"), Assets)) return Result;
    for (const auto& Asset : *Assets)
    {
        const auto Entry = Asset->AsObject();
        FString Name, Url;
        if (Entry.IsValid() && Entry->TryGetStringField(TEXT("name"), Name) && Name == TEXT("SHA256SUMS") &&
            Entry->TryGetStringField(TEXT("browser_download_url"), Url) && IsReleaseUrl(Url)) Result.ChecksumsUrl = Url;
    }

    const FString CleanVersion = Result.Version.RightChop(Result.Version.StartsWith(TEXT("v")) ? 1 : 0);
    const FString ReleasePrefix = TEXT("soloAS-") + CleanVersion;
    const FString Prefix = ReleasePrefix + TEXT("-ue") + Engine;
    FString BinaryUrl, BinaryName;
    FString SourceUrl, SourceName;
    bool bExactSource = false;

    for (const auto& Asset : *Assets)
    {
        const auto Entry = Asset->AsObject();
        FString Name, Url;
        if (!Entry.IsValid() || !Entry->TryGetStringField(TEXT("name"), Name) ||
            !Entry->TryGetStringField(TEXT("browser_download_url"), Url) || !IsReleaseUrl(Url)) continue;
        // Exact UE patch token; never offer symbols or an unrelated platform binary.
#if PLATFORM_WINDOWS
        if (BinaryUrl.IsEmpty() && (Name == Prefix + TEXT("-win64.7z") || Name == Prefix + TEXT("-win64.zip")))
        {
            BinaryUrl = Url;
            BinaryName = Name;
            continue;
        }
#endif
        const bool bExactEngineSource = Name == Prefix + TEXT("-source.zip");
        const bool bUniversalSource = Name == ReleasePrefix + TEXT("-source.zip");
        const bool bLegacySource = Name.StartsWith(ReleasePrefix + TEXT("-ue")) && Name.EndsWith(TEXT("-source.zip"));
        if (bExactEngineSource || (bUniversalSource && !bExactSource) || (SourceUrl.IsEmpty() && bLegacySource))
        {
            SourceUrl = Url;
            SourceName = Name;
            if (bExactEngineSource || bUniversalSource) bExactSource = true;
        }
    }

    if (bIsNewer)
    {
        if (SourcePackage)
        {
            if (!SourceUrl.IsEmpty())
            {
                Result.DownloadUrl = SourceUrl;
                Result.AssetName = SourceName;
                Result.PackageKind = TEXT("source");
                Result.State = EUpdateState::Available;
            }
            if (!BinaryUrl.IsEmpty())
            {
                Result.AlternateDownloadUrl = BinaryUrl;
                Result.AlternateAssetName = BinaryName;
                Result.AlternatePackageKind = TEXT("win64");
            }
        }
        else
        {
#if PLATFORM_WINDOWS
            if (!BinaryUrl.IsEmpty())
            {
                Result.DownloadUrl = BinaryUrl;
                Result.AssetName = BinaryName;
                Result.PackageKind = TEXT("win64");
                Result.State = EUpdateState::Available;
            }
            if (!SourceUrl.IsEmpty())
            {
                Result.AlternateDownloadUrl = SourceUrl;
                Result.AlternateAssetName = SourceName;
                Result.AlternatePackageKind = TEXT("source");
            }
#else
            if (!SourceUrl.IsEmpty())
            {
                Result.DownloadUrl = SourceUrl;
                Result.AssetName = SourceName;
                Result.PackageKind = TEXT("source");
                Result.State = EUpdateState::Available;
            }
#endif
        }
    }
    else
    {
        // Same version: keep State == Current, and on Windows expose opposite package kind for explicit switching.
#if PLATFORM_WINDOWS
        if (SourcePackage && !BinaryUrl.IsEmpty())
        {
            Result.AlternateDownloadUrl = BinaryUrl;
            Result.AlternateAssetName = BinaryName;
            Result.AlternatePackageKind = TEXT("win64");
        }
        else if (!SourcePackage && !SourceUrl.IsEmpty())
        {
            Result.AlternateDownloadUrl = SourceUrl;
            Result.AlternateAssetName = SourceName;
            Result.AlternatePackageKind = TEXT("source");
        }
#endif
    }
    return Result;
}
                                                                                             


                                                                                                   
void Initialize()
{
    LoadedHandle = FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&ConfirmLoaded);
    UpdateTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&PollUpdate), 0.5f);
    if (!GIsEditor || IsRunningCommandlet()) return;
    MenuHandle = UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateStatic(&RegisterMenus));
}
void RegisterMenus()
{
    static bool bMenuTextsRegistered = false;
    if (!bMenuTextsRegistered)
    {
        const struct { const TCHAR* Key; const TCHAR* English; const TCHAR* Chinese; } Texts[] = {
            {TEXT("Maintenance"), TEXT("soloAS maintenance"), TEXT("soloAS 维护")},
            {TEXT("About"), TEXT("About soloAS"), TEXT("关于 soloAS")},
            {TEXT("CheckUpdates"), TEXT("Check for updates"), TEXT("检查更新")},
            {TEXT("SwitchToSource"), TEXT("Switch to source package (requires C++ / MSVC)"), TEXT("切换为源码包更新（需 C++ / MSVC）")},
            {TEXT("SwitchToWin64"), TEXT("Switch to precompiled Win64 package"), TEXT("切换为 Win64 预编译包")},
        };
        TArray<FPolyglotTextData> Translations;
        for (const auto& Text : Texts)
        {
            FPolyglotTextData Data(ELocalizedTextSourceCategory::Editor, TEXT("SoloAS"), Text.Key, Text.English, TEXT("en"));
            Data.AddLocalizedString(TEXT("en"), Text.English);
            Data.AddLocalizedString(TEXT("zh"), Text.Chinese);
            Translations.Add(MoveTemp(Data));
        }
        FTextLocalizationManager::Get().RegisterPolyglotTextData(Translations);
        bMenuTextsRegistered = true;
    }
    FToolMenuOwnerScoped Owner(MenuOwner);
    auto* Main = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu"));
    auto& MainSection = Main->FindOrAddSection(TEXT("SoloAS"), FText(), FToolMenuInsert(TEXT("Tools"), EToolMenuInsertType::After));
    if (!MainSection.FindEntry(TEXT("SoloAS")))
        MainSection.AddSubMenu(TEXT("SoloAS"), NSLOCTEXT("SoloAS", "Menu", "SoloAS"), FText(), FNewToolMenuDelegate());
    auto* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.SoloAS"));
                                                                                                                                                                            
#if UE_VERSION_OLDER_THAN(5, 5, 0)
    const FToolMenuInsert MaintenanceInsert(NAME_None, EToolMenuInsertType::Default);
#else
    const FToolMenuInsert MaintenanceInsert(NAME_None, EToolMenuInsertType::Last);
#endif
// SOLOAS-COMPAT-END
    auto& Section = Menu->FindOrAddSection(TEXT("SoloASMaintenance"), NSLOCTEXT("SoloAS", "Maintenance", "soloAS maintenance"), MaintenanceInsert);
    Section.AddMenuEntry(TEXT("AboutSoloAS"), NSLOCTEXT("SoloAS", "About", "About soloAS"), FText(), FSlateIcon(), FUIAction(FExecuteAction::CreateStatic(&About)));
    Section.AddMenuEntry(TEXT("CheckSoloASUpdates"), NSLOCTEXT("SoloAS", "CheckUpdates", "Check for updates"), FText(), FSlateIcon(), FUIAction(FExecuteAction::CreateStatic(&CheckUpdates)));
}

void Shutdown()
{
    FCoreDelegates::OnFEngineLoopInitComplete.Remove(LoadedHandle);
    FTSTicker::GetCoreTicker().RemoveTicker(UpdateTicker);
    if (UpdateProcess.IsValid()) { FPlatformProcess::CloseProc(UpdateProcess); UpdateProcess = FProcHandle(); }
    UToolMenus::UnRegisterStartupCallback(MenuHandle);
    UToolMenus::UnregisterOwner(MenuOwner);
    if (Request.IsValid())
    {
        Request->OnProcessRequestComplete().Unbind();
        Request->CancelRequest();
        Request.Reset();
    }
}
                                                                                                 
}

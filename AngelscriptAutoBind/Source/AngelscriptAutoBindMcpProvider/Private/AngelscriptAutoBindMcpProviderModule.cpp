// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio. All Rights Reserved.
#include "AngelscriptAutoBindMcpProvider.h"
#include "AngelscriptAutoBindApiTierPolicy.h"

#include "AngelscriptCodeModule.h"
#include "Dom/JsonObject.h"
#include "AngelscriptManager.h"
#include "HAL/FileManager.h"
#include "Containers/Ticker.h"
#include "Containers/StringConv.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Compression.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

#if SOLOAS_WITH_TOOLS_PROVIDER
#include "SoloASDeveloperToolsProviders.h"
#include "Serialization/JsonReader.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogAngelscriptAutoBindMcp, Log, All);

namespace
{
    bool bCatalogRegistrationActive = false;
#if SOLOAS_WITH_TOOLS_PROVIDER
    class FAutoBindCatalogRegistration final : public SoloASDeveloperTools::IMcpToolProvider
    {
    public:
        FString GetProviderId() const override { return TEXT("autobind"); }
        FString GetVersion() const override { return TEXT("0.3.0"); }
        TArray<SoloASDeveloperTools::FMcpTool> GetTools() const override
        {
            return {{TEXT("autobind.api_catalog"), TEXT("Read AutoBind API catalog snapshot status and metadata projection location."),
                TEXT("{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}"), true, false}};
        }
        SoloASDeveloperTools::FCallResult Call(const FString& Name, const FString&, const FString& ArgumentsJson) override
        {
            TSharedPtr<FJsonObject> Arguments;
            if (!bAccepting) return {false, TEXT("provider_stopped"), TEXT("AutoBind catalog provider has stopped.")};
            if (Name != TEXT("autobind.api_catalog")) return {false, TEXT("tool_missing"), TEXT("Unknown catalog data tool.")};
            if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ArgumentsJson), Arguments)
                || !Arguments || !Arguments->Values.IsEmpty())
                return {false, TEXT("invalid_arguments"), TEXT("Catalog status takes no arguments.")};
            const auto Snapshot = AngelscriptAutoBind::Mcp::FApiCatalogProvider::Get().GetSnapshot();
            const auto Data = MakeShared<FJsonObject>();
            Data->SetBoolField(TEXT("ready"), Snapshot.bReady);
            Data->SetStringField(TEXT("snapshot_id"), Snapshot.SnapshotId);
            Data->SetNumberField(TEXT("symbol_count"), Snapshot.Symbols.Num());
            Data->SetBoolField(TEXT("stale_after_failed_reload"), Snapshot.bStaleAfterFailedReload);
            Data->SetStringField(TEXT("diagnostic"), Snapshot.Diagnostic);
            Data->SetStringField(TEXT("metadata_path"), TEXT("Saved/AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz"));
            SoloASDeveloperTools::FCallResult Result;
            Result.bOk = true;
            Result.ResultJson.Reset();
            FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Result.ResultJson));
            return Result;
        }
        bool TryRegister()
        {
            FString Error;
            if (SoloASDeveloperTools::Register(*this, Error)) return true;
            UE_LOG(LogAngelscriptAutoBindMcp, Warning, TEXT("AutoBind catalog registration skipped: %s"), *Error);
            return false;
        }
        void Cancel(const FString&) override { }
        void Quiesce() override { bAccepting = false; }
    private:
        bool bAccepting = true;
    };
#endif

	constexpr int64 MaxProviderMetadataJsonBytes = 256ll * 1024ll * 1024ll;
	constexpr int64 MaxProviderMetadataCompressedBytes = 64ll * 1024ll * 1024ll;
	constexpr int32 ProviderMetadataDocumentationSummaryLength = 160;
	static volatile int32 ProviderMetadataTemporaryFileCounter = 0;

	bool WriteProviderMetadataSnapshot(const AngelscriptAutoBind::Mcp::FApiCatalogReadView& View, FString& OutFailure, bool bNativeBootstrap = false)
	{
		using namespace AngelscriptAutoBind::Mcp;
		if (!View.Current.bReady || View.Current.Symbols.Num() > 250000)
		{
			OutFailure = TEXT("provider-snapshot-not-ready-or-symbol-limit");
			return false;
		}

		FString Json;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("schema"), TEXT("angelscript-auto-bind-provider-metadata-v1"));
		Writer->WriteValue(TEXT("snapshot_id"), View.Current.SnapshotId);
		Writer->WriteValue(TEXT("cpp_function_identity_version"), 1);
		Writer->WriteValue(TEXT("registry_scope"), bNativeBootstrap ? TEXT("native-precompile") : TEXT("final"));
		Writer->WriteValue(TEXT("api_tiers_enabled"), View.Current.bApiTiersEnabled);
		Writer->WriteArrayStart(TEXT("symbols"));
		for (const FApiSymbol& Symbol : View.Current.Symbols)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("id"), Symbol.Id);
			Writer->WriteValue(TEXT("origin"), GetApiOriginName(Symbol.Origin));
			Writer->WriteValue(TEXT("kind"), GetApiSymbolKindName(Symbol.Kind));
			Writer->WriteValue(TEXT("module"), Symbol.Module);
			Writer->WriteValue(TEXT("owner"), Symbol.Owner);
			Writer->WriteValue(TEXT("namespace"), Symbol.Namespace);
			Writer->WriteValue(TEXT("name"), Symbol.Name);
			Writer->WriteValue(TEXT("declaration"), Symbol.Declaration);
			if (Symbol.ScriptTemplateArity.IsSet())
				Writer->WriteValue(TEXT("scriptTemplateArity"), Symbol.ScriptTemplateArity.GetValue());
			FString DocumentationSummary = Symbol.Documentation.TrimStartAndEnd();
			if (DocumentationSummary.Len() > ProviderMetadataDocumentationSummaryLength)
			{
				DocumentationSummary.LeftInline(ProviderMetadataDocumentationSummaryLength - 1);
				DocumentationSummary.AppendChar(TEXT('\u2026'));
			}
			Writer->WriteValue(TEXT("documentation_summary"), DocumentationSummary);
			Writer->WriteValue(TEXT("available"), Symbol.bAvailable);
			if (View.Current.bApiTiersEnabled)
			{
				Writer->WriteValue(TEXT("tier"), GetApiTierName(Symbol.Tier));
				Writer->WriteArrayStart(TEXT("tags"));
				for (const FString& Tag : Symbol.Tags) Writer->WriteValue(Tag);
				Writer->WriteArrayEnd();
				Writer->WriteValue(TEXT("source_module"), Symbol.SourceModule);
			}
			if (!Symbol.CppFunctionId.IsEmpty())
			{
				Writer->WriteValue(TEXT("cppFunctionId"), Symbol.CppFunctionId);
				Writer->WriteValue(TEXT("cppRegistration"), Symbol.CppRegistration);
			}
			if (!Symbol.NativeReflectionPath.IsEmpty())
			{
				Writer->WriteValue(TEXT("nativeReflectionPath"), Symbol.NativeReflectionPath);
				if (!Symbol.NativeReflectionKind.IsEmpty())
					Writer->WriteValue(TEXT("nativeReflectionKind"), Symbol.NativeReflectionKind);
				Writer->WriteValue(TEXT("declaringModule"), Symbol.DeclaringModule);
				Writer->WriteValue(TEXT("registered"), Symbol.Registered.Get(false));
				Writer->WriteValue(TEXT("registrationSource"), Symbol.RegistrationSource);
			}
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		if (!Writer->Close() || Json.IsEmpty())
		{
			OutFailure = TEXT("provider-metadata-json-serialization");
			return false;
		}

		FTCHARToUTF8 Utf8Json(*Json);
		const int32 JsonBytes = Utf8Json.Length();
		if (JsonBytes <= 0 || JsonBytes > MaxProviderMetadataJsonBytes)
		{
			OutFailure = FString::Printf(TEXT("provider-metadata-json-size:%d"), JsonBytes);
			return false;
		}
		const FName GzipFormat(TEXT("Gzip"));
		const int32 CompressedCapacity = FCompression::CompressMemoryBound(GzipFormat, JsonBytes);
		if (CompressedCapacity <= 0)
		{
			OutFailure = TEXT("provider-metadata-gzip-bound");
			return false;
		}
		TArray<uint8> Compressed;
		Compressed.SetNumUninitialized(CompressedCapacity);
		int32 CompressedBytes = CompressedCapacity;
		if (!FCompression::CompressMemory(GzipFormat, Compressed.GetData(), CompressedBytes,
			reinterpret_cast<const uint8*>(Utf8Json.Get()), JsonBytes, COMPRESS_BiasSpeed)
			|| CompressedBytes <= 0 || CompressedBytes > MaxProviderMetadataCompressedBytes)
		{
			OutFailure = FString::Printf(TEXT("provider-metadata-gzip-size:%d"), CompressedBytes);
			return false;
		}
		Compressed.SetNum(CompressedBytes, EAllowShrinking::No);

		const FString Directory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AngelscriptAutoBind"), TEXT("Mcp"));
		const FString Path = FPaths::Combine(Directory, TEXT("runtime-api-metadata-v1.json.gz"));
		if (!IFileManager::Get().MakeDirectory(*Directory, true))
		{
			OutFailure = TEXT("provider-metadata-directory");
			return false;
		}
		const int32 Counter = FPlatformAtomics::InterlockedIncrement(&ProviderMetadataTemporaryFileCounter);
		const FString TemporaryPath = FString::Printf(TEXT("%s.tmp-%u-%d"), *Path,
			FPlatformProcess::GetCurrentProcessId(), Counter);
		if (!FFileHelper::SaveArrayToFile(Compressed, *TemporaryPath))
		{
			IFileManager::Get().Delete(*TemporaryPath, false, true, true);
			OutFailure = TEXT("provider-metadata-temporary-write");
			return false;
		}
		if (!IFileManager::Get().Move(*Path, *TemporaryPath, true, true))
		{
			IFileManager::Get().Delete(*TemporaryPath, false, true, true);
			OutFailure = TEXT("provider-metadata-atomic-replace");
			return false;
		}
		OutFailure.Reset();
		UE_LOG(LogAngelscriptAutoBindMcp, Display,
			TEXT("Provider metadata snapshot written: symbols=%d utf8_bytes=%d gzip_bytes=%d snapshot=%s"),
			View.Current.Symbols.Num(), JsonBytes, CompressedBytes, *View.Current.SnapshotId);
		return true;
	}
}

class FAngelscriptAutoBindMcpProviderModule final : public FDefaultModuleImpl
{
	virtual bool SupportsDynamicReloading() override { return false; }

	virtual void StartupModule() override
    {
        if (AngelscriptAutoBind::Mcp::FApiTierPolicy().IsConfigured())
        {
            if (!FAngelscriptManager::IsInitialized())
                OriginCapture = AngelscriptCoreExtensionPoints::EnableRegistrationOriginCapture(TEXT("autobind.registration-origin"));
            if (!OriginCapture.IsValid())
                UE_LOG(LogAngelscriptAutoBindMcp, Warning, TEXT("Live API tiers disabled: origin capture could not start before VM initialization."));
        }

        // A04 may remove a previous projection below. Only an actually missing
        // startup catalog needs the extra native scan before script compilation.
        const bool bNeedsNativeBootstrap = !IFileManager::Get().FileExists(*(FPaths::ProjectSavedDir()
            / TEXT("AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz")));
        if (!AngelscriptAutoBind::Mcp::AreApiTiersEnabled())
        {
            const FString MetadataPath = FPaths::Combine(FPaths::ProjectSavedDir(),
                TEXT("AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz"));
            if (!IFileManager::Get().Delete(*MetadataPath, false, true, true))
                UE_LOG(LogAngelscriptAutoBindMcp, Warning, TEXT("A04 disabled but old API metadata projection could not be removed: %s"), *MetadataPath);
        }
#if SOLOAS_WITH_TOOLS_PROVIDER
        CatalogRegistration = MakeUnique<FAutoBindCatalogRegistration>();
        if (!CatalogRegistration->TryRegister()) CatalogRegistration.Reset();
        else bCatalogRegistrationActive = true;
#endif
		FAngelscriptAutoBindMcpProviderModule::PreCompileHandle =
			FAngelscriptCodeModule::GetPreCompile().AddLambda([bNeedsNativeBootstrap]()
			{
				using namespace AngelscriptAutoBind::Mcp;
				FApiCatalogProvider::Get().BeginRefresh();
				if (bNeedsNativeBootstrap && !FAngelscriptManager::bIsInitialCompileFinished
					&& !IFileManager::Get().FileExists(*(FPaths::ProjectSavedDir()
						/ TEXT("AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz"))))
				{
					FApiCatalogReadView NativeView;
					FString Failure;
					if (CollectNativeBootstrapSnapshot(NativeView.Current)
						&& WriteProviderMetadataSnapshot(NativeView, Failure, true))
					{
						UE_LOG(LogAngelscriptAutoBindMcp, Display,
							TEXT("Native bootstrap catalog exported before script compilation"));
					}
					else UE_LOG(LogAngelscriptAutoBindMcp, Warning,
						TEXT("Native bootstrap catalog unavailable: %s"), *Failure);
				}
			});
		FAngelscriptAutoBindMcpProviderModule::PostCompileHandle =
			FAngelscriptCodeModule::GetPostCompile().AddRaw(
				this, &FAngelscriptAutoBindMcpProviderModule::QueueRefreshAfterCompile);
		FAngelscriptAutoBindMcpProviderModule::ReloadErrorHandle =
			FAngelscriptCodeModule::GetReloadHadErrors().AddLambda([]()
			{
				AngelscriptAutoBind::Mcp::FApiCatalogProvider::Get().RecordFailedReload(
					TEXT("Angelscript reported a failed reload; the last successful API snapshot remains active"));
			});

		AngelscriptAutoBind::Mcp::FApiCatalogProvider::Get().BeginRefresh();
		PollHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, NextPoll = 0.0](float) mutable
		{
			if (FPlatformTime::Seconds() >= NextPoll)
			{
				auto& Provider = AngelscriptAutoBind::Mcp::FApiCatalogProvider::Get();
				if (!bInitialRefreshQueued && FAngelscriptManager::bIsInitialCompileFinished)
				{
					bInitialRefreshQueued = true;
					const AngelscriptAutoBind::Mcp::FApiCatalogSnapshot Current = Provider.GetSnapshot();
					UE_LOG(LogAngelscriptAutoBindMcp, Display,
						TEXT("Initial FApiCatalogProvider refresh check: ready=%d snapshot=%s diagnostic=%s"),
						Current.bReady, *Current.SnapshotId, *Current.Diagnostic);
					// A ready in-memory catalog does not imply that its final projection was written.
					QueueRefreshAfterCompile();
				}
				AngelscriptAutoBind::Mcp::FApiCatalogProvider::RefreshIncrementalCatalogs();
				NextPoll = FPlatformTime::Seconds() + 1.0;
			}
			return true;
		}), 0.0f);
		UE_LOG(LogAngelscriptAutoBindMcp, Verbose,
			TEXT("MCP API provider subscribed to AngelScript compilation lifecycle"));
		if (FAngelscriptManager::bIsInitialCompileFinished)
		{
			QueueRefreshAfterCompile();
		}
	}

	virtual void ShutdownModule() override
    {
        if (OriginCapture.IsValid())
        {
            AngelscriptCoreExtensionPoints::DisableRegistrationOriginCapture(OriginCapture);
            OriginCapture.Reset();
        }

#if SOLOAS_WITH_TOOLS_PROVIDER
        if (CatalogRegistration)
        {
            if (SoloASDeveloperTools::Unregister(*CatalogRegistration))
            {
                bCatalogRegistrationActive = false;
                CatalogRegistration.Reset();
            }
            else
            {
                UE_LOG(LogAngelscriptAutoBindMcp, Warning, TEXT("AutoBind catalog unregistration skipped; retaining registered provider until exit."));
                (void)CatalogRegistration.Release();
            }
        }
#endif
		FAutoBindApiMetadataRegistry::Unregister(&AngelscriptAutoBind::Mcp::FApiCatalogProvider::Get());
		if (PollHandle.IsValid()) FTSTicker::RemoveTicker(PollHandle);
		AngelscriptAutoBind::Mcp::FApiCatalogProvider::ShutdownIncrementalCatalogs();
		if (DeferredRefreshHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(DeferredRefreshHandle);
			DeferredRefreshHandle.Reset();
		}
		if (PreCompileHandle.IsValid())
		{
			FAngelscriptCodeModule::GetPreCompile().Remove(PreCompileHandle);
			PreCompileHandle.Reset();
		}
		if (PostCompileHandle.IsValid())
		{
			FAngelscriptCodeModule::GetPostCompile().Remove(PostCompileHandle);
			PostCompileHandle.Reset();
		}
		if (ReloadErrorHandle.IsValid())
		{
			FAngelscriptCodeModule::GetReloadHadErrors().Remove(ReloadErrorHandle);
			ReloadErrorHandle.Reset();
		}
	}

	void QueueRefreshAfterCompile()
	{
		if (DeferredRefreshHandle.IsValid())
		{
			return;
		}
		DeferredRefreshHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FAngelscriptAutoBindMcpProviderModule::RefreshAfterCompile), 0.0f);
	}

	bool RefreshAfterCompile(float DeltaSeconds)
	{
		DeferredRefreshHandle.Reset();
		auto& Provider = AngelscriptAutoBind::Mcp::FApiCatalogProvider::Get();
		Provider.BeginRefresh();
		const bool bRefreshSucceeded = Provider.Refresh(true, false);
		const AngelscriptAutoBind::Mcp::FApiCatalogSnapshot Snapshot = Provider.GetSnapshot();
		if (!bRefreshSucceeded || !Snapshot.bReady
			|| Snapshot.Diagnostic.Contains(TEXT("durable value history could not be written")))
		{
			UE_LOG(LogAngelscriptAutoBindMcp, Warning,
				TEXT("FApiCatalogProvider refresh status: refreshed=%d ready=%d snapshot=%s diagnostic=%s"),
				bRefreshSucceeded, Snapshot.bReady, *Snapshot.SnapshotId, *Snapshot.Diagnostic);
		}
		else
		{
			UE_LOG(LogAngelscriptAutoBindMcp, Display,
				TEXT("FApiCatalogProvider refresh succeeded: snapshot=%s"), *Snapshot.SnapshotId);
			FString MetadataFailure;
			if (!WriteProviderMetadataSnapshot(Provider.GetReadView(), MetadataFailure))
			{
				UE_LOG(LogAngelscriptAutoBindMcp, Warning,
					TEXT("Provider metadata snapshot export failed: %s"), *MetadataFailure);
			}
		}
		AngelscriptAutoBind::Mcp::FApiCatalogProvider::RefreshIncrementalCatalogs();
		return false;
	}

#if SOLOAS_WITH_TOOLS_PROVIDER
    TUniquePtr<FAutoBindCatalogRegistration> CatalogRegistration;
#endif
	FDelegateHandle OriginCapture;
	FTSTicker::FDelegateHandle PollHandle;
	bool bInitialRefreshQueued = false;
	FDelegateHandle PreCompileHandle;
	FDelegateHandle PostCompileHandle;
	FDelegateHandle ReloadErrorHandle;
	FTSTicker::FDelegateHandle DeferredRefreshHandle;
};

IMPLEMENT_MODULE(FAngelscriptAutoBindMcpProviderModule, AngelscriptAutoBindMcpProvider);

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindCatalogRegistrationTest, "AngelscriptAutoBind.Mcp.OptionalRegistration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindCatalogRegistrationTest::RunTest(const FString&)
{
    TestTrue(TEXT("AutoBind catalog module loads without requiring tools"),
        FModuleManager::Get().IsModuleLoaded(TEXT("AngelscriptAutoBindMcpProvider")));
#if SOLOAS_WITH_TOOLS_PROVIDER
    bool bOk = false;
    const FString Response = SoloASDeveloperTools::HandleRequest(
        TEXT("{\"schemaVersion\":1,\"operation\":\"mcp.call\",\"providerId\":\"autobind\",\"name\":\"autobind.api_catalog\",\"jobId\":\"catalog-test\",\"arguments\":{}}"), bOk);
    TestTrue(TEXT("registered data tool responds"), bOk);
    TestTrue(TEXT("snapshot metadata location is portable"), Response.Contains(TEXT("Saved/AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz")));
    SoloASDeveloperTools::HandleRequest(
        TEXT("{\"schemaVersion\":1,\"operation\":\"mcp.call\",\"providerId\":\"autobind\",\"name\":\"autobind.api_catalog\",\"jobId\":\"catalog-negative\",\"arguments\":{\"unexpected\":true}}"), bOk);
    TestFalse(TEXT("data tool rejects unknown arguments"), bOk);
#else
    TestFalse(TEXT("AutoBind does not register a tool when its optional dependency is disabled"), bCatalogRegistrationActive);
#endif
    return true;
}

#if SOLOAS_WITH_TOOLS_PROVIDER
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBindCatalogDuplicateRegistrationTest, "AngelscriptAutoBind.Mcp.DuplicateRegistration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBindCatalogDuplicateRegistrationTest::RunTest(const FString&)
{
    TestTrue(TEXT("original AutoBind registration is active"), bCatalogRegistrationActive);
    FAutoBindCatalogRegistration Duplicate;
    TestFalse(TEXT("duplicate_provider is a warning and skips registration"), Duplicate.TryRegister());
    TestTrue(TEXT("original registration remains active"), bCatalogRegistrationActive);
    TestFalse(TEXT("unregistered duplicate cannot unregister the original"), SoloASDeveloperTools::Unregister(Duplicate));
    return true;
}
#endif
#endif

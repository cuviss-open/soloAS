                                                                                                  
#include "AngelscriptManager.h"
                                                                                                
                                                                                                   
#include "AngelscriptOptionalProviders.h"
                                                                                                 
                                                                                              
#include "AngelscriptCoreAdmissionInternal.h"
                                                                                            
                                                                                                  
#include "AngelscriptCoreAdmissionInternal.h"
                                                                                                
                                                                                                        
#include "AngelscriptCoreExtensionPoints.h"
#include "Misc/SecureHash.h"
#include "Misc/FileHelper.h"
                                                                                                      
                                                                                                   
#include "AngelscriptDebugStartPolicyInternal.h"
#include "Misc/CoreDelegates.h"
                                                                                                 
                                                                                                  
#include "AngelscriptManager.h"
                                                                                                
                                                                                                  
#include "AngelscriptExecutionBudget.h"
                                                                                                
                                                                                                     
#include "Compat/SoloASRuntimeCompat.h"
                                                                                                   
                                                                                                    
#include "ClassGenerator/AngelscriptTerminalDestructorAdmission.h"
                                                                                                  
                                                                                                           
#include "ClassGenerator/AngelscriptRetiredModules.h"
                                                                                                         
                                                                                                     
#include "AngelscriptReloadSafety.h"
                                                                                                   
                                                                                                  
#include "ClassGenerator/AngelscriptFieldDestruction.h"
                                                                                                
#include "Preprocessor/AngelscriptPreprocessor.h"
#include "ClassGenerator/AngelscriptClassGenerator.h"
#include "ClassGenerator/ASClass.h"
#include "ClassGenerator/ASStruct.h"
#include "Debugging/AngelscriptDebugServer.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/MessageDialog.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Engine/Engine.h"
#include "Engine/AssetManager.h"
                                                                                                                    
#include "UObject/LinkerLoad.h"
                                                                                                                  
#include "UObject/Package.h"
                                                                                                                    
#include "UObject/UObjectThreadContext.h"
                                                                                                                  
#include "UObject/ReachabilityAnalysis.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Interfaces/IPluginManager.h"
                                                                                                    
#include "Containers/StringConv.h"
#include <filesystem>
#include <system_error>
                                                                                                  

#include "AngelscriptCodeModule.h"
#include "AngelscriptInclude.h"
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"
                                                                                                        
#include "Containers/Ticker.h"
                                                                                                      
#include "AngelscriptBindDatabase.h"
#include "AngelscriptSettings.h"
                                                                                                         
#include "Runtime/SoloASBridgeScriptPropertyAliases.h"
                                                                                                       
                                                                                                    
#include "Runtime/SoloASScriptPackageImport.h"
                                                                                                  

#include "StaticJIT/PrecompiledData.h"
#include "StaticJIT/AngelscriptStaticJIT.h"
#include "StaticJIT/StaticJITHeader.h"

#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

#include "StartAngelscriptHeaders.h"
#include "as_context.h"
#include "as_scriptengine.h"
#include "as_scriptfunction.h"
#include "as_objecttype.h"
#include "as_module.h"
#include "as_builder.h"
                                                                                                     
#include "as_scriptcode.h"
                                                                                                   
#include "EndAngelscriptHeaders.h"
                                                                                              
namespace
{
thread_local const TArray<TSharedRef<FAngelscriptModuleDesc>>* DebugDiagnosticCandidates = nullptr;
thread_local const FAngelscriptModuleDesc* DebugDiagnosticCandidate = nullptr;
using FDebugDiagnosticGeneration = TSharedPtr<const AngelscriptCoreExtensionPoints::FModuleGenerationId, ESPMode::ThreadSafe>;
FDebugDiagnosticGeneration DiagnosticGeneration(const FAngelscriptModuleDesc& Module)
{
    if (!Module.ScriptModule || Module.Code.IsEmpty()) return {};
    const uint64 Generation = AngelscriptCoreExtensionPoints::Private::GetModuleGeneration(static_cast<asCModule*>(Module.ScriptModule));
    if (!Generation) return {};
    return MakeShared<const AngelscriptCoreExtensionPoints::FModuleGenerationId, ESPMode::ThreadSafe>(
        AngelscriptCoreExtensionPoints::FModuleGenerationId{ Module.ModuleName, Generation });
}
FDebugDiagnosticGeneration DiagnosticGenerationForSource(const FString& Source)
{
    auto Matches = [&](const FAngelscriptModuleDesc& Module)
    {
        for (const auto& Code : Module.Code)
            if (Code.AbsoluteFilename == Source || Code.RelativeFilename == Source) return true;
        return false;
    };
    if (DebugDiagnosticCandidate)
        return Matches(*DebugDiagnosticCandidate) ? DiagnosticGeneration(*DebugDiagnosticCandidate) : FDebugDiagnosticGeneration();
    if (!DebugDiagnosticCandidates) return {};
    FDebugDiagnosticGeneration Result;
    for (const auto& Module : *DebugDiagnosticCandidates)
    {
        if (!Matches(*Module)) continue;
        if (Result) return {};
        Result = DiagnosticGeneration(*Module);
    }
    return Result;
}
}

                                                                                            


#include "GameplayTagsSettings.h"
#include "Engine/Level.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Testing/DiscoverTests.h"
#include "Testing/UnitTest.h"
#include "Testing/AngelscriptTestSettings.h"

#if WITH_AS_COVERAGE
#include "CodeCoverage/AngelscriptCodeCoverage.h"
#endif

DEFINE_LOG_CATEGORY(Angelscript);


DECLARE_LLM_MEMORY_STAT(TEXT("Angelscript"), STAT_AngelscriptLLM, STATGROUP_LLMFULL);
DECLARE_LLM_MEMORY_STAT(TEXT("Angelscript"), STAT_AngelscriptSummaryLLM, STATGROUP_LLM);
LLM_DEFINE_TAG(Angelscript, NAME_None, NAME_None, GET_STATFNAME(STAT_AngelscriptLLM), GET_STATFNAME(STAT_AngelscriptSummaryLLM));


static FName NAME_ReplicatedUsing("ReplicatedUsing");
static FName NAME_BlueprintSetter("BlueprintSetter");
static FName NAME_BlueprintGetter("BlueprintGetter");

FName FAngelscriptManager::StaticNameNone;
TArray<FName> FAngelscriptManager::StaticNames;
TMap<FName, int32> FAngelscriptManager::StaticNamesByIndex;

FAngelscriptManager::FAngelscriptDebugStack* GAngelscriptStack = nullptr;
FAngelscriptManager* FAngelscriptManager::GAngelscriptManager = nullptr;
static bool GAngelscriptLineReentry = false;
bool FAngelscriptManager::bSimulateCooked = false;
bool FAngelscriptManager::bUseEditorScripts = false;
bool FAngelscriptManager::bIsInitialCompileFinished = false;
bool FAngelscriptManager::bScriptDevelopmentMode = false;
bool FAngelscriptManager::bTestErrors = false;
bool FAngelscriptManager::bIsHotReloading = false;
bool FAngelscriptManager::bForcePreprocessEditorCode = false;
bool FAngelscriptManager::bGeneratePrecompiledData = false;
UAngelscriptSettings* FAngelscriptManager::ConfigSettings = nullptr;
bool FAngelscriptManager::bStaticJITTranspiledCodeLoaded = false;
bool FAngelscriptManager::bUseScriptNameForBlueprintLibraryNamespaces = true;
TArray<FString> FAngelscriptManager::BlueprintLibraryNamespacePrefixesToStrip;
TArray<FString> FAngelscriptManager::BlueprintLibraryNamespaceSuffixesToStrip;

UObject* FAngelscriptManager::CurrentWorldContext = nullptr;
class asCThreadLocalData* FAngelscriptManager::GameThreadTLD = nullptr;
thread_local FAngelscriptContextPool GAngelscriptContextPool;

void LogAngelscriptError(asSMessageInfo* Message, void* DataPtr);
void LogAngelscriptException(asIScriptContext* Context);
void AngelscriptLineCallback(asCContext* Context);
void AngelscriptStackPopCallback(asCContext* Context, void* OldStackFrameStart, void* OldStackFrameEnd);
void AngelscriptLoopDetectionCallback(asCContext* Context);

bool MakePathRelativeTo_IgnoreCase(FString& InPath, const TCHAR* InRelativeTo);

asIScriptContext* AngelscriptRequestContext(asIScriptEngine* Engine, void* Data);
void AngelscriptReturnContext(asIScriptEngine* Engine, asIScriptContext* Context, void* Data);

#if WITH_EDITOR
void AngelscriptResolveObjectPtr(void** PointerToObjectPtr)
{
	UObject* Object = ((FObjectPtr*)PointerToObjectPtr)->Get();
}
#endif

bool FAngelscriptManager::IsInitialized()
{
	return GAngelscriptManager != nullptr;
}

FAngelscriptManager& FAngelscriptManager::GetOrCreate()
{
	if (GAngelscriptManager == nullptr)
		GAngelscriptManager = new FAngelscriptManager();
	return *GAngelscriptManager;
}

FString FAngelscriptManager::GetScriptRootDirectory()
{
	const auto& AllRootPaths = GAngelscriptManager->AllRootPaths;
	// The first root in the list of roots is the game project root.
	return AllRootPaths.IsEmpty() ? TEXT("") : GAngelscriptManager->AllRootPaths[0];
}

UPackage* FAngelscriptManager::GetPackage()
{
	return GAngelscriptManager->AngelscriptPackage;
}

bool FAngelscriptManager::ShouldInitializeThreaded()
{
                                                                                                                       
#if 0
                                                                                                                     
#if WITH_EDITOR
	// In editor we default to un-threaded
	static bool bForceThreadedInitialize = FParse::Param(FCommandLine::Get(), TEXT("as-force-threaded-initialize"));
	return bForceThreadedInitialize;
#else
	// In cooked we default to threaded
	static bool bSkipThreadedInitialize = FParse::Param(FCommandLine::Get(), TEXT("as-skip-threaded-initialize"));
	return !bSkipThreadedInitialize;
#endif
                                                                                                                     
#endif
return false;
                                                                                                                   
}

void FAngelscriptManager::Initialize()
{
	AS_LLM_SCOPE

	PreInitialize_GameThread();

	if (ShouldInitializeThreaded())
	{
		volatile bool bInitializationDone = false;
		AsyncTask(ENamedThreads::AnyHiPriThreadHiPriTask, [&] {
			AS_LLM_SCOPE

			FGCScopeGuard GCLock;

			auto* RealGameThreadTLD = GameThreadTLD;
			GameThreadTLD = asCThreadManager::GetLocalData();
			GameThreadTLD->primaryContext = RealGameThreadTLD->primaryContext;

			Initialize_AnyThread();

			GameThreadTLD->primaryContext = nullptr;
			GameThreadTLD = RealGameThreadTLD;

			bInitializationDone = true;
		});

		while (!bInitializationDone)
		{
			FCoreDelegates::OnAsyncLoadingFlushUpdate.Broadcast();
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::Sleep(0.002f);
		}
	}
	else
	{
		Initialize_AnyThread();
	}

	PostInitialize_GameThread();
}

void FAngelscriptManager::PreInitialize_GameThread()
{
	// Create the angelscript packages we create everything into
	AngelscriptPackage = NewObject<UPackage>(nullptr, FName(TEXT("/Script/Angelscript")), RF_Public | RF_Standalone | RF_MarkAsRootSet);
	AngelscriptPackage->SetPackageFlags(PKG_CompiledIn);
                                                                                                    
	checkf(
		SoloASBridge::PrepareScriptPackageForStockImports(AngelscriptPackage),
		TEXT("AngelScript package must support stock linker imports")
	);
                                                                                                  

	AssetsPackage = NewObject<UPackage>(nullptr, FName(TEXT("/Script/AngelscriptAssets")), RF_Public | RF_Standalone | RF_MarkAsRootSet);
	AssetsPackage->SetPackageFlags(PKG_CompiledIn);

	/**
	 * Tell angelscript to use the appropriate allocators.
	 */
	asSetAllocScriptObjectFunction(&UASClass::AllocScriptObject, &UASClass::FinishConstructObject);

	FAngelscriptManager::ConfigSettings = GetMutableDefault<UAngelscriptSettings>();

	FAngelscriptManager::bUseScriptNameForBlueprintLibraryNamespaces = ConfigSettings->bUseScriptNameForBlueprintLibraryNamespaces;
	FAngelscriptManager::BlueprintLibraryNamespacePrefixesToStrip = ConfigSettings->BlueprintLibraryNamespacePrefixesToStrip;
	FAngelscriptManager::BlueprintLibraryNamespaceSuffixesToStrip = ConfigSettings->BlueprintLibraryNamespaceSuffixesToStrip;

	// Sort the prefixes and suffixes by length
	// We sort to prioritize stripping long prefixes/suffixes, since eg. Library should not be stripped if we can strip BlueprintFunctionLibrary instead
	const auto SortByStringLength = [](const FString& LHS, const FString& RHS)
	{
		if(LHS.Len() == RHS.Len())
			return LHS > RHS;
		else
			return LHS.Len() > RHS.Len();
	};
	FAngelscriptManager::BlueprintLibraryNamespacePrefixesToStrip.Sort(SortByStringLength);
	FAngelscriptManager::BlueprintLibraryNamespaceSuffixesToStrip.Sort(SortByStringLength);

#if WITH_EDITOR && ENGINE_MAJOR_VERSION >= 5
	// In editor, we need to be able to resolve object pointers to make
	// unreal's access tracking and lazy resolving work.
	asSetResolveObjectPtrFunction(&AngelscriptResolveObjectPtr);
#endif

	/**
	 * Set up angelscript engine, used to bind c++ functions
	 * and compile script modules.
	 */
	Engine = (asCScriptEngine*)asCreateScriptEngine(ANGELSCRIPT_VERSION);
                                                                                                          
    AngelscriptCoreExtensionPoints::Private::BeginTransientCompileCapture(Engine);
                                                                                                        


	// Set up thread local data for game thread
	GameThreadTLD = asCThreadManager::GetLocalData();

	// Allow UASClass to respond to when an actor is spawning, after the components have been created, but before BeginPlay has been called.
                                                                                                            
#if 0
                                                                                                          
	AActor::OnPostInitializeComponents.AddStatic(&UASClass::OnPostInitializeComponents);
                                                                                                              
#endif
	(void)&UASClass::EnsureBindComponentsLinked;
                                                                                                            

	// in a cooked build, the AS initialisation process will later load UGameplayTagsManager on
	// another thread, which will load any gameplaytag-containing datatables soft-referenced in
	// options. Even if you skip the explicit async path in UGameplayTagsManager, this ends up in a
	// LoadObject() call chain, which in cooked builds ends with LoadPackageInternal() trying to to
	// load everything async, which isn't supported in non-game threads. Even if we try to load
	// UGameplayTagsManager() now on the game thread, the tables will be loaded async via that same
	// chain, and might not be loaded before the next UGameplayTagsManager() load. So we need to
	// ensure the tables are loaded now, by loading them synchronously. If you're not using
	// gameplaytag data tables, this should have no cost except for the UGameplayTagsSettings call.
	// (Running this just above Bind_AddNewGameplayTags() in Bind_FGameplayTag() doesn't work).
	UGameplayTagsSettings* MutableDefault = GetMutableDefault<UGameplayTagsSettings>();
	for (FSoftObjectPath DataTablePath : MutableDefault->GameplayTagTableList)
	{
		DataTablePath.TryLoad();
	}

	// Incremental GC is not supported by UObject references in script,
	// so don't allow the game to start if that has been turned on
	checkf(!GetIncrementalReachabilityAnalysisEnabled(),
		TEXT("The Unreal-Angelscript plugin does not support incremental reachability garbage collection.\n")
		TEXT("Incremental reachability is controlled by the CVar gc.AllowIncrementalReachability")
	);
}

                                                                                                    
static FString CanonicalizeAngelscriptPath(const FString& InPath)
{
	FString Path = FPaths::ConvertRelativePathToFull(InPath);
	FPaths::CollapseRelativeDirectories(Path);
	FPaths::NormalizeDirectoryName(Path);
	FPaths::RemoveDuplicateSlashes(Path);

	FTCHARToUTF8 Utf8Path(*Path);
	std::error_code Error;
	const std::filesystem::path CanonicalPath =
		std::filesystem::canonical(std::filesystem::u8path(Utf8Path.Get()), Error);
	if (!Error)
	{
		const std::filesystem::path::string_type& NativePath = CanonicalPath.native();
#if PLATFORM_WINDOWS
		Path = FString(NativePath.c_str());
#else
		const FUTF8ToTCHAR CanonicalTchar(NativePath.c_str());
		Path = FString(CanonicalTchar.Length(), CanonicalTchar.Get());
#endif
		FPaths::NormalizeDirectoryName(Path);
		FPaths::RemoveDuplicateSlashes(Path);
	}

	return Path;
}

static FString MakeAngelscriptPathIdentity(const FString& Path)
{
	FString Identity = CanonicalizeAngelscriptPath(Path);
#if PLATFORM_MICROSOFT
	Identity.ToLowerInline();
#endif
	return Identity;
}
                                                                                                  

TArray<FString> FAngelscriptManager::MakeAllScriptRoots(bool bOnlyProjectRoot)
{
	FString RootPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Script"));

	// Create the script root folder if it doesn't exist
	auto& FileManager = IFileManager::Get();

#if WITH_EDITOR
	if (!FileManager.DirectoryExists(*RootPath))
		FileManager.MakeDirectory(*RootPath, true);
#endif

                                                                                                        
	RootPath = CanonicalizeAngelscriptPath(RootPath);
                                                                                                      

                                                                                               
	TArray<FString> AllRootPaths;
	AllRootPaths.Add(RootPath);
	TSet<FString> RootIdentities;
	RootIdentities.Add(MakeAngelscriptPathIdentity(RootPath));

	if (!bOnlyProjectRoot)
	{
		// Add the script root paths from all the enabled plugins
		IPluginManager& PluginManager = IPluginManager::Get();
		TArray<FString> PluginRootPaths;
		for (auto& Plugin : PluginManager.GetEnabledPluginsWithContent())
		{
			FString ScriptPath = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Script"));
			if (FileManager.DirectoryExists(*ScriptPath))
				PluginRootPaths.Add(CanonicalizeAngelscriptPath(ScriptPath));
		}

		// Make the search order somewhat deterministic
		PluginRootPaths.Sort();
		for (const FString& ScriptPath : PluginRootPaths)
		{
			const FString Identity = MakeAngelscriptPathIdentity(ScriptPath);
			if (RootIdentities.Contains(Identity))
				continue;

			bool bCoveredByEarlierRoot = false;
			for (const FString& EarlierRoot : AllRootPaths)
			{
				if (FPaths::IsUnderDirectory(ScriptPath, EarlierRoot))
				{
					bCoveredByEarlierRoot = true;
					break;
				}
			}
			if (bCoveredByEarlierRoot)
				continue;

			AllRootPaths.Add(ScriptPath);
			RootIdentities.Add(Identity);
		}
	}

                                                                                             

	return AllRootPaths;
}

void FAngelscriptManager::Initialize_AnyThread()
{
	FAngelscriptManager::bSimulateCooked = FParse::Param(FCommandLine::Get(), TEXT("as-simulate-cooked"));
	FAngelscriptManager::bTestErrors = FParse::Param(FCommandLine::Get(), TEXT("as-test-errors"));
	FAngelscriptManager::bForcePreprocessEditorCode = FParse::Param(FCommandLine::Get(), TEXT("as-force-preprocess-editor-code"));
#if WITH_EDITOR
	if (!FAngelscriptManager::bForcePreprocessEditorCode && !FAngelscriptManager::bSimulateCooked)
	{
		const UAngelscriptSettings* AngelscriptSettings = GetDefault<UAngelscriptSettings>();
		if (AngelscriptSettings->bAlwaysPreprocessEditorScriptInEditor)
		{
			FAngelscriptManager::bForcePreprocessEditorCode = !FParse::Param(FCommandLine::Get(), TEXT("as-force-disable-editor-code"));
		}
	}
#endif // WITH_EDITOR
	FAngelscriptManager::bUseEditorScripts = WITH_EDITOR
		&& ((GIsEditor && !IsRunningCommandlet()) || FAngelscriptManager::bForcePreprocessEditorCode)
		&& !FAngelscriptManager::bSimulateCooked;

	Engine->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES, 1);
	Engine->SetEngineProperty(asEP_USE_CHARACTER_LITERALS, 1);
	Engine->SetEngineProperty(asEP_ALLOW_MULTILINE_STRINGS, 1);
	Engine->SetEngineProperty(asEP_SCRIPT_SCANNER, 1);

	Engine->SetEngineProperty(asEP_OPTIMIZE_BYTECODE, 1);

	Engine->SetEngineProperty(asEP_AUTO_GARBAGE_COLLECT, 0);
	Engine->SetEngineProperty(asEP_ALTER_SYNTAX_NAMED_ARGS, 1);

	Engine->SetEngineProperty(asEP_DISALLOW_VALUE_ASSIGN_FOR_REF_TYPE, 1);
	Engine->SetEngineProperty(asEP_ALLOW_IMPLICIT_HANDLE_TYPES, 1);
	Engine->SetEngineProperty(asEP_REQUIRE_ENUM_SCOPE, 1);
	Engine->SetEngineProperty(asEP_ALWAYS_IMPL_DEFAULT_CONSTRUCT, 1);

	Engine->SetEngineProperty(asEP_PROPERTY_ACCESSOR_MODE, AS_PROPERTY_ACCESSOR_MODE);

	Engine->SetEngineProperty(asEP_TYPECHECK_SWITCH_ENUMS, 1);

	Engine->SetEngineProperty(asEP_FLOAT_IS_FLOAT64, ConfigSettings->bScriptFloatIsFloat64 ? 1 : 0);
	Engine->SetEngineProperty(asEP_ALLOW_DOUBLE_TYPE, ConfigSettings->bDeprecateDoubleType ? 0 : 1);
	Engine->SetEngineProperty(asEP_WARN_ON_FLOAT_CONSTANTS_FOR_DOUBLES, ConfigSettings->bWarnOnFloatConstantsForDoubleValues ? 1 : 0);
	Engine->SetEngineProperty(asEP_WARN_INTEGER_DIVISION, ConfigSettings->bWarnIntegerDivision ? 1 : 0);

#if !UE_BUILD_TEST && !UE_BUILD_SHIPPING
	Engine->SetEngineProperty(asEP_RETURN_LINE_INFO, 1);
#endif

#if !WITH_AS_DEBUGSERVER
	Engine->SetEngineProperty(asEP_BUILD_WITHOUT_LINE_CUES, 1);
#endif

	Engine->SetMessageCallback(asFUNCTION(LogAngelscriptError), 0, asCALL_CDECL);
	Engine->SetContextCallbacks(&AngelscriptRequestContext, &AngelscriptReturnContext, nullptr);

	bGeneratePrecompiledData = FParse::Param(FCommandLine::Get(), TEXT("as-generate-precompiled-data"));
	bScriptDevelopmentMode = GIsEditor || FParse::Param(FCommandLine::Get(), TEXT("as-development-mode"));
	bUsePrecompiledData = !bGeneratePrecompiledData && !FParse::Param(FCommandLine::Get(), TEXT("as-ignore-precompiled-data"))
		&& !IsRunningCommandlet() && !WITH_EDITOR && !bScriptDevelopmentMode;

	// Wait with the plugin script roots until we know we need them
	AllRootPaths = MakeAllScriptRoots(/*bOnlyProjectRoot =*/ true);

	if (bGeneratePrecompiledData)
                                                                                                                    
	{
                                                                                                                  
		PrecompiledData = new FAngelscriptPrecompiledData(Engine);
                                                                                                                    
			}
                                                                                                                  

	if (bGeneratePrecompiledData)
	{
		StaticJIT = new FAngelscriptStaticJIT();
		StaticJIT->PrecompiledData = PrecompiledData;

#if AS_CAN_GENERATE_JIT
		StaticJIT->bGenerateOutputCode = bGeneratePrecompiledData;
#endif

		Engine->SetEngineProperty(asEP_BUILD_WITHOUT_LINE_CUES, 1);
		Engine->SetJITCompiler(StaticJIT);
	}

	/*
	Start the debug server that external tools can connect to.
	*/
                                                                                              
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        FCoreDelegates::OnEnginePreExit.AddLambda([this] { StopExtensionDebugAccess(); });
                                                                                            
                                                                                                   
    auto& DebugPolicy = AngelscriptCoreExtensionPoints::Private::DebugStartPolicy();
    bool bOriginalWouldStartDebug = false;
#if WITH_AS_DEBUGSERVER
    bOriginalWouldStartDebug = !FParse::Param(FCommandLine::Get(), TEXT("NoMessaging"))
        && !FParse::Param(FCommandLine::Get(), TEXT("NoASDebugServer"))
        && (!bUsePrecompiledData || bScriptDevelopmentMode) && FApp::HasProjectName();
#endif
    const bool bStartDebug = DebugPolicy.Lock(bOriginalWouldStartDebug);
    if (DebugPolicy.Handle.IsValid())
    {
        FCoreDelegates::OnEnginePreExit.AddLambda([this]
        {
            StopExtensionDebugPolicy();
        });
    }
    (void)bStartDebug;
#if WITH_AS_DEBUGSERVER
    if (bStartDebug)
                                                                                                 
                                                                                             
	if (!FParse::Param(FCommandLine::Get(), TEXT("NoMessaging"))
		&& !FParse::Param(FCommandLine::Get(), TEXT("NoASDebugServer")))
                                                                                           
	if ((!bUsePrecompiledData || bScriptDevelopmentMode) && FApp::HasProjectName())
	{
		int Port = FAngelscriptManager::ConfigSettings->ConnectionPort;
		FParse::Value(FCommandLine::Get(), TEXT("-asdebugport="), Port);
		DebugServer = new FAngelscriptDebugServer(Port);
	}
#endif

#if WITH_AS_COVERAGE
	if (FAngelscriptCodeCoverage::CoverageEnabled())
	{
		CodeCoverage = new FAngelscriptCodeCoverage;
	}
#endif

#if AS_USE_BIND_DB
	{
		FAngelscriptScopeTimer Timer(TEXT("load bind database"));
		FAngelscriptBindDatabase::Get().Load(GetScriptRootDirectory() / TEXT("Binds.Cache"), bGeneratePrecompiledData);
	}
#endif

	/**
	 * Set everything up for angelscript usage.
	 */
	{
		FAngelscriptScopeTimer Timer(TEXT("== bindings total =="));
		BindScriptTypes();
                                                                                                          
    AngelscriptCoreExtensionPoints::Private::SealTransientCompileBindings();
                                                                                                        

	}
	
#if !AS_USE_BIND_DB
	// If we aren't using the database, write it during cook
	const bool bSkipWriteBindDB = FParse::Param(FCommandLine::Get(), TEXT("as-skip-write-bind-db"));
	const bool bForceWriteBindDB = FParse::Param(FCommandLine::Get(), TEXT("as-write-bind-db"));
	const bool bIsCookWorker = FParse::Param(FCommandLine::Get(), TEXT("cookworker"));
	if ((IsRunningCommandlet() && !bSkipWriteBindDB && !bIsCookWorker) || bForceWriteBindDB)
	{
		UE_LOG(Angelscript, Log, TEXT("Writing angelscript bind database to Binds.Cache file"));
		FAngelscriptBindDatabase::Get().Save(GetScriptRootDirectory() / TEXT("Binds.Cache"));
	}
#endif

	// Clear the bind database after it is no longer needed
	FAngelscriptBindDatabase::Get().Clear();

	// Load precompiled data if it is available and we can use it
	FString PrecompiledDataError;
	if (bUsePrecompiledData)
	{
		FAngelscriptScopeTimer Timer(TEXT("load precompiled data"));

		FString Filename;
			
		// Try configuration-specific precompiled script files for easier debugging
#if UE_BUILD_SHIPPING
		Filename = GetScriptRootDirectory() / TEXT("PrecompiledScript_Shipping.Cache");
#elif UE_BUILD_TEST
		Filename = GetScriptRootDirectory() / TEXT("PrecompiledScript_Test.Cache");
#elif UE_BUILD_DEVELOPMENT
		Filename = GetScriptRootDirectory() / TEXT("PrecompiledScript_Development.Cache");
#endif

		if (!IFileManager::Get().FileExists(*Filename))
			Filename = GetScriptRootDirectory() / TEXT("PrecompiledScript.Cache");


		if (IFileManager::Get().FileExists(*Filename))
		{
			PrecompiledData = new FAngelscriptPrecompiledData(Engine);
			PrecompiledData->Load(Filename);

			if (!PrecompiledData->IsValidForCurrentBuild())
			{
				delete PrecompiledData;
				PrecompiledData = nullptr;

				PrecompiledDataError = TEXT("Loaded angelscript precompiled data was for a different build configuration. Discarding all precompiled data.");
                                                                                                         
                                                                                         
#if UE_VERSION_OLDER_THAN(5, 8, 0)
				UE_LOG(Angelscript, Warning, TEXT("%s"), *PrecompiledDataError);
#else
				UE_LOGF(Angelscript, Warning, "%ls", *PrecompiledDataError);
#endif
// SOLOAS-COMPAT-END
                                                                                                       
			}
			else
			{
				if (StaticJIT != nullptr)
					StaticJIT->PrecompiledData = PrecompiledData;
				if (!bScriptDevelopmentMode)
                                                                                                          
    PrecompiledData->bMinimizeMemoryUsage = !Engine->bRetainTransientCompileSurface;
                                                                                                        

				// If we have compiled in JIT code, we can only use it if it matches the precompiled data
				const FStaticJITCompiledInfo* CompiledInfo = FStaticJITCompiledInfo::Get();
				if (CompiledInfo != nullptr && CompiledInfo->PrecompiledDataGuid != PrecompiledData->DataGuid)
				{
					PrecompiledDataError = TEXT("Loaded angelscript precompiled data does not match the transpiled C++ in the game binary. Transpiled code will not be used!");
                                                                                                          
                                                                                         
#if UE_VERSION_OLDER_THAN(5, 8, 0)
					UE_LOG(Angelscript, Warning, TEXT("%s"), *PrecompiledDataError);
#else
					UE_LOGF(Angelscript, Warning, "%ls", *PrecompiledDataError);
#endif
// SOLOAS-COMPAT-END
                                                                                                        
					FJITDatabase::Get().Clear();
				}
			}
		}

                                                                                                                    
					}
                                                                                                                  
	else
	{
		StaticNames.Reserve(7000);
	}

	// Command to output information about precompiled data usage
	if (FParse::Param(FCommandLine::Get(), TEXT("as-verify-precompilation")))
	{
		FString Message;
		Message += FString::Printf(TEXT("Can Use Precompiled Data: %d\n"), bUsePrecompiledData);
		Message += FString::Printf(TEXT("Precompiled Data Loaded: %d\n"), PrecompiledData != nullptr);
		Message += FString::Printf(TEXT("StaticJIT Present: %d\n"), FStaticJITCompiledInfo::Get() != nullptr);
		Message += FString::Printf(TEXT("StaticJIT Functions Available: %d\n"), FJITDatabase::Get().Functions.Num());
		if (!PrecompiledDataError.IsEmpty())
			Message += FString::Printf(TEXT("\nError: %s\n"), *PrecompiledDataError);
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message));
	}

	// Setup thread local data
	GameThreadTLD->primaryContext = CreateContext();

	// Perform the initial compile of all script files
	InitialCompile();
                                                                                                          
    AngelscriptCoreExtensionPoints::Private::SealTransientCompileRuntime(this);
                                                                                                        


	bool bForcedExit = false;

#if AS_CAN_GENERATE_JIT
	// If we're in static jit generate mode, write it to the output files
	if (StaticJIT != nullptr && StaticJIT->bGenerateOutputCode)
	{
		StaticJIT->WriteOutputCode();
		bForcedExit = true;
	}
#endif

	// Save out precompiled data if we indicated we should
	if (bGeneratePrecompiledData)
	{
		FString Filename = GetScriptRootDirectory() / TEXT("PrecompiledScript.Cache");
		PrecompiledData->InitFromActiveScript();
		PrecompiledData->Save(Filename);
		bForcedExit = true;
	}

	if (PrecompiledData != nullptr)
	{
		// See if we actually loaded and are going to use any transpiled code.
		bStaticJITTranspiledCodeLoaded = FJITDatabase::Get().Functions.Num() > 0;

		// Delete any precompiled data we used during initial compile
                                                                                                                    
        if (!bScriptDevelopmentMode && !bGeneratePrecompiledData)
        {
                    PrecompiledData->ClearUnneededRuntimeData();
        }
                                                                                                                  

                                                                                                                    
				delete PrecompiledData;
                                                                                                                  
		PrecompiledData = nullptr;
		FJITDatabase::Clear();
	}


                                                                                                          
    AngelscriptCoreExtensionPoints::Private::FinishTransientCompileCapture();
                                                                                                        

	// We may have requested an exit due to compilation
	if (bForcedExit)
	{
                                                                                             
		SoloASBridge::Compat::RequestScriptGenerationExit();
                                                                                           
	}

#if AS_CAN_HOTRELOAD
	HotReloadTestRunner = new FHotReloadTestRunner();
#endif

	// Use the checker thread if we want to detect hot reloads,
	// but we don't have access to the editor. In editor, the AngelscriptEditor
	// module will use the directory watcher system to detect reloads instead.
	bUseHotReloadCheckerThread = bScriptDevelopmentMode && !GIsEditor;
	if (bUseHotReloadCheckerThread)
		StartHotReloadThread();

#if AS_PRINT_STATS && AS_PRECOMPILED_STATS
	if (bUsePrecompiledData)
		FAngelscriptPrecompiledData::OutputTimingData();
#endif

#if WITH_EDITOR && WITH_AS_COVERAGE
	FCoreDelegates::OnPostEngineInit.AddLambda([&]()
	{
		if (CodeCoverage != nullptr)
		{
			CodeCoverage->AddTestFrameworkHooks();
		}
	});
#endif

#if !UE_BUILD_SHIPPING
	FCoreDelegates::OnGetOnScreenMessages.AddRaw(this, &FAngelscriptManager::GetOnScreenMessages);
#endif
                                                                                              
#if WITH_EDITOR && WITH_AS_DEBUGSERVER
    FString OfflineDatabase;
    if (FParse::Value(FCommandLine::Get(), TEXT("ASExportDebugDatabase="), OfflineDatabase))
    {
        FCoreDelegates::OnPostEngineInit.AddLambda([OfflineDatabase]
        {
            const bool bWritten = FAngelscriptDebugServer::WriteDebugDatabase(OfflineDatabase);
            UE_LOG(Angelscript, Display, TEXT("Offline debug database export: %s"), bWritten ? TEXT("complete") : TEXT("failed"));
            FPlatformMisc::RequestExitWithStatus(true, bWritten ? 0 : 1);
        });
    }
#endif
                                                                                            
	UpdateLineCallbackState();
}

bool FAngelscriptManager::IsGeneratingPrecompiledData()
{
	return GAngelscriptManager->StaticJIT != nullptr;
}

void FAngelscriptManager::PostInitialize_GameThread()
{
	FAngelscriptCodeModule::GetOnInitialCompileFinished().Broadcast();
}

void FAngelscriptManager::StartHotReloadThread()
{
	if (bUsedPrecompiledDataForPreprocessor)
		return;
	if (!bUseHotReloadCheckerThread)
		return;
	if (bHotReloadThreadStarted)
		return;
	bHotReloadThreadStarted = true;

	// Do a check to start with before starting the thread,
	// this will pre-fill all the timestamps. Discard the actual file change events.
	CheckForFileChanges();
	FileChangesDetectedForReload.Empty();

#if AS_CAN_HOTRELOAD
	struct FAngelscriptHotReloadThread : public FRunnable
	{
                                                                                                                     
#if 0
                                                                                                                   
		bool bRunning = true;
                                                                                                                   
#endif
		TAtomic<bool> bRunning { true };
                                                                                                                 

		uint32 Run() override
		{
			auto& Manager = FAngelscriptManager::Get();
                                                                                                                     
#if 0
                                                                                                                   
			while(bRunning)
                                                                                                                   
#endif
			while(bRunning.Load())
                                                                                                                 
			{
				if (!Manager.bUseHotReloadCheckerThread)
					break;

				if (Manager.bWaitingForHotReloadResults)
				{
					Manager.CheckForFileChanges();
					Manager.bWaitingForHotReloadResults = false;
				}
				FPlatformProcess::Sleep(0.001f);
			}
			return 0;
		}

                                                                                                                     
#if 0
                                                                                                                   
		void Stop() override { bRunning = false; }
		void Exit() override { bRunning = false; }
                                                                                                                   
#endif
		void Stop() override { bRunning.Store(false); }
		void Exit() override { bRunning.Store(false); }
                                                                                                                 
	};

                                                                                                                          
#if 0
                                                                                                                        
	FRunnableThread::Create(new FAngelscriptHotReloadThread(), TEXT("AngelscriptHotReload"), 0, EThreadPriority::TPri_Lowest);
                                                                                                                        
#endif
	HotReloadRunnable = new FAngelscriptHotReloadThread();
	HotReloadThread = FRunnableThread::Create(
		HotReloadRunnable,
		TEXT("AngelscriptHotReload"),
		0,
		EThreadPriority::TPri_Lowest
	);
	if (HotReloadThread == nullptr)
	{
		delete HotReloadRunnable;
		HotReloadRunnable = nullptr;
		bHotReloadThreadStarted = false;
	}
                                                                                                                      
#endif
}

                                                                                                          
void FAngelscriptManager::StopHotReloadThread()
{
	if (HotReloadRunnable != nullptr)
		HotReloadRunnable->Stop();

	if (HotReloadThread != nullptr)
	{
		HotReloadThread->WaitForCompletion();
		delete HotReloadThread;
		HotReloadThread = nullptr;
	}

	delete HotReloadRunnable;
	HotReloadRunnable = nullptr;
	bHotReloadThreadStarted = false;
}
                                                                                                        
asCContext* FAngelscriptManager::CreateContext()
{
	// Create a new context
	auto* Context = (asCContext*)Engine->CreateContext();
	Context->SetExceptionCallback(asFUNCTION(LogAngelscriptException), 0, asCALL_CDECL);
#if WITH_AS_DEBUGSERVER
	Context->SetLineCallback(AngelscriptLineCallback);
	Context->SetStackPopCallback(AngelscriptStackPopCallback);
#endif
#if WITH_EDITOR
	if (!IsRunningCommandlet())
		Context->SetLoopDetectionCallback(AngelscriptLoopDetectionCallback);
#elif !UE_BUILD_TEST && !UE_BUILD_SHIPPING
	Context->SetLoopDetectionCallback(AngelscriptLoopDetectionCallback);
#endif
	return Context;
}

                                                                                                    
asIScriptContext* AngelscriptRequestContext(asIScriptEngine* Engine, void* Data)
{
	if (auto* Reserved = Cuviss::TerminalAdmission::TakeReservedContext(Engine))
		return Reserved;
	// Take a context from the thread-local pool if we have one
	auto& LocalPool = GAngelscriptContextPool;
	if (LocalPool.FreeContexts.Num() > 0)
	{
		auto* Context = LocalPool.FreeContexts.Pop(EAllowShrinking::No);
		check(Context->GetState() != asEXECUTION_ACTIVE);
		check(Context->GetState() != asEXECUTION_SUSPENDED);
		Cuviss::TerminalAdmission::ObserveRequestedContext(Context);
		return Context;
	}

	auto& Manager = FAngelscriptManager::Get();
	auto* Context = Manager.CreateContext();
	Cuviss::TerminalAdmission::ObserveRequestedContext(Context);
	return Context;
}
                                                                                                  

void AngelscriptReturnContext(asIScriptEngine* Engine, asIScriptContext* Context, void* Data)
{
                                                                                                   
	Cuviss::TerminalAdmission::ObserveReturnedContext(Context);
                                                                                                 
	check(Context->GetState() != asEXECUTION_ACTIVE);
	check(Context->GetState() != asEXECUTION_SUSPENDED);

	// Return context to the thread local context poos
	auto& LocalPool = GAngelscriptContextPool;
	if (LocalPool.FreeContexts.Num() < AS_MAX_POOLED_CONTEXTS)
	{
		LocalPool.FreeContexts.Push((asCContext*)Context);
		return;
	}

	// Can't add to global pool, just deallocate
	Context->Release();
}

FAngelscriptPooledContextBase::FAngelscriptPooledContextBase()
{
	Init(asCThreadManager::GetLocalData());
}

void FAngelscriptPooledContextBase::PrepareExternal(asIScriptFunction* Function)
{
	(*this)->Prepare(Function);
}

void FAngelscriptPooledContextBase::ExecuteExternal()
{
	(*this)->Execute();
}

void FAngelscriptPooledContextBase::Init(asCThreadLocalData* tld)
{
	asCContext* ActiveContext = tld->activeContext;
	if (ActiveContext != nullptr)
	{
		auto State = ActiveContext->m_status;
		if (State == asEXECUTION_ACTIVE)
		{
			Context = ActiveContext;
			Context->PushState();
			bWasNested = true;
			return;
		}
	}

	// Take a context from the thread-local pool if we have one
	auto& LocalPool = GAngelscriptContextPool;
	if (LocalPool.FreeContexts.Num() > 0)
	{
		Context = LocalPool.FreeContexts.Pop(EAllowShrinking::No);
		check(Context->GetState() != asEXECUTION_ACTIVE);
		check(Context->GetState() != asEXECUTION_SUSPENDED);
		bWasNested = false;
		return;
	}

	// Take a context from the global pool if we have one
	auto& Manager = FAngelscriptManager::Get();
	if (Manager.GlobalContextPool.Num() > 0)
	{
		FScopeLock Lock(&Manager.GlobalContextPoolLock);
		if (Manager.GlobalContextPool.Num() > 0)
		{
			Context = Manager.GlobalContextPool.Pop(EAllowShrinking::No);
			Context->MovedToNewThread();
			check(Context->GetState() != asEXECUTION_ACTIVE);
			check(Context->GetState() != asEXECUTION_SUSPENDED);
			bWasNested = false;
			return;
		}
	}

	// Create a new context if none was found
	Context = Manager.CreateContext();
	bWasNested = false;
}

FAngelscriptPooledContextBase::FAngelscriptPooledContextBase(FAngelscriptPooledContextBase&& Other)
{
	Context = Other.Context;
	bWasNested = Other.bWasNested;
	Other.Context = nullptr;
}

void FAngelscriptPooledContextBase::Uninit()
{
	if (bWasNested)
	{
		Context->PopState();
		return;
	}

	if (Context->m_status == asEXECUTION_EXCEPTION)
	{
		// Contexts that caused an exception should be cleaned up,
		// so all the objects still on the stack get destructed properly
		Context->Unprepare();
	}

	check(Context->GetState() != asEXECUTION_ACTIVE);
	check(Context->GetState() != asEXECUTION_SUSPENDED);

	// Return context to the thread local context poos
	auto& LocalPool = GAngelscriptContextPool;
	if (LocalPool.FreeContexts.Num() < AS_MAX_POOLED_CONTEXTS)
	{
		LocalPool.FreeContexts.Push(Context);
		return;
	}

	// Local context pool is full, return it to the global one
	auto& Manager = FAngelscriptManager::Get();
	{
		FScopeLock Lock(&Manager.GlobalContextPoolLock);
		if (Manager.GlobalContextPool.Num() < AS_MAX_POOLED_CONTEXTS)
		{
			Manager.GlobalContextPool.Push(Context);
			return;
		}
	}

	// Global context pool is also full, just deallocate the context
	Context->Release();
}

FAngelscriptContextPool::~FAngelscriptContextPool()
{
	// NOTE: Don't access FAngelscriptManager here since this destructor is being called at the destruction of every thread (it's a thread_local)
	// and there's no guarantee AngelscriptManager is still around (e.g. if another global static destroys a thread in the destructor).
	if (IsEngineExitRequested())
		return;
	for (auto* Context : FreeContexts)
		Context->Release();
}

void FAngelscriptManager::BindScriptTypes()
{
                                                                                                                    
    SoloASBridge::ApplyScriptPropertyAliases();
                                                                                                                  
	FAngelscriptBinds::CallBinds();
}

void FAngelscriptManager::FindScriptFiles(
	IFileManager& FileManager,
	const FString& RelativeRoot,
	const FString& SearchDirectory,
	const TCHAR* Pattern,
	TArray<FFilenamePair>& OutFilenames,
	bool bSkipDevelopmentScripts,
	bool bSkipEditorScripts)
{
	FString CurrentSearch = SearchDirectory / Pattern;

	TArray<FString> LocalFiles;
	FileManager.FindFiles(LocalFiles, *CurrentSearch, true, false);

	for (const FString& FoundFile : LocalFiles)
	{
		OutFilenames.Add(FFilenamePair{
			SearchDirectory / FoundFile,
			RelativeRoot / FoundFile
			});
	}

	TArray<FString> LocalDirs;
	FString RecursiveDirSearch = SearchDirectory / TEXT("*");
	FileManager.FindFiles(LocalDirs, *RecursiveDirSearch, false, true);

	// FindFiles can return the same dir twice on Linux sometimes so eliminate dupes.
	for (const FString& FoundDirectory : TSet<FString>(LocalDirs))
	{
		if (bSkipDevelopmentScripts)
		{
			if (FoundDirectory == TEXT("Examples"))
				continue;
			if (FoundDirectory == TEXT("Dev"))
				continue;
			if (FoundDirectory == TEXT("Developers"))
				continue;
		}

		if (bSkipEditorScripts)
		{
			if (FoundDirectory == TEXT("Editor"))
				continue;
		}

		FindScriptFiles(
			FileManager,
			RelativeRoot / FoundDirectory,
			SearchDirectory / FoundDirectory,
			Pattern,
			OutFilenames,
			bSkipDevelopmentScripts,
			bSkipEditorScripts
		);
	}
}

void FAngelscriptManager::FindAllScriptFilenames(TArray<FFilenamePair>& OutFilenames)
{
	const bool bSkipDevelopmentScripts = !FAngelscriptManager::bUseEditorScripts;
	const bool bSkipEditorScripts = bSkipDevelopmentScripts;
                                                                                                     
	TSet<FString> SeenScriptFiles;

	for (auto& Path : AllRootPaths)
	{
		TArray<FFilenamePair> RootFiles;
		FindScriptFiles(
			IFileManager::Get(),
			TEXT(""),
			Path,
			TEXT("*.as"),
			RootFiles,
			bSkipDevelopmentScripts,
			bSkipEditorScripts);

		for (FFilenamePair& Filename : RootFiles)
		{
			const FString Identity = MakeAngelscriptPathIdentity(Filename.AbsolutePath);
			if (!SeenScriptFiles.Contains(Identity))
			{
				SeenScriptFiles.Add(Identity);
				OutFilenames.Add(MoveTemp(Filename));
			}
		}
	}
                                                                                                   
}

bool FAngelscriptManager::HasAnyDebugServerClients()
{
#if WITH_AS_DEBUGSERVER
	if (DebugServer == nullptr)
		return false;
	if (DebugServer->HasAnyClients())
		return true;
#endif
	return false;
}

void FAngelscriptManager::ReplaceScriptAssetContent(FString AssetName, TArray<FString> AssetContent)
{
                                                                                              
    using namespace AngelscriptCoreExtensionPoints;
    if (Private::DebugAccess().Enabled.load(std::memory_order_acquire))
    {
#if WITH_AS_DEBUGSERVER
        if (!IsInGameThread() || !DebugServer) return;
        auto Module = GetModuleContainingLiteralAsset(AssetName);
        if (!Module.IsValid() || Module->Code.IsEmpty()) return;
        for (FSocket* Target : DebugServer->GetDebugClients())
        {
            auto View = DebugServer->DebugView(Target, EDebugMessageType::ReplaceAssetDefinition, EDebugAccessPhase::Read);
            View.Scope = EDebugAccessScope::Script;
            View.ModuleGenerationId = { Module->ModuleName, Private::GetModuleGeneration(static_cast<asCModule*>(Module->ScriptModule)) };
            View.SourceIdentity = Module->Code[0].AbsoluteFilename;
            if (!DebugServer->IsDebugIdentityLive(View) || !Private::DebugAccess().Allow(View)) continue;
            Private::FDebugReadScope Read(View);
            Read.Reads.Add(View);
            if (!Private::AllowDebugModule(Module->ScriptModule)) continue;
            FAngelscriptReplaceAssetDefinition Message;
            Message.AssetName = AssetName;
            Message.Lines = AssetContent;
            DebugServer->SendMessageToClient(Target, EDebugMessageType::ReplaceAssetDefinition, Message);
        }
#endif
        return;
    }
                                                                                            
#if WITH_AS_DEBUGSERVER
	FAngelscriptReplaceAssetDefinition Message;
	Message.AssetName = AssetName;
	Message.Lines = AssetContent;
	DebugServer->SendMessageToAll(EDebugMessageType::ReplaceAssetDefinition, Message);
#endif
}

void FAngelscriptManager::InitialCompile()
{
	bool bLoadScriptsAsynchronous = true;
	if (FParse::Param(FCommandLine::Get(), TEXT("as-disable-asyncload")))
		bLoadScriptsAsynchronous = false;

	bool bSuccess = true;
	TArray<TSharedRef<FAngelscriptModuleDesc>> ModulesToCompile;
	TArray<FFilenamePair> Filenames;

	ResetDiagnostics();

	if (PrecompiledData != nullptr && bUsePrecompiledData && !bScriptDevelopmentMode)
	{
		FAngelscriptScopeTimer Timer(TEXT("instantiating precompiled descriptors"));

		// Use precompiled data instead of the preprocessor
		bUsedPrecompiledDataForPreprocessor = true;

                                                                                                                     
				ModulesToCompile.Append(PrecompiledData->GetModulesToCompile());
                                                                                                                   
		
#if AS_CAN_HOTRELOAD
		UE_LOG(Angelscript, Warning, TEXT("Using fully precompiled scripts. Hot reloading is disabled for this run."));
		UE_LOG(Angelscript, Warning, TEXT("Delete PrecompiledScript.Cache or run with -as-development-mode flag to enable hot reload."));
#endif
	}
	else
	{
		// Make sure we scan all plugins for script roots as well, now that we know we need them.
		AllRootPaths = MakeAllScriptRoots();
		for (const FString& Path : AllRootPaths)
		{
			UE_LOG(Angelscript, Display, TEXT("Angelscript root path: %s"), *Path);
		}

		// Use preprocessor to read script files from disk
		FAngelscriptPreprocessor Preprocessor;

		{
			FAngelscriptScopeTimer Timer(TEXT("load script files from disk"));

			/* Add all files from the script root recursively.*/
			FindAllScriptFilenames(Filenames);

                                                                                                         
#if !WITH_EDITOR
			if (bUsePrecompiledData && PrecompiledData == nullptr && Filenames.IsEmpty())
			{
				const TCHAR* CacheNames[] = {
					TEXT("PrecompiledScript.Cache"),
#if UE_BUILD_SHIPPING
					TEXT("PrecompiledScript_Shipping.Cache"),
#elif UE_BUILD_TEST
					TEXT("PrecompiledScript_Test.Cache"),
#elif UE_BUILD_DEVELOPMENT
					TEXT("PrecompiledScript_Development.Cache"),
#endif
				};
				for (const TCHAR* CacheName : CacheNames)
				{
					const FString CachePath = GetScriptRootDirectory() / CacheName;
					if (IFileManager::Get().FileExists(*CachePath))
					{
					UE_LOG(Angelscript, Fatal,
						TEXT("ASR-PRECOMPILED-NO-SOURCE: No compatible precompiled script cache and "
							"no script source files are available. Regenerate the cache or restore the script sources."));
					}
				}
			}
#endif
                                                                                                       

			for (FFilenamePair& Filename : Filenames)
				Preprocessor.AddFile(Filename.RelativePath, Filename.AbsolutePath, bLoadScriptsAsynchronous);
		}

		bSuccess = Preprocessor.Preprocess();
		ModulesToCompile = Preprocessor.GetModulesToCompile();
	}

	if (bSuccess)
	{
		TArray<TSharedRef<FAngelscriptModuleDesc>> CompiledModules;
		ECompileResult Result = CompileModules(ECompileType::Initial, ModulesToCompile, CompiledModules);
		if (Result == ECompileResult::Error)
		{
			bSuccess = false;
		}
	}
	else
	{
		UE_LOG(Angelscript, Error, TEXT("Angelscript preprocessing failed!"));
	}

	// Don't allow commandlets to run if angelscript is not there
	if (!bSuccess && (IsRunningCommandlet() || FParse::Param(FCommandLine::Get(), TEXT("as-exit-on-error"))))
	{
		UE_LOG(Angelscript, Error, TEXT("Cannot run when angelscript has failed to compile. Requesting exit."));

		GIsCriticalError = true;
		FPlatformMisc::RequestExit(true);
	}
	else if (!bSuccess)
	{
		bool bPreviousUseHotReloadCheckerThread = bUseHotReloadCheckerThread;

		// Next hot-reload compiles everything, since it's hard to tell what needs reloading.
		for (const FFilenamePair& Filename : Filenames)
			PreviouslyFailedReloadFiles.Add(Filename);

		volatile bool bErrorResponseDone = false;
		auto ShowErrorDialog = [&]()
		{
#if !PLATFORM_DESKTOP
			// On non-desktop platforms, we can't add a window to wait for a reload, so show an error and exit
			FString CompileDiagnostics = FormatDiagnostics();
			FString Message = FString::Printf(
				TEXT("Angelscript code failed to compile at engine startup:")
				TEXT("\n\n%s"),
				*CompileDiagnostics);

			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message));
			FPlatformMisc::RequestExit(true);
#else
			// Prematurely start the hot reload thread since we will be using it in our modal window
			bUseHotReloadCheckerThread = true;
			StartHotReloadThread();

			auto OpenScriptButton = SNew(SButton)
				.Text(FText::FromString("Open Angelscript workspace (VS Code)"))
				.OnClicked_Lambda([]() -> FReply
				{
					const FString ScriptPath = FPaths::ProjectDir() / TEXT("Script");
					const FString VSCodeWorkspacePath =  ConfigSettings->VSCodeWorkspacePath;
					FString ParamPath;
					if (VSCodeWorkspacePath.IsEmpty())
					{
						ParamPath = ScriptPath;
					}
					else
					{
						ParamPath = FPaths::ProjectDir() / VSCodeWorkspacePath;
					}
					FPlatformMisc::OsExecute(nullptr, TEXT("code"), *FString::Printf(TEXT("\"%s\""), *ParamPath));
					return FReply::Handled();
				});
			
			auto PromptWindow = SNew(SWindow)
				.Title(FText::FromString("Angelscript Compile Errors"))
				.ClientSize(FVector2D(800, 600))
				.SizingRule(ESizingRule::UserSized);

			TSharedPtr<SMultiLineEditableTextBox> PromptText;
			PromptWindow->SetContent(
				SNew(SBorder)
				[
					SNew(SVerticalBox)

					// Scrollable compile diagnostics
					+ SVerticalBox::Slot()
					.FillHeight(1.f)
					.Padding(10.f)
					[
						SAssignNew(PromptText, SMultiLineEditableTextBox)
						.IsReadOnly(true)
						.AutoWrapText(true)
					]

					// Open angelscript workspace button
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(10.f, 5.f, 10.f, 10.f)
					.HAlign(HAlign_Right)
					[
						OpenScriptButton
					]
				]);

			auto TickHandle = FSlateApplication::Get().GetOnModalLoopTickEvent().AddLambda([&](float DeltaTime)
			{
				if (PreviouslyFailedReloadFiles.Num() == 0)
				{
					// We succesfully compiled! Close the prompt.
					FSlateApplication::Get().RequestDestroyWindow(PromptWindow);
					bSuccess = true;
				}

				// Show an error and prompt for retry
				FString CompileDiagnostics = FormatDiagnostics();
				auto Message = FText::FromString(FString::Printf(
					TEXT("Angelscript code failed to compile at engine startup.\n")
					TEXT("Various assets will not load correctly without working angelscript code.\n")
					TEXT("\n\nPlease fix the errors and save the script files to proceed to open the editor.")
					TEXT("\n\n%s"),
					*CompileDiagnostics));
				// Don't update if not changed to make selection possible
				if (!PromptText->GetText().EqualTo(Message))
				{
					PromptText->SetText(Message);
				}

				// Make sure we detect hot reloads when we need them
				CheckForHotReload(ECompileType::FullReload);

				// Run the debug server if we have one to send diagnostics through
	#if WITH_AS_DEBUGSERVER
				if (DebugServer != nullptr)
					DebugServer->ProcessMessages();
	#endif
			});

			FSlateApplication::Get().AddModalWindow(PromptWindow, nullptr);
			FSlateApplication::Get().GetOnModalLoopTickEvent().Remove(TickHandle);

			if (!bSuccess)
			{
				FPlatformMisc::RequestExit(true);
				return;
			}
			else
			{
				bErrorResponseDone = true;
			}
#endif
		};

		if (IsInGameThread())
		{
			ShowErrorDialog();
		}
		else
		{
			AsyncTask(ENamedThreads::GameThread, [&]() { ShowErrorDialog(); });

			while (!bErrorResponseDone)
				FPlatformProcess::Sleep(0.01f);
		}

		// Reset the hot reload detection mmethod we were using
		bUseHotReloadCheckerThread = bPreviousUseHotReloadCheckerThread;
	}

	// In order to provide proper support for tests that need the AssetManager
	// and UPrimaryDataAsset already created, we need to delay the test discovery
	// until the initial scan is finished.
	FCoreDelegates::OnPostEngineInit.AddLambda([&]()
	{
		UAssetManager* AssetManager = UAssetManager::GetIfInitialized();
		if (AssetManager != nullptr)
		{
			AssetManager->CallOrRegister_OnCompletedInitialScan(
				FSimpleMulticastDelegate::FDelegate::CreateLambda([&]() {
					DiscoverTests();
					bCompletedAssetScan = true;
				})
			);
		}
		else
		{
			UE_LOG(Angelscript, Warning, TEXT("Asset Manager was not ready in PostEngineInit. Tests are discovered without completing an initial asset scan."));
			DiscoverTests();
		}
	});

	bDidInitialCompileSucceed = bSuccess;
	bIsInitialCompileFinished = true;

#if WITH_EDITOR
	if (FParse::Param(FCommandLine::Get(), TEXT("dump-as-doc")))
	{
		FAngelscriptDocs::DumpDocumentation(Engine);
		                                                                                                
		// The editor still loads its startup map after engine-loop initialization.
		auto QueueDocumentationExit = []()
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
			{
				FPlatformMisc::RequestExit(false);
				return false;
			}));
		};
		if (GIsRunning)
		{
			QueueDocumentationExit();
		}
		else
		{
			FCoreDelegates::OnFEngineLoopInitComplete.AddLambda(QueueDocumentationExit);
		}
		                                                                                              
	}
#endif
}

void FAngelscriptManager::DiscoverTests()
{
#if WITH_EDITOR
	if (!GetDefault<UAngelscriptTestSettings>()->bEnableTestDiscovery)
	{
		return;
	}
	if (FAngelscriptManager::bSimulateCooked || IsRunningCookCommandlet())
	{
		// It doesn't make sense to run tests in simulate cooked mode since that's meant to simulate the
		// AS that runs in a server or client - tests will never run there. Likewise actually cooking.
		return;
	}
	for (auto& ActiveModule : GetActiveModules())
	{
		DiscoverUnitTests(*ActiveModule, ActiveModule->UnitTestFunctions);
		DiscoverIntegrationTests(*ActiveModule, ActiveModule->IntegrationTestFunctions);
	}
#endif
}

                                                                                              
void FAngelscriptManager::StopExtensionDebugAccess()
{
    auto& Access = AngelscriptCoreExtensionPoints::Private::DebugAccess();
    if (!Access.Enabled.load(std::memory_order_acquire)) return;
#if WITH_AS_DEBUGSERVER
    if (DebugServer) DebugServer->DrainDebugAccess();
    delete DebugServer;
    DebugServer = nullptr;
#endif
    FScopeLock Lock(&Access.Mutex);
    Access.bClosing = true;
}

                                                                                            
                                                                                                   
void FAngelscriptManager::StopExtensionDebugPolicy()
{
    auto& Policy = AngelscriptCoreExtensionPoints::Private::DebugStartPolicy();
    if (!Policy.Handle.IsValid()) return;
#if WITH_AS_DEBUGSERVER
    delete DebugServer;
    DebugServer = nullptr;
#endif
    Policy.Detach();
}
                                                                                                 
                                                                                                            
bool FAngelscriptManager::ReportNativeReloadFailure()
{
	if (IsInGameThread() && ActiveNativeReloadFailure != nullptr)
	{
		*ActiveNativeReloadFailure = true;
		if (AngelscriptReloadSafety::IsCommittedReloadActive())
			AngelscriptReloadSafety::StopCommittedReload(TEXT("native_reinstance"), TEXT("Native reload did not complete"));
		return true;
	}
	return false;
}
                                                                                                          
                                                                                                        
namespace
{
FString ReloadContentIdentity(const FString& Text)
{
    FTCHARToUTF8 Bytes(*Text, Text.Len());
    FSHAHash Hash;
    FSHA1::HashBuffer(Bytes.Get(), Bytes.Length(), Hash.Hash);
    return Hash.ToString();
}
bool IsExplicitReloadUnsafe()
{
    auto& Context = FUObjectThreadContext::Get();
    return IsGarbageCollecting() || IsAsyncLoading() || IsLoading()
        || Context.SyncLoadUsingAsyncLoaderCount != 0 || Context.AsyncPackage != nullptr
        || Context.IsInConstructor != 0 || Context.IsRoutingPostLoad
        || Context.GetSerializeContext()->SerializedObject != nullptr
        || !IsAngelscriptRuntimeGcCompilationAvailable()
        || IsAngelscriptExecutionShutdownStarted();
}
}
AngelscriptCoreExtensionPoints::EReloadAdmission FAngelscriptManager::TryExplicitReloadRequest(
    const AngelscriptCoreExtensionPoints::FExplicitReloadRequest& Request,
    TFunctionRef<void(const AngelscriptCoreExtensionPoints::FReloadResultView&)> Complete, FString& Error)
{
    using namespace AngelscriptCoreExtensionPoints;
    if (!IsInGameThread() || !Request.bFullReload || Request.Files.IsEmpty() || bUsedPrecompiledDataForPreprocessor)
    { Error = TEXT("Explicit full reload requires source input on the game thread."); return EReloadAdmission::Invalid; }
    TSet<FString> RelativePaths;
    TSet<FString> AbsolutePaths;
    for (const auto& File : Request.Files)
    {
        FString Relative = File.RelativePath;
        FString Absolute = File.AbsolutePath;
        FPaths::NormalizeFilename(Relative);
        FPaths::NormalizeFilename(Absolute);
        if (Relative != File.RelativePath || Absolute != File.AbsolutePath
            || !FPaths::IsRelative(Relative) || FPaths::IsRelative(Absolute)
            || Relative.IsEmpty() || Relative.Contains(TEXT("..")) || Absolute.Contains(TEXT(".."))
            || !Relative.EndsWith(TEXT(".as")) || !Absolute.EndsWith(TEXT("/") + Relative)
            || RelativePaths.Contains(Relative) || AbsolutePaths.Contains(Absolute))
        { Error = TEXT("Invalid or duplicate explicit reload path pair."); return EReloadAdmission::Invalid; }
        RelativePaths.Add(Relative);
        AbsolutePaths.Add(Absolute);
    }
    if (!bIsInitialCompileFinished || bIsCompilingModules || bIsHotReloading || ActiveExplicitReload
        || bWaitingForHotReloadResults || !DeferredSourceCompilations.IsEmpty()
        || IsAngelscriptExecutionWriterHeldByCurrentThread() || IsExplicitReloadUnsafe()) return EReloadAdmission::Busy;
    FReloadResultView Result;
    Result.RequestId = Request.RequestId;
    {
        FAngelscriptExecutionWriteScope Writer(FAngelscriptExecutionWriteScope::EAcquire::Try);
        if (!Writer.IsAcquired() || IsExplicitReloadUnsafe()) return EReloadAdmission::Busy;
        Result.BatchId = ++NextExplicitBatchId;
        TGuardValue<FReloadResultView*> ResultScope(ActiveExplicitReload, &Result);
        TGuardValue<const FExplicitReloadRequest*> RequestScope(ActiveExplicitRequest, &Request);
        TArray<FFilenamePair> Files;
        for (const auto& File : Request.Files) Files.Add({File.AbsolutePath, File.RelativePath});
        auto AddWatcherInput = [&](const FFilenamePair& File)
        {
            if (const auto* Consumed = ConsumedExplicitSourceIdentities.Find(File.RelativePath))
            {
                FString Current;
                const bool bExists = IFileManager::Get().FileExists(*File.AbsolutePath);
                if ((!bExists && *Consumed == TEXT("deleted"))
                    || (bExists && FFileHelper::LoadFileToString(Current, *File.AbsolutePath)
                        && *Consumed == ReloadContentIdentity(Current))) return;
            }
            Files.AddUnique(File);
        };
        for (const auto& File : FileChangesDetectedForReload) AddWatcherInput(File);
        for (const auto& File : FileDeletionsDetectedForReload) AddWatcherInput(File);
        for (const auto& File : QueuedFullReloadFiles) Files.AddUnique(File);
        FileChangesDetectedForReload.Empty();
        FileDeletionsDetectedForReload.Empty();
        QueuedFullReloadFiles.Empty();
        // Record the timestamp before loading. A later edit must remain observable.
        TMap<FString, FDateTime> ObservedTimes;
        for (const auto& File : Files)
            ObservedTimes.Add(File.RelativePath, IFileManager::Get().GetTimeStamp(*File.AbsolutePath));
        for (const auto& File : PreviouslyFailedReloadFiles)
            ObservedTimes.Add(File.RelativePath, IFileManager::Get().GetTimeStamp(*File.AbsolutePath));
        const bool bSuccess = PerformAutomaticHotReload(ECompileType::FullReload, Files);
        if (bSuccess && Result.CompileResult.IsSet()
            && Result.CompileResult.GetValue() == ECompileResult::FullyHandled)
        {
            Result.Terminal = EReloadTerminal::Committed;
            Result.FailureStage = EReloadFailureStage::None;
        }
        // The checker is idle while GT owns these maps. Do not acknowledge new edits
        // observed during a preprocessor callback or compilation.
        for (const auto& Input : Result.Inputs)
        {
            ConsumedExplicitSourceIdentities.Add(Input.RelativePath,
                Input.bDeleted ? TEXT("deleted") : Input.ContentIdentity);
            const auto* Time = ObservedTimes.Find(Input.RelativePath);
            if (Time && *Time == IFileManager::Get().GetTimeStamp(*Input.AbsolutePath))
                FileHotReloadState.FindOrAdd(Input.RelativePath).LastChange = *Time;
        }
    }
    // The writer and all transaction pointers are gone before delivery. Completion
    // is still non-reentrant and cannot begin another compilation.
    TGuardValue<bool> CompletionGuard(bIsCompilingModules, true);
    Complete(Result);
    return EReloadAdmission::Accepted;
}
                                                                                                      
bool FAngelscriptManager::PerformHotReload(ECompileType CompileType, const TArray<FFilenamePair>& InReloadFiles)
{
	TGuardValue<bool> ScopeHotReloading(FAngelscriptManager::bIsHotReloading, true);
                                                                                                                     
#if WITH_EDITOR
	if (CompileType == ECompileType::FullReload && IsInGameThread())
	{
		FUObjectThreadContext& ThreadContext = FUObjectThreadContext::Get();
		// IsLoading only tracks BeginLoad/EndLoad, not AsyncLoading2 callbacks.
		// Refuse on the loader's stack before attempting a full async flush.
		if (IsLoading() || ThreadContext.SyncLoadUsingAsyncLoaderCount != 0
			|| ThreadContext.AsyncPackage != nullptr || ThreadContext.IsInConstructor != 0
			|| ThreadContext.IsRoutingPostLoad || ThreadContext.GetSerializeContext()->SerializedObject != nullptr)
		{
			AngelscriptReloadSafety::ShouldDeferForPackageLoading();
			{
				PreviouslyFailedReloadFiles.Append(InReloadFiles);
				QueueAngelscriptRuntimeGcCompilationRetry();
			}
			return false;
		}
                                                                                                                   
                                                                                                        
    if (!ActiveExplicitReload)
                                                                                                      
                                                                                                                                  
		if (IsAsyncLoading())
			FlushAsyncLoading();
	}
#endif
                                                                                                                                
	FAngelscriptScopeTimer Timer(TEXT("==script reload total =="));

	// Create progress indicator
	FScopedSlowTask SlowTask(3.f, FText::FromString(TEXT("Angelscript Hot Reload")));
	if (CompileType == ECompileType::FullReload && bIsInitialCompileFinished)
		SlowTask.MakeDialogDelayed(0.5f);
	SlowTask.EnterProgressFrame(0.5f);

	FAngelscriptPreprocessor Preprocessor;

                                                                                                        
    if (ActiveExplicitReload && IsExplicitReloadUnsafe())
    {
        ActiveExplicitReload->FailureStage = AngelscriptCoreExtensionPoints::EReloadFailureStage::Admission;
        ActiveExplicitReload->Terminal = IsAngelscriptExecutionShutdownStarted()
            ? AngelscriptCoreExtensionPoints::EReloadTerminal::Cancelled
            : AngelscriptCoreExtensionPoints::EReloadTerminal::Failed;
        PreviouslyFailedReloadFiles.Append(InReloadFiles);
        return false;
    }
                                                                                                      
	TSet<FFilenamePair> AlreadyDeletedFiles;
                                                                                                        
    if (ActiveExplicitRequest)
        for (const auto& File : ActiveExplicitRequest->Files)
            if (File.bDeleted) AlreadyDeletedFiles.Add({File.AbsolutePath, File.RelativePath});
                                                                                                      
	TArray<FFilenamePair> FileList;
	FileList.Append(InReloadFiles);

	// Any files we tried to reload before but failed to should also be reload now.
	auto& FileManager = IFileManager::Get();
	for (auto& FailedFile : PreviouslyFailedReloadFiles)
	{
		// If it was already deleted before, remember that
		if (!FileManager.FileExists(*FailedFile.AbsolutePath))
			AlreadyDeletedFiles.Add(FailedFile);

		FileList.AddUnique(FailedFile);
	}
	PreviouslyFailedReloadFiles.Empty();

	// Build a set of all files which are dependent on any of the modified files,
	// such that we can hot reload all of them.
	TSet<FFilenamePair> FilesToHotReload;
	if (FileList.Num() > 0)
	{
		// When using recompile avoidance, dependency handling is done by the compile step,
		// so we don't track it here, we only reload actually changed files.
		FilesToHotReload.Append(FileList);
	}

	// Mark all needed files for preprocessing
	for (const auto& PathPair : FilesToHotReload)
	{
		const bool bTreatAsDeleted = AlreadyDeletedFiles.Num() != 0 && AlreadyDeletedFiles.Contains(PathPair);
		Preprocessor.AddFile(PathPair.RelativePath, PathPair.AbsolutePath, false, bTreatAsDeleted);
	}

                                                                                                        
    if (ActiveExplicitReload)
    {
        for (const auto& File : Preprocessor.Files)
        {
            AngelscriptCoreExtensionPoints::FReloadInput Input;
            Input.RelativePath = File.RelativeFilename;
            Input.AbsolutePath = File.AbsoluteFilename;
            Input.bDeleted = File.bTreatAsDeleted;
            Input.ContentIdentity = ReloadContentIdentity(File.RawCode);
            ActiveExplicitReload->Inputs.Add(MoveTemp(Input));
        }
        for (const auto& Expected : ActiveExplicitRequest->Files)
        {
            if (Expected.ExpectedContentIdentity.IsEmpty()) continue;
            const auto* Loaded = ActiveExplicitReload->Inputs.FindByPredicate([&](const auto& Input)
            { return Input.RelativePath == Expected.RelativePath && Input.AbsolutePath == Expected.AbsolutePath; });
            if (!Loaded || Loaded->bDeleted || Loaded->ContentIdentity != Expected.ExpectedContentIdentity)
            {
                ActiveExplicitReload->FailureStage = AngelscriptCoreExtensionPoints::EReloadFailureStage::Preprocess;
                UE_LOG(Angelscript, Error, TEXT("Explicit reload decoded content identity mismatch: %s"), *Expected.RelativePath);
                return false;
            }
        }
    }
                                                                                                      
	bool bPreprocessSuccess = Preprocessor.Preprocess();
	if (!bPreprocessSuccess)
	{
		UE_LOG(Angelscript, Error, TEXT("Hot reload failed in preprocessing. Keeping all old angelscript code."));
		PreviouslyFailedReloadFiles.Append(FileList);
		EmitDiagnostics();
		return false;
	}

	// Notify for progress after preprocessor
	SlowTask.EnterProgressFrame(2.5f);

	TArray<TSharedRef<FAngelscriptModuleDesc>> CompiledModules;
                                                                                                        
    if (ActiveExplicitReload && IsExplicitReloadUnsafe())
    {
        ActiveExplicitReload->FailureStage = AngelscriptCoreExtensionPoints::EReloadFailureStage::Admission;
        ActiveExplicitReload->Terminal = IsAngelscriptExecutionShutdownStarted()
            ? AngelscriptCoreExtensionPoints::EReloadTerminal::Cancelled
            : AngelscriptCoreExtensionPoints::EReloadTerminal::Failed;
        PreviouslyFailedReloadFiles.Append(FileList);
        return false;
    }
                                                                                                      
	ECompileResult Result = CompileModules(CompileType, Preprocessor.GetModulesToCompile(), CompiledModules);
                                                                                                        
    if (ActiveExplicitReload)
    {
        ActiveExplicitReload->CompileResult = Result;
        if (ActiveExplicitReload->FailureStage != AngelscriptCoreExtensionPoints::EReloadFailureStage::Admission)
            ActiveExplicitReload->FailureStage = Result == ECompileResult::NativeReloadFailed
                ? AngelscriptCoreExtensionPoints::EReloadFailureStage::NativeReload
                : AngelscriptCoreExtensionPoints::EReloadFailureStage::Compile;
        if (Result != ECompileResult::FullyHandled && Result != ECompileResult::NativeReloadFailed)
            PreviouslyFailedReloadFiles.Append(FileList);
    }
                                                                                                      
                                                                                                                  
	if (Result == ECompileResult::NativeReloadFailed || Result == ECompileResult::Deferred)
		return false;
                                                                                                                
	if (Result == ECompileResult::ErrorNeedFullReload)
	{
		return false;
	}
	else if (Result == ECompileResult::Error)
	{
		return false;
	}

	// In the scenario where the initial compile fails and the user presses "Try Again" GEngine is nullptr.
	// Since the unit tests assumes an existing GEngine we need to skip the unit testing in that case.
	// Asset Manager initial scan should be completed also to queue tests for executing after hot reload finishes.
	if (GEngine && bCompletedAssetScan && HotReloadTestRunner != nullptr && HotReloadTestRunner->ShouldRunUnitTestsOnHotReload())
	{
		TArray<FString> RelativeFileList;
		RelativeFileList.Reserve(FileList.Num());
		for (const auto& FilenamePair : FileList)
		{
			RelativeFileList.Add(FilenamePair.RelativePath);
		}
		HotReloadTestRunner->PrepareTests(GetActiveModules(), CompiledModules, RelativeFileList);
	}

	if(Result == ECompileResult::FullyHandled || Result == ECompileResult::PartiallyHandled)
	{
		FAngelscriptPostCompileClassCollection& PostCompileDelegate = FAngelscriptCodeModule::GetPostCompileClassCollection();
			if (PostCompileDelegate.IsBound())
				PostCompileDelegate.Broadcast(CompiledModules);
	}

#if WITH_AS_DEBUGSERVER
	// Make sure all our breakpoints are applied to modules that might be newly compiled now
	if (DebugServer != nullptr)
		DebugServer->ReapplyBreakpoints();
#endif

	return true;
}

bool FAngelscriptManager::VerifyPropertySpecifiers(const TArray<TSharedRef<FAngelscriptModuleDesc>>& Modules)
{
	bool bPassedVerification = true;
	for (const TSharedRef<FAngelscriptModuleDesc>& Module : Modules)
	{
		for (const TSharedRef<FAngelscriptClassDesc>& Class : Module->Classes)
		{
			for (const TSharedRef<FAngelscriptPropertyDesc>& Property : Class->Properties)
			{
				FString* RepNotifyFunc = Property->Meta.Find(NAME_ReplicatedUsing);
				bPassedVerification &= VerifyRepFunc(RepNotifyFunc, Property, Class, Module);

				FString* BlueprintSetFunc = Property->Meta.Find(NAME_BlueprintSetter);
				bPassedVerification &= VerifyBlueprintSetFunc(BlueprintSetFunc, Property, Class, Module);

				FString* BlueprintGetFunc = Property->Meta.Find(NAME_BlueprintGetter);
				bPassedVerification &= VerifyBlueprintGetFunc(BlueprintGetFunc, Property, Class, Module);
			}
		}
	}

	return bPassedVerification;
}

bool FAngelscriptManager::VerifyRepFunc(FString* FuncName, const TSharedRef<FAngelscriptPropertyDesc>& Property,
	const TSharedRef<FAngelscriptClassDesc>& Class, const TSharedRef<FAngelscriptModuleDesc>& Module)
{
	if (FuncName != nullptr)
	{
		auto FuncDesc = Class->GetMethod(*FuncName);
		// First make sure we can find the method
		if (!FuncDesc.IsValid())
		{
			ScriptCompileError(Module, Property->LineNumber,
				FString::Printf(TEXT("The function '%s' which is specified for %s on property %s::%s "
									 "could not be found within the script class. (It also has to be UFUNCTION())"),
					**FuncName,
					*Property->PropertyName,
					*Class->ClassName,
					*Property->PropertyName
				)
			);
			return false;
		}

		// Having an ReplicatedUsing callback with 0 arguments is OK, we only need to verify the argument if we actually
		// have one!
		if (FuncDesc->Arguments.Num() > 0)
		{
			if (FuncDesc->Arguments.Num() > 1)
			{
				ScriptCompileError(Module, FuncDesc->LineNumber,
					FString::Printf(TEXT("The function '%s' which is specified for ReplicatedUsing on property %s::%s "
										 "can not have more than 1 argument."),
						**FuncName,
						*Class->ClassName,
						*Property->PropertyName
					)
				);
				return false;
			}

			const FAngelscriptTypeUsage& FuncArgType = FuncDesc->Arguments[0].Type;
			const FAngelscriptTypeUsage& PropType = Property->PropertyType;

			// The type of the argument in the function has to be the same as the type of the variable we're
			// replicating!
			if (!FuncArgType.EqualsUnqualified(PropType))
			{
				ScriptCompileError(Module, FuncDesc->LineNumber,
					FString::Printf(TEXT("The function '%s' which is specified for ReplicatedUsing on property %s::%s "
										 "takes an argument of type '%s', but the value replicated is of type '%s'."),
						**FuncName,
						*Class->ClassName,
						*Property->PropertyName,
						*FuncArgType.GetFriendlyTypeName(),
						*PropType.GetFriendlyTypeName()
					)
				);
				return false;
			}
		}
	}
	return true;
}

bool FAngelscriptManager::VerifyBlueprintSetFunc(FString* FuncName,
	const TSharedRef<FAngelscriptPropertyDesc>& Property, const TSharedRef<FAngelscriptClassDesc>& Class,
	const TSharedRef<FAngelscriptModuleDesc>& Module)
{
	if (FuncName != nullptr)
	{
		auto FuncDesc = Class->GetMethod(*FuncName);
		// First make sure we can find the method
		if (!FuncDesc.IsValid())
		{
			ScriptCompileError(Module, Property->LineNumber,
				FString::Printf(TEXT("The function '%s' which is specified for BlueprintSetter on property %s::%s "
									 "could not be found within the script class. (It also has to be UFUNCTION())"),
					**FuncName,
					*Class->ClassName,
					*Property->PropertyName
				)
			);
			return false;
		}

		// Having an BlueprintSetter callback requires a func with one argument matching the property type
		if (FuncDesc->Arguments.Num() == 1)
		{
			const FAngelscriptTypeUsage& FuncArgType = FuncDesc->Arguments[0].Type;
			const FAngelscriptTypeUsage& PropType = Property->PropertyType;

			// The type of the argument in the function has to be the same as the type of the variable we're
			// replicating!
			if (!FuncArgType.EqualsUnqualified(PropType))
			{
				ScriptCompileError(Module, FuncDesc->LineNumber,
					FString::Printf(TEXT("The function '%s' which is specified for BlueprintSetter on property %s::%s "
										 "takes an argument of type '%s', but the value written is of type '%s'."),
						**FuncName,
						*Class->ClassName,
						*Property->PropertyName,
						*FuncArgType.GetFriendlyTypeName(),
						*PropType.GetFriendlyTypeName()
					)
				);
				return false;
			}
		}
		else
		{
			ScriptCompileError(Module, Property->LineNumber,
				FString::Printf(TEXT("The function '%s' which is specified for BlueprintSetter on property %s::%s "
									 "should take exactly 1 argument."),
					**FuncName,
					*Class->ClassName,
					*Property->PropertyName
				)
			);
			return false;
		}
	}
	return true;
}

bool FAngelscriptManager::VerifyBlueprintGetFunc(FString* FuncName,
	const TSharedRef<FAngelscriptPropertyDesc>& Property, const TSharedRef<FAngelscriptClassDesc>& Class,
	const TSharedRef<FAngelscriptModuleDesc>& Module)
{
	if (FuncName != nullptr)
	{
		auto FuncDesc = Class->GetMethod(*FuncName);
		// First make sure we can find the method
		if (!FuncDesc.IsValid())
		{
			ScriptCompileError(Module, Property->LineNumber,
				FString::Printf(TEXT("The function '%s' which is specified for BlueprintGetter on property %s::%s "
									 "could not be found within the script class. (It also has to be UFUNCTION())"),
					**FuncName,
					*Class->ClassName,
					*Property->PropertyName
				)
			);
			return false;
		}

		// BlueprintGetters need to be BlueprintPure
		if (!FuncDesc->bBlueprintPure)
		{
			ScriptCompileError(Module, Property->LineNumber,
				FString::Printf(TEXT("The function '%s' which is specified for BlueprintGetter on property %s::%s "
									 "needs to be marked as BlueprintPure."),
					**FuncName,
					*Class->ClassName,
					*Property->PropertyName
				)
			);
			return false;
		}

		// Having an BlueprintGetter callback requires a function with 0 arguments
		if (FuncDesc->Arguments.Num() == 0)
		{
			const FAngelscriptTypeUsage& FuncRetType = FuncDesc->ReturnType;
			const FAngelscriptTypeUsage& PropType = Property->PropertyType;

			// The type of the argument in the function has to be the same as the type of the variable we're
			// replicating!
			if (!FuncRetType.EqualsUnqualified(PropType))
			{
				FString FriendlyTypeName = FuncRetType.Type == NULL ? FString("void") : *FuncRetType.GetFriendlyTypeName();
				ScriptCompileError(Module, FuncDesc->LineNumber,
					FString::Printf(TEXT("The function '%s' which is specified for BlueprintGetter on property %s::%s "
										 "returns type '%s', but the value read is of type '%s'."),
						**FuncName,
						*Class->ClassName,
						*Property->PropertyName,
						*FriendlyTypeName,
						*PropType.GetFriendlyTypeName()
					)
				);
				return false;
			}
		}
		else
		{
			ScriptCompileError(Module, Property->LineNumber,
				FString::Printf(TEXT("The function '%s' which is specified for BlueprintGetter on property %s::%s "
									 "should not take any arguments."),
					**FuncName,
					*Class->ClassName,
					*Property->PropertyName
				)
			);
			return false;
		}
	}
	return true;
}

                                                                                                       
bool FAngelscriptManager::PerformAutomaticHotReload(ECompileType CompileType, const TArray<FFilenamePair>& FileList)
{
	if (!AngelscriptCoreExtensionPoints::GHasReloadObservers)
		return PerformHotReload(CompileType, FileList);
	AngelscriptCoreExtensionPoints::NotifyAutomaticReloadBegin();
	const bool bSuccess = PerformHotReload(CompileType, FileList);
	const bool bCompleted = bSuccess && (!ActiveExplicitReload ||
		(ActiveExplicitReload->CompileResult.IsSet() && ActiveExplicitReload->CompileResult.GetValue() == ECompileResult::FullyHandled));
	AngelscriptCoreExtensionPoints::NotifyAutomaticReloadComplete(bCompleted);
	return bSuccess;
}
                                                                                                     
void FAngelscriptManager::CheckForHotReload(ECompileType CompileType)
{
	// If we used precompiled data we can't hot reload at all
	if (bUsedPrecompiledDataForPreprocessor)
		return;

	if (bUseHotReloadCheckerThread)
	{
		// Still waiting for hot reload results to come back,
		// so don't do anything for now.
		if (bWaitingForHotReloadResults)
			return;
	}
	else
	{
		// Saving a file often sends more than one change notification, so give a small time window to capture them all
		if (FPlatformTime::Seconds() - LastFileChangeDetectedTime < 0.025)
			return;
	}

                                                                                                       
	if (AngelscriptCoreExtensionPoints::GHasReloadObservers && IsInGameThread() && AngelscriptCoreExtensionPoints::ShouldDeferAutomaticReload())
		return;
                                                                                                     

                                                                                                                                      
	// Leave watcher events queued during compile/reload callouts, including explicit transactions.
	if (!IsInGameThread() || bIsHotReloading || bIsCompilingModules)
		return;

	// Check if anything is queued for hot reload
	TArray<FFilenamePair> FileList;

	FileList.Append(FileChangesDetectedForReload);
	FileChangesDetectedForReload.Empty();

	// If any files were deleted, this should also cause a hotreload
	// We delay hotreloads from deletions slightly so if this was a rename instead of a delete we will see the new file right away
	if (FileList.Num() != 0 || FPlatformTime::Seconds() - LastFileChangeDetectedTime > 0.2)
	{
		for (const auto& DeletedFile : FileDeletionsDetectedForReload)
			FileList.AddUnique(DeletedFile);
		FileDeletionsDetectedForReload.Empty();
	}

                                                                                                                                    
                                                                                                        
    if (!ConsumedExplicitSourceIdentities.IsEmpty())
    {
        FileList.RemoveAll([&](const FFilenamePair& File)
        {
            const auto* Consumed = ConsumedExplicitSourceIdentities.Find(File.RelativePath);
            if (!Consumed) return false;
            FString Current;
            const bool bExists = IFileManager::Get().FileExists(*File.AbsolutePath);
            const bool bRead = !bExists || FFileHelper::LoadFileToString(Current, *File.AbsolutePath);
            const FString Identity = bExists ? ReloadContentIdentity(Current) : TEXT("deleted");
            if (bRead && *Consumed == Identity) return true;
            ConsumedExplicitSourceIdentities.Remove(File.RelativePath);
            return false;
        });
    }
                                                                                                      
                                                                                                                                                   
	if (CompileType != ECompileType::SoftReloadOnly)
	{
		for (const auto& QueuedFile : QueuedFullReloadFiles)
			FileList.AddUnique(QueuedFile);
		QueuedFullReloadFiles.Empty();
	}

                                                                                                                                                 
                                                                                                                                     
	const bool bGcCompilationAvailable = IsAngelscriptRuntimeGcCompilationAvailable();
	if (bGcCompilationAvailable && ConsumeAngelscriptRuntimeGcCompilationRetry())
		for (const auto& FailedFile : PreviouslyFailedReloadFiles)
			FileList.AddUnique(FailedFile);
	if (FileList.Num() != 0 && !bGcCompilationAvailable)
	{
		// Keep original keys even when a removed module has no Code sections to restore later.
		PreviouslyFailedReloadFiles.Append(FileList);
		QueueAngelscriptRuntimeGcCompilationRetry();
		FileList.Empty();
	}

	if (FileList.Num() != 0)
	{
		// Keep the complete request if admission later refuses, including earlier failed removals.
		for (const auto& FailedFile : PreviouslyFailedReloadFiles)
			FileList.AddUnique(FailedFile);
		// Background task gave us stuff to reload, so do it now
		const bool bReloadCompleted = PerformAutomaticHotReload(CompileType, FileList);
		// Preprocessing/progress can create a plan after the availability query.
		if (!bReloadCompleted && HasAngelscriptRuntimeGcCompilationRetry())
			PreviouslyFailedReloadFiles.Append(FileList);
	}
                                                                                                                                   

	// Kick off a new check cycle if we are using the checker thread
	if (bUseHotReloadCheckerThread)
	{
		// Spawn new background task to check for reloads
		bWaitingForHotReloadResults = true;
	}
}

static bool HasGameWorld()
{
	for(const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		// Context.World() can be null when running with auto login in PIE
		if(Context.World() != nullptr && Context.World()->IsGameWorld())
		{
			return true;
		}
	}
	return false;
}

void FAngelscriptManager::Tick(float DeltaTime)
{
                                                                                                   
	DrainDeferredSourceCompilations();
                                                                                                 

#if AS_CAN_HOTRELOAD
	if (bScriptDevelopmentMode)
	{
		// In the scenario where the initial compile fails and the user press "Try Again" GEngine is nullptr.
		// Since the unit tests assumes an existing GEngine we need to skip the unit testing in that case.
		if (GEngine != nullptr && HotReloadTestRunner != nullptr)
		{
			bool AllUnitTestsPass = HotReloadTestRunner->RunTests(this);
			if (!AllUnitTestsPass)
			{
				EmitDiagnostics();
			}
		}

		// Only check for hot reloads periodically instead of every tick
		if (bUseHotReloadCheckerThread)
		{
			double CurrentTime = FPlatformTime::Seconds();
			if (NextHotReloadCheck > CurrentTime && !bWaitingForHotReloadResults)
				return;
			NextHotReloadCheck = CurrentTime + 0.1;
		}

		// If we're in PIE or cooked, only soft reloads are allowed,
		// otherwise we can do a full reload and reinstantiate all
		// editor objects using unreal's hot reload mechanisms.
		if (!GIsEditor || HasGameWorld())
		{
			CheckForHotReload(ECompileType::SoftReloadOnly);
		}
		else
		{
			CheckForHotReload(ECompileType::FullReload);
		}
	}
#endif

#if WITH_AS_DEBUGSERVER
	if(DebugServer != nullptr)
		DebugServer->Tick();
#endif


	// If this is ever not null during this tick, something changed
	// the world context without resetting it. Very bad
	UE_CLOG(CurrentWorldContext != nullptr, Angelscript, Fatal, TEXT("Angelscript world context was improperly restored after use!"));
}

TStatId FAngelscriptManager::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(FAngelscriptManager, STATGROUP_Tickables);
}

void FAngelscriptManager::CheckForFileChanges()
{
	ensure(bUseHotReloadCheckerThread);

#if AS_PRINT_STATS
	double StartCompute = FPlatformTime::Seconds();
#endif

	// Clear any previous data we had
	FileChangesDetectedForReload.Empty();

	// Check all files in script directory for hot reload need
	auto& FileManager = IFileManager::Get();

	TArray<FFilenamePair> Filenames;
	FindAllScriptFilenames(Filenames);

	for (FFilenamePair& Filename : Filenames)
	{
		FDateTime FileTime = FileManager.GetTimeStamp(*Filename.AbsolutePath);

		FHotReloadState* FileState = FileHotReloadState.Find(Filename.RelativePath);
		if (FileState == nullptr)
		{
			// File didn't exist before, so definitely hot reload it
			FileChangesDetectedForReload.Add(Filename);

			FHotReloadState NewState;
			NewState.LastChange = FileTime;
			FileHotReloadState.Add(Filename.RelativePath, NewState);
		}
		else if (FileTime != FileState->LastChange)
		{
			// File on disk is newer, queue reload
			FileChangesDetectedForReload.Add(Filename);
			FileState->LastChange = FileTime;
		}
	}

#if AS_PRINT_STATS
	double EndCompute = FPlatformTime::Seconds();
	if (FileChangesDetectedForReload.Num() != 0)
	{
		UE_LOG(Angelscript, Log, TEXT("scanning for changed files took %.3f ms"), (EndCompute - StartCompute) * 1000);
	}
#endif
}

                                                                                                       
void FAngelscriptManager::ReleaseModuleCacheIdleContexts(const TArray<TSharedRef<FAngelscriptModuleDesc>>& Modules)
{
    check(IsInGameThread() && IsAngelscriptExecutionWriterHeldByCurrentThread());
    auto UnprepareOwned = [&](const TArray<asCContext*>& Contexts)
    {
        for (auto* Context : Contexts)
        {
            // Pool ownership, not context state alone, proves the context idle.
            auto* Function = Context->m_initialFunction;
            if (!Function) continue;
            for (const auto& Module : Modules)
                if (Function->module == Module->ScriptModule) { Context->Unprepare(); break; }
        }
    };
    // Detach before running destructors: callbacks may request another context.
    auto& Local = GAngelscriptContextPool.FreeContexts;
    auto LocalIdle = MoveTemp(Local);
    Local.Reset();
    UnprepareOwned(LocalIdle);
    for (auto* Context : LocalIdle)
        if (Local.Num() < AS_MAX_POOLED_CONTEXTS) Local.Add(Context); else Context->Release();
    TArray<asCContext*> GlobalIdle;
    {
        FScopeLock Lock(&GlobalContextPoolLock);
        GlobalIdle = MoveTemp(GlobalContextPool);
        GlobalContextPool.Reset();
    }
    UnprepareOwned(GlobalIdle);
    TArray<asCContext*> Overflow;
    {
        FScopeLock Lock(&GlobalContextPoolLock);
        for (auto* Context : GlobalIdle)
            if (GlobalContextPool.Num() < AS_MAX_POOLED_CONTEXTS) GlobalContextPool.Add(Context); else Overflow.Add(Context);
    }
    for (auto* Context : Overflow) Context->Release();
}

bool FAngelscriptManager::RemoveModuleCacheModules(const TArray<TSharedRef<FAngelscriptModuleDesc>>& Modules, FString& Error)
{
    bool bBusy = false;
    return RemoveModuleCacheModules(Modules, Error, bBusy);
}
bool FAngelscriptManager::RemoveModuleCacheModules(const TArray<TSharedRef<FAngelscriptModuleDesc>>& Modules, FString& Error, bool& bBusy)
{
    bBusy = false;
    check(IsInGameThread() && IsAngelscriptExecutionWriterHeldByCurrentThread());
    if (bIsCompilingModules || IsGarbageCollecting() || IsAngelscriptExecutionShutdownStarted())
    { bBusy = true; Error = TEXT("Cache retirement is not at an idle writer boundary"); return false; }
    FAngelscriptRuntimeGcCompilationScope Compilation(false);
    if (!Compilation.IsAdmitted()) { bBusy = true; Error = TEXT("Cache retirement is waiting for GC lifecycle work"); return false; }
    for (const auto& Module : Modules)
        if (GetModuleByModuleName(Module->ModuleName) != Module)
        { Error = TEXT("Cache module generation is no longer active"); return false; }
    TGuardValue<bool> Compiling(bIsCompilingModules, true);
    bool bReflected = false;
    for (const auto& Module : Modules)
        bReflected |= !Module->Classes.IsEmpty() || !Module->Enums.IsEmpty() || !Module->Delegates.IsEmpty();
    if (!bReflected)
    {
        // VM-only collections have no UE replacement transaction to notify.
        // Keep all peers intact until every global exit has completed.
        for (const auto& Module : Modules) Module->ScriptModule->CallExit();
        for (const auto& Module : Modules)
        {
            ActiveModules.Remove(Module->ModuleName);
            AngelscriptCoreExtensionPoints::Private::ForgetSourceGeneration(Module->CoreGenerationId);
            ModulesByScriptModule.Remove(Module->ScriptModule);
            Engine->DiscardModule(Module->ScriptModule->GetName());
            Module->ScriptModule = nullptr;
        }
        Engine->DeleteDiscardedModules();
        return true;
    }
    TArray<TSharedRef<FAngelscriptModuleDesc>> EmptyModules;
    bool bPublishedRemoval = false;
    ON_SCOPE_EXIT
    {
        for (const auto& Empty : EmptyModules)
        {
            if (bPublishedRemoval) ActiveModules.Remove(Empty->ModuleName);
            if (Empty->ScriptModule)
            {
                Engine->DiscardModule(Empty->ScriptModule->GetName());
                Empty->ScriptModule = nullptr;
            }
        }
        Engine->DeleteDiscardedModules();
    };
    FAngelscriptClassGenerator Generator;
    for (const auto& Module : Modules)
    {
        auto Empty = MakeShared<FAngelscriptModuleDesc>();
        Empty->ModuleName = Module->ModuleName;
        const FString Name = FString::Printf(TEXT("%s_CACHE_REMOVE_%d"), *Module->ModuleName, TempNameIndex++);
        Empty->ScriptModule = static_cast<asCModule*>(Engine->GetModule(TCHAR_TO_UTF8(*Name), asGM_ALWAYS_CREATE));
        EmptyModules.Add(Empty);
        Generator.AddModule(Empty);
    }
    if (Generator.Setup() == FAngelscriptClassGenerator::Error)
    { Error = TEXT("Cache retirement class preflight rejected"); return false; }
    AngelscriptReloadSafety::FPreparedPayloadReloadScope Prepared;
    if (!Generator.ValidatePayloadReloads(Error)) return false;
    if (Prepared.Lease && !Prepared.Lease->ValidateBeforeSwap(Error)) return false;
    TArray<TSharedRef<FAngelscriptModuleDesc>> Discarded;
    {
        AngelscriptReloadSafety::FCommittedReloadScope Committed;
        SwapInModules(EmptyModules, Discarded);
        bPublishedRemoval = true;
        Generator.PerformFullReload();
    }
    for (const auto& Old : Discarded)
        if (Old->ScriptModule && !AngelscriptRetiredModules::DeferDiscard(Old))
        {
            Engine->DiscardModule(Old->ScriptModule->GetName());
            Old->ScriptModule = nullptr;
        }
    return true;
}
                                                                                                     

void FAngelscriptManager::SwapInModules(const TArray<TSharedRef<struct FAngelscriptModuleDesc>>& Modules, TArray<TSharedRef<FAngelscriptModuleDesc>>& DiscardedModules)
{
	FAngelscriptScopeTimer PostTimer(TEXT("new module swap-in"));

	for (auto Module : Modules)
	{
                                                                                                        
        Module->CoreGenerationId = AngelscriptCoreExtensionPoints::Private::GetModuleGeneration(Module->ScriptModule);
        if (ActiveExplicitReload)
        {
            ActiveExplicitReload->bVmCommitted = true;
            ActiveExplicitReload->CommittedModules.Add({Module->ModuleName, Module->CoreGenerationId});
        }
                                                                                                      
		// Mark old modules as outdated
		auto* OldModule = ActiveModules.Find(Module->ModuleName);
                                                                                                          
        const uint64 ReplacedSourceGeneration = OldModule ? (*OldModule)->CoreGenerationId : 0;
                                                                                                        
		if (OldModule != nullptr)
		{
			DiscardedModules.Add(*OldModule);

			// Need to rename the angelscript module to something so
			// we don't look it up later.
			FString TrashName = FString::Printf(TEXT("%s_OLD_%d"), *Module->ModuleName, TempNameIndex);
			TempNameIndex += 1;

			if ((*OldModule)->ScriptModule)
			{
				SetOutdated((*OldModule)->ScriptModule);
				(*OldModule)->ScriptModule->SetName(TCHAR_TO_ANSI(*TrashName));
			}
		}

		if (Module->ScriptModule != nullptr)
		{
			// Rename the new module to the right name
			Module->ScriptModule->SetName(TCHAR_TO_ANSI(*Module->ModuleName));
		}

		ActiveModules.Add(Module->ModuleName, Module);
                                                                                                          
        AngelscriptCoreExtensionPoints::Private::ForgetSourceGeneration(ReplacedSourceGeneration);
                                                                                                        
	}

	// Update dependencies for discarded modules
	for (auto OldModule : DiscardedModules)
	{
		if (OldModule->ScriptModule)
			ModulesByScriptModule.Remove(OldModule->ScriptModule);
	}

#if AS_CAN_HOTRELOAD
	// Rebuild the full list of all active types
	ActiveClassesByName.Reset();
	ActiveLiteralAssetsByName.Reset();
	ActiveDelegatesByName.Reset();
	ActiveEnumsByName.Reset();

	for (auto ModuleElem : ActiveModules)
	{
		auto Module = ModuleElem.Value;
		for (auto Class : Module->Classes)
		{
                                                                                                                     
			if (Class->ScriptType == nullptr && Class->Class == nullptr && Class->Struct == nullptr)
				continue;
                                                                                                                   
                                                                                            
			ActiveClassesByName.Add(Class->GetTypeIdentity(),
                                                                                          
				TPair<TSharedPtr<FAngelscriptModuleDesc>,TSharedPtr<FAngelscriptClassDesc>>{
					Module, Class
			});
		}

		for (auto Delegate : Module->Delegates)
		{
                                                                                            
			ActiveDelegatesByName.Add(Delegate->GetTypeIdentity(),
                                                                                          
				TPair<TSharedPtr<FAngelscriptModuleDesc>,TSharedPtr<FAngelscriptDelegateDesc>>{
					Module, Delegate
			});
		}

		for (auto Enum : Module->Enums)
		{
                                                                                            
			ActiveEnumsByName.Add(Enum->GetTypeIdentity(),
                                                                                          
				TPair<TSharedPtr<FAngelscriptModuleDesc>,TSharedPtr<FAngelscriptEnumDesc>>{
					Module, Enum
			});
		}

		for (auto& AssetName : Module->DeclaredLiteralAssets)
		{
			ActiveLiteralAssetsByName.Add(AssetName, Module);
		}
	}

#endif
}

#if !UE_BUILD_SHIPPING
void FAngelscriptManager::GetOnScreenMessages(TMultiMap<FCoreDelegates::EOnScreenMessageSeverity, FText>& OutMessages)
{
#if AS_CAN_HOTRELOAD
	// This shouldn't be translated so... :) FromString it is.
	const static FText CompileErrorText = FText::FromString(TEXT("ANGELSCRIPT HOT-RELOAD FAILED -- KEEPING OLD CODE"));

	// If the previous hot-reload failed, display a useful message bejbi
	if (PreviouslyFailedReloadFiles.Num())
		OutMessages.Add(FCoreDelegates::EOnScreenMessageSeverity::Error, CompileErrorText);
#endif
}
#endif

TSharedPtr<struct FAngelscriptModuleDesc> FAngelscriptManager::GetModule(asIScriptModule* Module)
{
	TSharedPtr<struct FAngelscriptModuleDesc>* FoundModule = ModulesByScriptModule.Find(Module);
	if (FoundModule == nullptr)
		return nullptr;
	return *FoundModule;
}

TSharedPtr<FAngelscriptModuleDesc> FAngelscriptManager::GetModuleByModuleName(const FString& ModuleName)
{
	auto ModulePtr = GetModule(ModuleName);
	if (ModulePtr.IsValid())
	{
		return ModulePtr;
	}

	return TSharedPtr<struct FAngelscriptModuleDesc>();
}

TSharedPtr<struct FAngelscriptModuleDesc> FAngelscriptManager::GetModuleByFilenameOrModuleName(const FString& Filename, const FString& ModuleName)
{
	auto Module = GetModuleByFilename(Filename);
	if (Module.IsValid())
	{
		return Module;
	}

	return GetModuleByModuleName(ModuleName);
}

TSharedPtr<struct FAngelscriptModuleDesc> FAngelscriptManager::GetModuleByFilename(const FString& Filename)
{
	for (auto RootDir : AllRootPaths)
	{
		RootDir += TEXT("/"); // Needed for MakePathRelativeTo to work

		FString ModuleName = Filename;
		MakePathRelativeTo_IgnoreCase(ModuleName, *RootDir);
		ModuleName = ModuleName.Replace(TEXT(".as"), TEXT("")).Replace(TEXT("/"), TEXT("."));

		auto ModulePtr = GetModule(ModuleName);
		if (ModulePtr.IsValid())
		{
			return ModulePtr;
		}
	}

	return TSharedPtr<struct FAngelscriptModuleDesc>();
}



                                                                                                    
void FAngelscriptManager::DrainDeferredSourceCompilations()
{
	if (DeferredSourceCompilations.IsEmpty() || bDrainingDeferredSourceCompilations
		|| bIsCompilingModules || IsAngelscriptExecutionShutdownStarted()) return;
	FAngelscriptExecutionWriteScope Boundary(FAngelscriptExecutionWriteScope::EAcquire::Try);
	if (!Boundary.IsAcquired()) return;
	TGuardValue<bool> Draining(bDrainingDeferredSourceCompilations, true);
	auto Requests = MoveTemp(DeferredSourceCompilations);
	DeferredSourceCompilations.Reset();
	for (const auto& Request : Requests)
	{
		TArray<TSharedRef<FAngelscriptModuleDesc>> Compiled;
		const ECompileResult Result = CompileModules(Request.CompileType, Request.Modules, Compiled);
		if (Result != ECompileResult::FullyHandled && Result != ECompileResult::PartiallyHandled)
			UE_LOG(Angelscript, Warning, TEXT("Deferred source reload failed; inspect compilation diagnostics."));
	}
}

                                                                                                  

                                                                                                                     
ECompileResult FAngelscriptManager::CompileModules(ECompileType CompileType,
	const TArray<TSharedRef<FAngelscriptModuleDesc>>& InModules,
	TArray<TSharedRef<FAngelscriptModuleDesc>>& OutCompiledModules)
{
                                                                                                                   
                                                                                                                    
	check(IsInGameThread());
                                                                                                                  
                                                                                                       
    for (const auto& Candidate : InModules)
    {
        auto Existing = GetModuleByModuleName(Candidate->ModuleName);
        if (Existing.IsValid() && AngelscriptCoreExtensionPoints::Private::IsModuleCacheOwned(Existing->ScriptModule))
        {
            ScriptCompileError(Candidate, 1, TEXT("Cache-owned module must be removed through its collection owner before replacement"));
            return ECompileResult::Error;
        }
    }
                                                                                                     
                                                                                                          
    if (AngelscriptCoreExtensionPoints::Private::IsNativeCompileActionActive()
        && ((CompileType != ECompileType::FullReload && CompileType != ECompileType::SoftReloadOnly)
            || !AngelscriptCoreExtensionPoints::Private::ValidateTransientManagerModules(
                InModules, CompileType == ECompileType::SoftReloadOnly)))
        return ECompileResult::Error;
                                                                                                        
                                                                                                        
	TUniquePtr<FAngelscriptExecutionWriteScope> Admission;
	if (CompileType != ECompileType::Initial)
	{
		// Compilation callbacks cannot start a second transaction.
		if (bIsCompilingModules || IsAngelscriptExecutionShutdownStarted())
			return ECompileResult::Error;
		Admission = MakeUnique<FAngelscriptExecutionWriteScope>(FAngelscriptExecutionWriteScope::EAcquire::Try);
		if (!Admission->IsAcquired()
			|| (!bDrainingDeferredSourceCompilations && !DeferredSourceCompilations.IsEmpty()))
		{
			// Cache data is borrowed from the synchronous caller and cannot outlive it.
			for (const auto& Module : InModules)
				if (Module->PrecompiledData || Module->ScriptModule)
					return ECompileResult::Error;
                                                                                                      
                                                                                                       
            for (const auto& Module : InModules)
                if (Module->ModuleCacheContext) return ECompileResult::Error;
                                                                                                     
                                                                                                        
            if (ActiveExplicitReload) return ECompileResult::Error;
                                                                                                      
                                                                                                                     
			DeferredSourceCompilations.Add({CompileType, InModules});
			OutCompiledModules.Reset();
			return ECompileResult::Deferred;
		}
	}

                                                                                                                   

                                                                                                            
    if (CompileType != ECompileType::Initial && IsInGameThread()
        && AngelscriptReloadSafety::ShouldDeferForPackageLoading())
    {
        {
            for (const auto& Module : InModules)
                for (const auto& Section : Module->Code)
                    PreviouslyFailedReloadFiles.Add(FFilenamePair{Section.AbsoluteFilename, Section.RelativeFilename});
            QueueAngelscriptRuntimeGcCompilationRetry();
        }
        return ECompileResult::Error;
    }

	FAngelscriptRuntimeGcCompilationScope GcCompilationScope(CompileType == ECompileType::Initial);
	if (!GcCompilationScope.IsAdmitted())
	{
		// Refuse before PreCompile and engine mutations; retain ordinary failed-file retry input.
		if (CompileType != ECompileType::Initial && IsInGameThread())
		{
			for (const auto& Module : InModules)
				for (const auto& Section : Module->Code)
					PreviouslyFailedReloadFiles.Add(FFilenamePair{Section.AbsoluteFilename, Section.RelativeFilename});
			QueueAngelscriptRuntimeGcCompilationRetry();
		}
		UE_LOG(Angelscript, Warning,
            TEXT("Script compilation deferred while terminal GC plans or another compilation are active. ")
            TEXT("Keeping all old script code."));
		return ECompileResult::Error;
	}
                                                                                                          

                                                                                                    
	bool bNativeReloadFailed = false;
                                                                                                  
	// We allocate from the memstack in the script compiler, so use a MemMark to deallocate everything at the end
	FMemMark MemoryMark(FMemStack::Get());
	TGuardValue<bool> ScopeIsCompilingModules(bIsCompilingModules, true);

	FAngelscriptCompilationDelegate& PreCompileDelegate = FAngelscriptCodeModule::GetPreCompile();
	if (PreCompileDelegate.IsBound())
		PreCompileDelegate.Broadcast();

	// Create progress indicator
	FScopedSlowTask SlowTask(3.f, FText::FromString(TEXT("Script Module Compilation")));
	if (CompileType == ECompileType::FullReload && bIsInitialCompileFinished)
		SlowTask.MakeDialogDelayed(0.5f);

	bool bWasFullyHandled = true;
	bool bHadCompileErrors = false;

	TMap<FString, TSharedRef<struct FAngelscriptModuleDesc>> CompilingModulesByName;
	TMap<FString, TSharedRef<struct FAngelscriptClassDesc>> CompilingClassesByName;
                                                                                                   
    AngelscriptCoreExtensionPoints::Private::FBlueprintCarrierCompilationScope BlueprintCarrierCompilation(
        CompilingClassesByName, CompilingModulesByName);
                                                                                                 

	TArray<TSharedRef<FAngelscriptModuleDesc>> CompiledModules;
	TSet<TSharedRef<FAngelscriptModuleDesc>> ModulesToUpdateReferences;
	asModuleReferenceUpdateMap ScriptUpdateMap;

	const bool bUseRecompileAvoidance = bIsInitialCompileFinished;

	auto* ScriptEngine = (asCScriptEngine*)Engine;

                                                                                                          
    // Authority covers only core VM compilation, never class-generation notifications.
    auto TransientManagerCall = AngelscriptCoreExtensionPoints::Private::EnterTransientManagerCompileCall(ScriptEngine);
                                                                                                        
	ScriptEngine->deferValidationOfTemplateTypes = true;
	ScriptEngine->deferCalculatingTemplateSize = true;
	ScriptEngine->RequestBuild();
	ScriptEngine->PrepareEngine();

	// Always compile every module in the list
	{
		FAngelscriptScopeTimer Timer(TEXT("script compilation total"));
		int32 ProgressUpdateCounter = 0;
		int32 ProgressUpdatesDone = 0;

		TArray<TSharedRef<FAngelscriptModuleDesc>> CompilationQueue;
		bool bRecompiledAnyDependencies = false;

		// Queue up all changed modules for compilation
		CompilationQueue.Append(InModules);

		// Reset diagnostics for each module
		for (auto& Elem : Diagnostics)
			Elem.Value.bIsCompiling = false;

		// Recursively resolve all dependencies
		{
			FAngelscriptScopeTimer StageTimer(TEXT("script compilation stage1 and stage2"));
			while (CompilationQueue.Num() != 0)
			{
				TArray<TSharedRef<FAngelscriptModuleDesc>> CurrentCompileList = MoveTemp(CompilationQueue);
                                                                                              
    TOptional<TGuardValue<decltype(DebugDiagnosticCandidates)>> DebugDiagnosticBorrow;
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        DebugDiagnosticBorrow.Emplace(DebugDiagnosticCandidates, &CurrentCompileList);
                                                                                            

				CompilationQueue.Reset();

				// Initial setup for compilation
				for (int i = 0, Count = CurrentCompileList.Num(); i < Count; ++i)
				{
					auto Module = CurrentCompileList[i];

					// Setup diagnostic capture
					for (auto Section : Module->Code)
					{
						auto& Diag = Diagnostics.FindOrAdd(Section.AbsoluteFilename);
						Diag.Diagnostics.Reset();
						Diag.Filename = Section.AbsoluteFilename;
						Diag.bIsCompiling = true;
					}

					// Add it to a lookup table so imports can do fast lookups later
					ensureMsgf(!CompilingModulesByName.Contains(Module->ModuleName), TEXT("Duplicate module %s"), *Module->ModuleName);
					CompilingModulesByName.Add(Module->ModuleName, Module);
					CompiledModules.Add(Module);

					// Remove the old module so the script engine can no longer see it
					if (CompileType != ECompileType::Initial)
					{
						auto* OldModule = ActiveModules.Find(Module->ModuleName);
						if (OldModule != nullptr)
						{
							auto* OldScriptModule = (asCModule*)(*OldModule)->ScriptModule;
							if (OldScriptModule != nullptr)
								OldScriptModule->RemoveTypesAndGlobalsFromEngineAvailability();
						}
					}

                                                                                            
                    AngelscriptCoreExtensionPoints::Private::PrepareTypeScope(*Module);
                                                                                          
					// Mark which classes we're compiling
					for (auto Class : Module->Classes)
                                                                                            
						CompilingClassesByName.Add(Class->GetTypeIdentity(), Class);
                                                                                          
				}


				// Stage 1
				for (int i = 0, Count = CurrentCompileList.Num(); i < Count; ++i)
				{
					auto Module = CurrentCompileList[i];

					// Update progress indicator
					if (--ProgressUpdateCounter <= 0 && ProgressUpdatesDone < 10)
					{
						SlowTask.EnterProgressFrame(0.025f);
						ProgressUpdateCounter = FMath::Max(CurrentCompileList.Num() / 10, 10);
						ProgressUpdatesDone += 1;
					}

					CompileModule_Types_Stage1(CompileType, Module);
				}

				// In parallel, parse the script code
				int ModulesPerTask = 100;
				int TaskCount = 1 + CurrentCompileList.Num() / ModulesPerTask;
				ParallelFor(TaskCount, [&](int TaskIndex)
				{
					int StartIndex = (TaskIndex * ModulesPerTask);
					int EndIndex = FMath::Min(StartIndex + ModulesPerTask, CurrentCompileList.Num());
					for (int i = StartIndex; i < EndIndex; ++i)
					{
						auto Module = CurrentCompileList[i];
						asCModule* ScriptModule = Module->ScriptModule;
						if (ScriptModule == nullptr)
							continue;
						if (Module->bLoadedPrecompiledCode)
							continue;
						if (Module->bCompileError)
							continue;

						// Add types from the module into the engine
                                                                                              
                        TOptional<TGuardValue<decltype(DebugDiagnosticCandidate)>> DebugParallelDiagnosticBorrow;
                        if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
                            DebugParallelDiagnosticBorrow.Emplace(DebugDiagnosticCandidate, &Module.Get());
                                                                                            
						auto Result = ScriptModule->builder->BuildParallelParseScripts();
						if (Result != asSUCCESS)
						{
							Module->bCompileError = true;
							bHadCompileErrors = true;
						}
					}
				});

				// Now that everything is parsed, generate the actual types
				for (auto Module : CurrentCompileList)
				{
					asCModule* ScriptModule = Module->ScriptModule;
					if (ScriptModule == nullptr)
						continue;
					if (Module->bLoadedPrecompiledCode)
						continue;
					if (Module->bCompileError)
						continue;

					// Add types from the module into the engine
					auto Result = ScriptModule->builder->BuildGenerateTypes();
					if (Result != asSUCCESS)
					{
						Module->bCompileError = true;
						bHadCompileErrors = true;
					}
				}

				// If parsing failed on one of our modules during a hotreload,
				// we want to ignore any non-parsing-related errors afterward.
				// This is so we don't spam errors in dependencies.
				if (bHadCompileErrors && CompileType != ECompileType::Initial)
					bIgnoreCompileErrorDiagnostics = true;

                                                                                                       
                if (FPreparedModuleCacheSet::IsApplying())
                {
                    FString CacheError;
                    if (!FPreparedModuleCacheSet::LinkTypes(CacheError))
                    {
                        bHadCompileErrors = true;
                        for (const auto& Module : CurrentCompileList)
                        {
                            Module->bCompileError = true;
                            ScriptCompileError(Module, 1, CacheError);
                        }
                    }
                }
                                                                                                     

				// Stage 2
				for (int i = 0, Count = CurrentCompileList.Num(); i < Count; ++i)
				{
					auto Module = CurrentCompileList[i];

					// Update progress indicator
					if (--ProgressUpdateCounter <= 0 && ProgressUpdatesDone < 10)
					{
						SlowTask.EnterProgressFrame(0.025f);
						ProgressUpdateCounter = FMath::Max(CurrentCompileList.Num() / 10, 10);
						ProgressUpdatesDone += 1;
					}

					// Perform stage 2 of compilation
					CompileModule_Functions_Stage2(CompileType, Module);

					// Cancel out on a compile error if we're
					// doing a hot-reload compile.
					if (Module->bCompileError)
						bHadCompileErrors = true;
				}

                                                                                                          
                {
                    AngelscriptCoreExtensionPoints::Private::FNativeCompileCallbackScope NoNativePermit(ScriptEngine);
                                                                                                        
				FAngelscriptCodeModule::GetCompilePostLayoutTypes().Broadcast(CurrentCompileList);
                                                                                                          
                }
                                                                                                        

				if (bUseRecompileAvoidance)
				{
					// Collect which types are updated to which for each module we compiled
					for (int i = 0, Count = CurrentCompileList.Num(); i < Count; ++i)
					{
						auto Module = CurrentCompileList[i];
						
						asCModule* ScriptModule = Module->ScriptModule;
						if (ScriptModule == nullptr)
							continue;

						// Link up the old and new script modules
						auto OldModule = ActiveModules.Find(Module->ModuleName);
						if (OldModule != nullptr)
						{
							auto* OldScriptModule = (*OldModule)->ScriptModule;
							check(OldScriptModule != nullptr);

							ScriptModule->CollectUpdatedTypeReferences(
								OldScriptModule,
								OUT ScriptUpdateMap);

							ScriptModule->ReloadOldModule = OldScriptModule;
							OldScriptModule->ReloadNewModule = ScriptModule;
						}
					}

					// Each module we just compiled should check whether there were structural changes
					for (int i = 0, Count = CurrentCompileList.Num(); i < Count; ++i)
					{
						auto Module = CurrentCompileList[i];
						
						asCModule* ScriptModule = Module->ScriptModule;
						if (ScriptModule == nullptr)
							continue;

						bool bHasStructuralChanges = false;

						// Link up the old and new script modules
						if (ScriptModule->ReloadOldModule != nullptr)
						{
							ScriptModule->DiffForReferenceUpdate(
								ScriptModule->ReloadOldModule,
								OUT ScriptUpdateMap,
								OUT bHasStructuralChanges);
						}
						else
						{
							bHasStructuralChanges = true;
						}

						if (bHasStructuralChanges)
							ScriptModule->ReloadState = asCModule::EReloadState::RecompiledWithStructuralChanges;
						else
							ScriptModule->ReloadState = asCModule::EReloadState::RecompiledOnlyCodeChanges;

						// Link up the old and new script modules
						if (ScriptModule->ReloadOldModule != nullptr)
							ScriptModule->ReloadOldModule->ReloadState = ScriptModule->ReloadState;
					}

					// Go through all existing modules that we aren't already recompiling, and mark them
					// appropriately based on what the dependencies are doing.
					bool bMarkedNewStructuralChanges = true;
					while (bMarkedNewStructuralChanges)
					{
						bMarkedNewStructuralChanges = false;

						for (auto ModuleElem : ActiveModules)
						{
							auto OldModule = ModuleElem.Value;
							asCModule* OldScriptModule = OldModule->ScriptModule;
							if (OldScriptModule == nullptr)
								continue;
							if (OldScriptModule->ReloadState == asCModule::EReloadState::RecompiledWithStructuralChanges)
								continue;
							if (OldScriptModule->ReloadState == asCModule::EReloadState::QueuedForCompilation)
								continue;

							// Code changes only compiles can get upgraded to structural compiles if any of our structural dependencies changed
							if (OldScriptModule->ReloadState == asCModule::EReloadState::RecompiledOnlyCodeChanges)
							{
								for (const auto& DependencyElem : OldScriptModule->moduleDependencies)
								{
									if (DependencyElem.Value.bIsStructuralDependency)
									{
										if (DependencyElem.Key->ReloadState == asCModule::EReloadState::RecompiledWithStructuralChanges)
										{
											// One of our structural dependencies ended up with a structural change, so we
											// definitely need to have a structural change on our end as well!
											OldScriptModule->ReloadState = asCModule::EReloadState::RecompiledWithStructuralChanges;
											OldScriptModule->ReloadNewModule->ReloadState = asCModule::EReloadState::RecompiledWithStructuralChanges;

											// We need to re-check all moduls after upgrading something to a structural change
											bMarkedNewStructuralChanges = true;

											break;
										}
									}
								}

								continue;
							}

							// If we haven't decided to compile it yet, we might choose to do so now
							check(OldScriptModule->ReloadState == asCModule::EReloadState::None 
								|| OldScriptModule->ReloadState == asCModule::EReloadState::UpdateReferences);

							bool bWantUpdateReferences = false;
							bool bTriggeredCompile = false;

							for (const auto& DependencyElem : OldScriptModule->moduleDependencies)
							{
								if (DependencyElem.Key->ReloadState == asCModule::EReloadState::RecompiledOnlyCodeChanges)
								{
									// If this is a hard value dependency we need to recompile anyway, even if it was only a code change
									if (DependencyElem.Value.bIsHardValueDependency || DependencyElem.Value.bIsStructuralDependency)
									{
										bTriggeredCompile = true;
										break;
									}
									else
									{
										// Otherwise we only update references and don't recompile
										bWantUpdateReferences = true;
									}
								}
								else if (DependencyElem.Key->ReloadState == asCModule::EReloadState::RecompiledWithStructuralChanges)
								{
									bTriggeredCompile = true;
									break;
								}
							}

							if (bTriggeredCompile)
							{
								// We no longer want to update references in the old module
								ModulesToUpdateReferences.Remove(OldModule);

								// Create a copy of the old module's preprocessor data so we can re-compile it
								TSharedRef<FAngelscriptModuleDesc> NewModule = MakeShared<FAngelscriptModuleDesc>(*OldModule);
								NewModule->ScriptModule = nullptr;
								NewModule->PrecompiledData = nullptr;
								NewModule->bCompileError = false;
								NewModule->bLoadedPrecompiledCode = false;
								NewModule->UnitTestFunctions.Empty();
								NewModule->IntegrationTestFunctions.Empty();

								NewModule->Classes.Reset();
								for (int ClassIndex = 0, ClassCount = OldModule->Classes.Num(); ClassIndex < ClassCount; ++ClassIndex)
								{
									TSharedRef<FAngelscriptClassDesc> OldClass = OldModule->Classes[ClassIndex];
									TSharedRef<FAngelscriptClassDesc> NewClass = MakeShared<FAngelscriptClassDesc>(*OldClass);
									NewClass->ScriptType = nullptr;
									NewClass->Class = nullptr;
									NewClass->Struct = nullptr;

									// This can have changed! Make sure we look this up again using the descriptors we are currently recompiling!
									// We need to check the whole inheritance tree, not just one step, in case we haven't propagated stuff yet!
									TSharedPtr<FAngelscriptClassDesc> Supermost = NewClass;
									while (!Supermost->bSuperIsCodeClass)
									{
										TSharedPtr<FAngelscriptClassDesc> CheckSuper;
										auto* CompilingSuper = CompilingClassesByName.Find(Supermost->SuperClass);
										if (CompilingSuper != nullptr)
											CheckSuper = *CompilingSuper;

										if (!CheckSuper.IsValid())
											CheckSuper = FAngelscriptManager::Get().GetClass(Supermost->SuperClass);
										if (!CheckSuper.IsValid())
											break;

										Supermost = CheckSuper;
									}
									NewClass->CodeSuperClass = Supermost->CodeSuperClass;

									NewClass->Properties.Reset();
									for (int PropertyIndex = 0, PropertyCount = OldClass->Properties.Num(); PropertyIndex < PropertyCount; ++PropertyIndex)
									{
										TSharedRef<FAngelscriptPropertyDesc> OldProperty = OldClass->Properties[PropertyIndex];
										TSharedRef<FAngelscriptPropertyDesc> NewProperty = MakeShared<FAngelscriptPropertyDesc>(*OldProperty);
										NewProperty->ScriptPropertyIndex = -1;
										NewProperty->ScriptPropertyOffset = 0;
										NewProperty->bIsPrivate = false;
										NewProperty->bIsProtected = false;
										NewProperty->PropertyType = FAngelscriptTypeUsage();

										NewClass->Properties.Add(NewProperty);
									}

									NewClass->Methods.Reset();
									for (int MethodIndex = 0, MethodCount = OldClass->Methods.Num(); MethodIndex < MethodCount; ++MethodIndex)
									{
										TSharedRef<FAngelscriptFunctionDesc> OldMethod = OldClass->Methods[MethodIndex];
										TSharedRef<FAngelscriptFunctionDesc> NewMethod = MakeShared<FAngelscriptFunctionDesc>(*OldMethod);
										NewMethod->ScriptFunction = nullptr;
										NewMethod->bIsNoOp = false;
										NewMethod->bIsConstMethod = false;
										if (!NewMethod->OriginalFunctionName.IsEmpty())
										{
											NewMethod->FunctionName = MoveTemp(NewMethod->OriginalFunctionName);
											NewMethod->OriginalFunctionName.Reset();
										}
										NewMethod->bIsPrivate = false;
										NewMethod->bIsProtected = false;
										NewMethod->Arguments.Reset();
										NewMethod->ReturnType = FAngelscriptTypeUsage();

										NewClass->Methods.Add(NewMethod);
									}

									NewModule->Classes.Add(NewClass);
								}

								NewModule->Enums.Reset();
								for (int EnumIndex = 0, EnumCount = OldModule->Enums.Num(); EnumIndex < EnumCount; ++EnumIndex)
								{
									TSharedRef<FAngelscriptEnumDesc> OldEnum = OldModule->Enums[EnumIndex];
									TSharedRef<FAngelscriptEnumDesc> NewEnum = MakeShared<FAngelscriptEnumDesc>(*OldEnum);
									NewEnum->Enum = nullptr;
									NewEnum->ScriptType = nullptr;
									NewEnum->ValueNames.Reset();
									NewEnum->EnumValues.Reset();

									NewModule->Enums.Add(NewEnum);
								}

								NewModule->Delegates.Reset();
								for (int DelegateIndex = 0, DelegateCount = OldModule->Delegates.Num(); DelegateIndex < DelegateCount; ++DelegateIndex)
								{
									TSharedRef<FAngelscriptDelegateDesc> OldDelegate = OldModule->Delegates[DelegateIndex];
									TSharedRef<FAngelscriptDelegateDesc> NewDelegate = MakeShared<FAngelscriptDelegateDesc>(*OldDelegate);
									NewDelegate->ScriptType = nullptr;
									NewDelegate->Signature = nullptr;
									NewDelegate->Function = nullptr;

									NewModule->Delegates.Add(NewDelegate);
								}

								bRecompiledAnyDependencies = true;
								CompilationQueue.Add(NewModule);

								OldScriptModule->ReloadState = asCModule::EReloadState::QueuedForCompilation;
							}
							else if (bWantUpdateReferences)
							{
								// Add the module to have its references updated. We don't need to recompile at this point.
								ModulesToUpdateReferences.Add(OldModule);
								OldScriptModule->ReloadState = asCModule::EReloadState::UpdateReferences;
							}
						}
					}
				}
			}
		}

		// If any dependencies were compiled _later_ than the original batch, we need to do type reference replacement
		// The modules that were compiled first could be referencing the *old* versions of the types declared in
		// the modules that were compiled later, so we just do a big pass on all the type data.
		if (bRecompiledAnyDependencies || ModulesToUpdateReferences.Num() != 0)
		{
			FAngelscriptScopeTimer StageTimer(TEXT("script reload reference replacement"));

			// For each class that was recompiled, we need to check which template instances it had,
			// and then add all the functions and properties to the replacement list
			struct FTemplateReplacementHelper
			{
				static asCTypeInfo* CreateReplacementTemplateType(asCScriptEngine* Engine, asModuleReferenceUpdateMap& ScriptUpdateMap, asCObjectType* OldInstance)
				{
					asCTypeInfo* ReplacedInstance = ScriptUpdateMap.Types.FindRef(OldInstance);
					if (ReplacedInstance != nullptr)
					{
						check(ReplacedInstance->module != nullptr && ReplacedInstance->module->ReloadNewModule == nullptr);
						return ReplacedInstance;
					}

					asCArray<asCDataType> subTypes = OldInstance->templateSubTypes;

					bool bRequiresReplacement = false;
					for (int i = 0, Count = subTypes.GetLength(); i < Count; ++i)
					{
						if (auto* TypeInfo = (asCTypeInfo*)subTypes[i].GetTypeInfo())
						{
							if (auto* Replacement = ScriptUpdateMap.Types.FindRef(TypeInfo))
							{
								subTypes[i].SetTypeInfo(Replacement);
								bRequiresReplacement = true;

								check(Replacement->module != nullptr && Replacement->module->ReloadNewModule == nullptr);
							}
							else if (TypeInfo->flags & asOBJ_TEMPLATE)
							{
								// Need to recursively create subtypes that are also templates, because we
								// might not actually have gotten to this type yet.
								asCTypeInfo* NewSubTemplateInstance = CreateReplacementTemplateType(
									Engine, ScriptUpdateMap, (asCObjectType*)TypeInfo
								);

								if (NewSubTemplateInstance != nullptr)
								{
									bRequiresReplacement = true;
									subTypes[i].SetTypeInfo(NewSubTemplateInstance);

									check(NewSubTemplateInstance->module != nullptr && NewSubTemplateInstance->module->ReloadNewModule == nullptr);
								}
							}
							else
							{
								if (TypeInfo->module != nullptr && TypeInfo->module->ReloadNewModule != nullptr)
								{
									// This is an old type that no longer exists in the new module (compile errors?)
									// We should avoid replacement on this type entirely.
									return nullptr;
								}
							}
						}
					}

					if (!bRequiresReplacement)
						return nullptr;

					asCObjectType* NewInstance = Engine->GetTemplateInstanceType(OldInstance->templateBaseType, subTypes, nullptr);

					// Add the template type and all its functions and properties to the replacement map
					ScriptUpdateMap.Types.Add(OldInstance, NewInstance);

					// Keep the old instance alive, because we might want to replace it back if there's a compile error later
					OldInstance->AddRefInternal();
					ScriptUpdateMap.TemplateInstances.Add(OldInstance, NewInstance);

					check(OldInstance->properties.GetLength() == NewInstance->properties.GetLength());
					for (int i = 0, Count = OldInstance->properties.GetLength(); i < Count; ++i)
						ScriptUpdateMap.ObjectProperties.Add(OldInstance->properties[i], NewInstance->properties[i]);

					check(OldInstance->methods.GetLength() == NewInstance->methods.GetLength());
					for (int i = 0, Count = OldInstance->methods.GetLength(); i < Count; ++i)
					{
						asCScriptFunction* OldFunction = Engine->scriptFunctions[OldInstance->methods[i]];
						if (!OldFunction->traits.GetTrait(asTRAIT_GENERIC_TEMPLATE_FUNCTION))
						{
							asCScriptFunction* NewFunction = Engine->GenerateTemplateFunction(NewInstance, Engine->scriptFunctions[NewInstance->methods[i]]);
							ScriptUpdateMap.Functions.Add(OldFunction, NewFunction);
						}
					}

					check(OldInstance->beh.constructors.GetLength() == NewInstance->beh.constructors.GetLength());
					for (int i = 0, Count = OldInstance->beh.constructors.GetLength(); i < Count; ++i)
					{
						asCScriptFunction* OldFunction = Engine->scriptFunctions[OldInstance->beh.constructors[i]];
						if (!OldFunction->traits.GetTrait(asTRAIT_GENERIC_TEMPLATE_FUNCTION))
						{
							asCScriptFunction* NewFunction = Engine->GenerateTemplateFunction(NewInstance, Engine->scriptFunctions[NewInstance->beh.constructors[i]]);
							ScriptUpdateMap.Functions.Add(OldFunction, NewFunction);
						}
					}

					if (OldInstance->beh.destruct != 0)
					{
						asCScriptFunction* OldDestructor = Engine->scriptFunctions[OldInstance->beh.destruct];
						if (!OldDestructor->traits.GetTrait(asTRAIT_GENERIC_TEMPLATE_FUNCTION))
						{
							asCScriptFunction* NewDestructor = Engine->GenerateTemplateFunction(NewInstance, Engine->scriptFunctions[NewInstance->beh.destruct]);
							ScriptUpdateMap.Functions.Add(OldDestructor, NewDestructor);
						}
					}

					return NewInstance;
				};
			};

			// Generate new template instances
			for (auto Module : CompiledModules)
			{
				asCModule* ScriptModule = Module->ScriptModule;
				if (ScriptModule == nullptr)
					continue;
				if (ScriptModule->ReloadOldModule == nullptr)
					continue;

				for (int n = 0, Count = ScriptModule->ReloadOldModule->templateInstances.Num(); n < Count; ++n)
				{
					asCObjectType* OldInstance = ScriptModule->ReloadOldModule->templateInstances[n];
					FTemplateReplacementHelper::CreateReplacementTemplateType(Engine, ScriptUpdateMap, OldInstance);
				}
			}

			// If we decided to do reference replacement on any modules that were previously compiled, do so
			for (auto Module : ModulesToUpdateReferences)
			{
				asCModule* ScriptModule = Module->ScriptModule;
				if (ScriptModule == nullptr)
					continue;

				ScriptModule->UpdateReferencesInReflectionDataOnly(ScriptUpdateMap);
				UpdateScriptReferencesInUnrealData(ScriptUpdateMap, Module);
			}

			if (bRecompiledAnyDependencies)
			{
				// Replace all the old pointers with the new pointers
				for (auto Module : CompiledModules)
				{
					asCModule* ScriptModule = Module->ScriptModule;
					if (ScriptModule == nullptr)
						continue;

					ScriptModule->UpdateReferencesInReflectionDataOnly(ScriptUpdateMap);
				}
			}
		}

		{
			FAngelscriptScopeTimer StageTimer(TEXT("script compilation class layouting"));

			// Now that we have properly stage1&stage2'd the modules, and all modules have references to the newly generated types,
			// we make sure anything we've actually recompiled is properly layouted
			for (auto Module : CompiledModules)
			{
				asCModule* ScriptModule = Module->ScriptModule;
				if (ScriptModule == nullptr)
					continue;
				if (Module->bLoadedPrecompiledCode)
					continue;

				                                                                                                   
				if (Module->bCompileError) continue;
				                                                                                                 
				auto Result = ScriptModule->builder->BuildLayoutClasses();
				if (Result != asSUCCESS)
					Module->bCompileError = true;
			}

			// Now that class layouting is done, make sure all template types are layouted as well
			ScriptEngine->deferCalculatingTemplateSize = false;
			for (asCObjectType* tmpl : ScriptEngine->unvalidatedTemplateInstances)
				tmpl->CalculateTemplateSize();

			if (ModulesToUpdateReferences.Num() != 0)
			{
				// Create allocations for global variables after all classes are layouted
				for (auto Module : CompiledModules)
				{
					asCModule* ScriptModule = Module->ScriptModule;
					if (ScriptModule == nullptr)
						continue;
					if (Module->bLoadedPrecompiledCode)
						continue;

					                                                                                                   
					if (Module->bCompileError) continue;
					                                                                                                 
					ScriptModule->builder->BuildAllocateGlobalVariables();
				}

				// Add the actual memory for the global variables to the replacement list
				for (const auto& GlobalPropertyElement : ScriptUpdateMap.GlobalProperties)
				{
					asCGlobalProperty* OldProperty = GlobalPropertyElement.Key;
					asCGlobalProperty* NewProperty = GlobalPropertyElement.Value;

					ScriptUpdateMap.GlobalVariablePointers.Add(
						OldProperty->GetAddressOfValue(),
						NewProperty->GetAddressOfValue()
					);
				}

				// Now that all classes are layouted (and global variables have been allocated),
				// we can update references in old modules. We do this before we layout the functions,
				// because that will initialize global variables and could call into old functions.
				for (auto Module : ModulesToUpdateReferences)
				{
					asCModule* ScriptModule = Module->ScriptModule;
					if (ScriptModule == nullptr)
						continue;

					ScriptModule->UpdateReferencesInScriptBytecode(ScriptUpdateMap);
				}
			}

			// Functions also need to be layouted
			for (auto Module : CompiledModules)
			{
				asCModule* ScriptModule = Module->ScriptModule;
				if (ScriptModule == nullptr)
					continue;
				if (Module->bLoadedPrecompiledCode)
					continue;
				if (Module->bCompileError)
					continue;

				auto Result = ScriptModule->builder->BuildLayoutFunctions();
				if (Result != asSUCCESS)
					Module->bCompileError = true;
			}
		}

		// It should be visible which modules are compiling during a hotreload
		if (CompileType != ECompileType::Initial && bIsInitialCompileFinished)
		{
			for (auto Module : CompiledModules)
			{
				asCModule* ScriptModule = Module->ScriptModule;
				if (ScriptModule == nullptr)
					continue;
				if (ScriptModule->ReloadState == asCModule::EReloadState::RecompiledWithStructuralChanges)
				{
					UE_LOG(Angelscript, Log, TEXT("Compiling (structural): %s"), *Module->ModuleName);
				}
				else
				{
					UE_LOG(Angelscript, Log, TEXT("Compiling (code only): %s"), *Module->ModuleName);
				}
			}
		}

                                                                                                       
        if (FPreparedModuleCacheSet::IsApplying() && !bHadCompileErrors)
        {
            FString CacheError;
            if (!FPreparedModuleCacheSet::LinkFunctions(CacheError))
            {
                bHadCompileErrors = true;
                for (const auto& Module : CompiledModules)
                {
                    Module->bCompileError = true;
                    ScriptCompileError(Module, 1, CacheError);
                }
            }
        }
                                                                                                     
		{
			FAngelscriptScopeTimer StageTimer(TEXT("script compilation stage3"));

			for (auto Module : CompiledModules)
			{
				// Update progress indicator
				if (--ProgressUpdateCounter <= 0 && ProgressUpdatesDone < 10)
				{
					SlowTask.EnterProgressFrame(0.025f);
					ProgressUpdateCounter = FMath::Max(CompiledModules.Num() / 10, 10);
					ProgressUpdatesDone += 1;
				}

				// Perform stage 3 of compilation
				CompileModule_Code_Stage3(CompileType, Module);

				// Cancel out on a compile error if we're
				// doing a hot-reload compile.
				if (Module->bCompileError)
					bHadCompileErrors = true;
			}
		}

		// If we added any precompiled modules, finalize them now
		if (PrecompiledData != nullptr && bUsePrecompiledData)
		{
			PrecompiledData->PrepareToFinalizePrecompiledModules();
		}

		{
			FAngelscriptScopeTimer StageTimer(TEXT("script compilation stage4"));

			// Validate all template instances we've created
			asCBuilder builder(ScriptEngine, nullptr);
			builder.Reset();
			builder.EvaluateTemplateInstances(false);
			ScriptEngine->deferValidationOfTemplateTypes = false;

			if (builder.numErrors > 0)
				bHadCompileErrors = true;

                                                                                                       
            if (!bHadCompileErrors && FPreparedModuleCacheSet::IsApplying())
            {
                FString CacheError;
                if (!FPreparedModuleCacheSet::ValidateNativeLayouts(true, CacheError))
                {
                    bHadCompileErrors = true;
                    for (const auto& Module : CompiledModules)
                    {
                        Module->bCompileError = true;
                        ScriptCompileError(Module, 1, CacheError);
                    }
                }
            }
                                                                                                     

                                                                                                        
            const bool bErrorsBeforeExtensionAdmission = bHadCompileErrors;
                                                                                                      
                                                                                                  
if (!bHadCompileErrors)
            {
                FString Error;
                if (!AngelscriptCoreExtensionPoints::Private::ValidateModuleAdmission(CompiledModules, Error))
                {
                    bHadCompileErrors = true;
                    if (Error.IsEmpty()) Error = TEXT("Module admission rejected.");
                    for (auto Module : CompiledModules)
                    {
                        Module->bCompileError = true;
                        ScriptCompileError(Module, 1, Error);
                    }
                }
            }
                                                                                                
                                                                                                         
            if (!bHadCompileErrors)
            {
                FString Error;
                if (!AngelscriptCoreExtensionPoints::Private::ValidateNativeStructPropertyDeclarations(CompiledModules, Error))
                {
                    bHadCompileErrors = true;
                    for (const auto& Module : CompiledModules)
                    {
                        Module->bCompileError = true;
                        ScriptCompileError(Module, 1, Error);
                    }
                }
            }
                                                                                                       
                                                                                                         
            if (!bHadCompileErrors && AngelscriptCoreExtensionPoints::Private::GHasScriptVirtualValidator)
            {
                FString Error;
                if (!AngelscriptCoreExtensionPoints::Private::ValidateScriptVirtuals(CompiledModules, Error))
                {
                    bHadCompileErrors = true;
                    if (Error.IsEmpty()) Error = TEXT("Script virtual admission rejected.");
                    for (auto Module : CompiledModules)
                    {
                        Module->bCompileError = true;
                        ScriptCompileError(Module, 1, Error);
                    }
                }
            }
                                                                                                       
                                                                                                        
            if (ActiveExplicitReload && !bErrorsBeforeExtensionAdmission && bHadCompileErrors)
                ActiveExplicitReload->FailureStage = AngelscriptCoreExtensionPoints::EReloadFailureStage::Admission;
                                                                                                      


                                                                                                  
			if (!bHadCompileErrors && AngelscriptCoreExtensionPoints::Private::GExecutionBudgetRegistered.load(std::memory_order_acquire))
			{
				for (const auto& Module : CompiledModules)
					if (!Module->bLoadedPrecompiledCode && Module->ScriptModule)
						Module->ScriptModule->JITCompile();
			}
			if (!bHadCompileErrors)
			{
				FString Error;
				if (!AngelscriptCoreExtensionPoints::Private::ValidateExecutionBudgetModules(CompiledModules, Error))
				{
					bHadCompileErrors = true;
					for (auto Module : CompiledModules)
					{
						Module->bCompileError = true;
						ScriptCompileError(Module, 1, Error);
					}
				}
			}
                                                                                                

			if (!bHadCompileErrors)
			{
				for (auto Module : CompiledModules)
				{
					// Update progress indicator
					if (--ProgressUpdateCounter <= 0 && ProgressUpdatesDone < 10)
					{
						SlowTask.EnterProgressFrame(0.025f);
						ProgressUpdateCounter = FMath::Max(CompiledModules.Num() / 10, 10);
						ProgressUpdatesDone += 1;
					}

					// Perform stage 4 of compilation
					CompileModule_Globals_Stage4(CompileType, Module);

					// Cancel out on a compile error if we're
					// doing a hot-reload compile.
					if (Module->bCompileError)
						bHadCompileErrors = true;
				}
			}
		}
	}

	ScriptEngine->BuildCompleted();
	bIgnoreCompileErrorDiagnostics = false;
                                                                                                          
    TransientManagerCall.Reset();
    if (!AngelscriptCoreExtensionPoints::Private::FinishTransientManagerCompile()) bHadCompileErrors = true;
                                                                                                        

	// Decide whether to swap in the new modules or not
	bool bShouldSwapInModules = true;
	bool bFullReloadRequired = false;

	// In script reloads, don't swap in anything unless
	// *everything* compiled without errors, so we don't
	// end up in inconsistent state.
	if (bHadCompileErrors)
	{
		UE_LOG(Angelscript, Error, TEXT("Hot reload failed due to script compile errors. Keeping all old script code."));
		bShouldSwapInModules = false;
	}





#if WITH_EDITOR
	// If any script modules specified usage restrictions we should check those now
	CheckUsageRestrictions(CompiledModules);
#endif

	TArray<TSharedRef<FAngelscriptModuleDesc>> DiscardedModules;

                                                                                                        
	TUniquePtr<FAngelscriptExecutionWriteScope> ExecutionWriteScope;
	if (CompileType != ECompileType::Initial)
		ExecutionWriteScope = MakeUnique<FAngelscriptExecutionWriteScope>();
                                                                                                      
	if (bShouldSwapInModules)
	{
		FAngelscriptClassGenerator ClassGenerator;

		// Run the delegate that the game might hook to provide more errors/warnings
		FAngelscriptCodeModule::GetPreGenerateClasses().Broadcast(CompiledModules);

		for (auto Module : CompiledModules)
		{
			if (Module->ScriptModule != nullptr)
			{
				// Generate classes for the module based on the preprocessed data and the compiled angelscript data
				ClassGenerator.AddModule(Module);
			}
		}

		// Update progress indicator
		SlowTask.EnterProgressFrame(0.5f, FText::FromString(TEXT("Class Generator Setup")));

		// Perform the actual reload
		auto ReloadReq = ClassGenerator.Setup();

		bool bVerifiedProperties = true;
		if (GIsEditor || bScriptDevelopmentMode)
		{
			// Verify Unreal properties
			bVerifiedProperties = VerifyPropertySpecifiers(CompiledModules);
		}

                                                                                                             
        const bool bActualFullReload = CompileType != ECompileType::SoftReloadOnly
            && (ReloadReq == FAngelscriptClassGenerator::EReloadRequirement::FullReloadSuggested
                || ReloadReq == FAngelscriptClassGenerator::EReloadRequirement::FullReloadRequired
                );
        TOptional<AngelscriptReloadSafety::FPreparedPayloadReloadScope> PreparedPayloadScope;
        if (bVerifiedProperties && bActualFullReload)
        {
            PreparedPayloadScope.Emplace();
            FString AdmissionError;
            if (!ClassGenerator.ValidatePayloadReloads(AdmissionError))
            {
                UE_LOG(Angelscript, Error, TEXT("SCRIPT_RELOAD_ADMISSION_REJECTED before_swap=1 reason=%s"), *AdmissionError);
                bVerifiedProperties = false;
            }
        }
                                                                                                           
		if (!bVerifiedProperties)
		{
			bShouldSwapInModules = false;
			bHadCompileErrors = true;
		}
		else
		{
			// Run the delegate that the game might hook to provide more errors/warnings
			FAngelscriptCodeModule::GetPostSetupClasses().Broadcast(CompiledModules);

			// Emit diagnostics before we go into potentially very slow unreal reload
			EmitDiagnostics();

			// Update progress indicator
			SlowTask.EnterProgressFrame(1.5f, FText::FromString(TEXT("Class Generation")));

                                                                                                           
            FString PayloadLeaseError;
            if (PreparedPayloadScope.IsSet() && PreparedPayloadScope->Lease
                && !PreparedPayloadScope->Lease->ValidateBeforeSwap(PayloadLeaseError))
            {
                UE_LOG(Angelscript, Error, TEXT("SCRIPT_RELOAD_ADMISSION_REJECTED before_swap=1 reason=%s"), *PayloadLeaseError);
                bShouldSwapInModules = false;
                bHadCompileErrors = true;
            }
            else
                                                                                                         
			switch (ReloadReq)
			{
				case FAngelscriptClassGenerator::EReloadRequirement::SoftReload:
                                                                                                 
				{
					TOptional<AngelscriptReloadSafety::FCommittedReloadScope> CommittedReloadScope;
					if (bIsInitialCompileFinished) CommittedReloadScope.Emplace();
                                                                                               
                                                                                                                     
					                    SwapInModules(CompiledModules, DiscardedModules);
                                                                                                                   
					ClassGenerator.PerformSoftReload();
                                                                                                    
				}
                                                                                                  
					break;
				case FAngelscriptClassGenerator::EReloadRequirement::FullReloadSuggested:
					if (CompileType == ECompileType::SoftReloadOnly)
					{
#if WITH_EDITOR
						FString Msg =
							TEXT("Performing a Soft Reload during PIE. New UPROPERTY()s and UFUNCTION()s won't show up")
								TEXT(" until full reload. A Full Reload will be queued for after PIE ends.");
						UE_LOG(Angelscript, Warning, TEXT("%s"), *Msg);

						for (auto Module : CompiledModules)
						{
							if (ClassGenerator.WantsFullReload(Module))
							{
								TArray<int32> Lines;
								ClassGenerator.GetFullReloadLines(Module, Lines);
								for (int32 ReloadLine : Lines)
									ScriptCompileError(Module, ReloadLine, Msg, false);
							}
						}
#endif
						bWasFullyHandled = false;
                                                                                                          
						TOptional<AngelscriptReloadSafety::FCommittedReloadScope> CommittedReloadScope;
						if (bIsInitialCompileFinished) CommittedReloadScope.Emplace();
                                                                                                        
                                                                                                                     
						                    SwapInModules(CompiledModules, DiscardedModules);
                                                                                                                   
						ClassGenerator.PerformSoftReload();
					}
					else
					{
                                                                                                      
						TOptional<AngelscriptReloadSafety::FCommittedReloadScope> CommittedReloadScope;
						if (bIsInitialCompileFinished) CommittedReloadScope.Emplace();
						TOptional<TGuardValue<bool*>> NativeReloadOutcomeScope;
						if (IsInGameThread())
							NativeReloadOutcomeScope.Emplace(ActiveNativeReloadFailure, &bNativeReloadFailed);
                                                                                                    
                                                                                                                     
						                    SwapInModules(CompiledModules, DiscardedModules);
                                                                                                                   
						ClassGenerator.PerformFullReload();
					}
					break;
				case FAngelscriptClassGenerator::EReloadRequirement::FullReloadRequired:
					if (CompileType == ECompileType::SoftReloadOnly)
					{
						FString Msg =
							TEXT("Full Reload is required due to UPROPERTY() or UFUNCTION() changes, but cannot")
								TEXT(" perform a full reload right now. Keeping old angelscript code active.");
						UE_LOG(Angelscript, Error, TEXT("%s"), *Msg);

						for (auto Module : CompiledModules)
						{
							if (ClassGenerator.NeedsFullReload(Module))
							{
								TArray<int32> Lines;
								ClassGenerator.GetFullReloadLines(Module, Lines);
								for (int32 ReloadLine : Lines)
									ScriptCompileError(Module, ReloadLine, Msg, true);
							}
						}
						bShouldSwapInModules = false;
						bFullReloadRequired = true;
					}
					else
					{
                                                                                                     
						TOptional<AngelscriptReloadSafety::FCommittedReloadScope> CommittedReloadScope;
						if (bIsInitialCompileFinished) CommittedReloadScope.Emplace();
						TOptional<TGuardValue<bool*>> NativeReloadOutcomeScope;
						if (IsInGameThread())
							NativeReloadOutcomeScope.Emplace(ActiveNativeReloadFailure, &bNativeReloadFailed);
                                                                                                   
                                                                                                                     
						                    SwapInModules(CompiledModules, DiscardedModules);
                                                                                                                   
						ClassGenerator.PerformFullReload();
					}
					break;
				case FAngelscriptClassGenerator::EReloadRequirement::Error:
					UE_LOG(Angelscript, Error,
						TEXT("An error was encountered during angelscript hot reload. Keeping old angelscript code "
							 "active."));
					bShouldSwapInModules = false;
					bHadCompileErrors = true;
					break;
			}
		}
	}

	if (bShouldSwapInModules)
	{
		// Actually delete old modules
		{
			FAngelscriptScopeTimer PostTimer(TEXT("old module cleanup"));
			for (auto OldModule : DiscardedModules)
			{
				if (OldModule->ScriptModule != nullptr)
				{
					// Discard it from the engine as well
                                                                                                         
					if (AngelscriptRetiredModules::DeferDiscard(OldModule)) continue;
                                                                                                       
					Engine->DiscardModule(OldModule->ScriptModule->GetName());
					OldModule->ScriptModule = nullptr;
				}
			}

			Engine->DeleteDiscardedModules();
		}
		
		// Remove all old template instances we are no longer using
		for (auto TemplateElem : ScriptUpdateMap.TemplateInstances)
		{
			// Key contains the old instance, which we discard
			Engine->DiscardTemplateInstance(TemplateElem.Key);
			// We've held a reference to the old instance just in case, which we drop now
			TemplateElem.Key->ReleaseInternal();
		}

		{
			FAngelscriptScopeTimer PostTimer(TEXT("update module cache"));
			for (auto Module : CompiledModules)
			{
				// Update the cache of script module to module desc
				if (Module->ScriptModule != nullptr)
				{
					ModulesByScriptModule.Add(Module->ScriptModule, Module);
				}

				// If the module has received any synthetic errors from the class generator,
				// make sure it gets recompiled until those go away
				if (Module->bModuleSwapInError)
				{
					for (auto& Section : Module->Code)
						PreviouslyFailedReloadFiles.Add(FFilenamePair{ Section.AbsoluteFilename, Section.RelativeFilename });
				}
			}
		}
	}
	else
	{
		// Any existing modules that we replaced references in,
		// well, we need to replace the references back again to the old ones, yay!
		if (ModulesToUpdateReferences.Num() != 0)
		{
			FAngelscriptScopeTimer PostTimer(TEXT("undo script reference update"));

			asModuleReferenceUpdateMap ReverseUpdateMap;
			ScriptUpdateMap.BuildReverseMap(OUT ReverseUpdateMap);

			for (auto Module : ModulesToUpdateReferences)
			{
				asCModule* ScriptModule = Module->ScriptModule;
				if (ScriptModule == nullptr)
					continue;

				ScriptModule->UpdateReferencesInReflectionDataOnly(ReverseUpdateMap);
				UpdateScriptReferencesInUnrealData(ReverseUpdateMap, Module);
				ScriptModule->UpdateReferencesInScriptBytecode(ReverseUpdateMap);
			}
		}

		// Remove all new template instances we won't actually be using
		for (auto TemplateElem : ScriptUpdateMap.TemplateInstances)
		{
			// Value contains the new instance, which we discard
			Engine->DiscardTemplateInstance(TemplateElem.Value);
			// We previously held a reference to the old instance (in Key), to make sure
			// it didn't get deleted. We drop that reference now, it's been replaced back into the old modules.
			TemplateElem.Key->ReleaseInternal();
		}

		// Discard script modules for stuff we haven't decided to swap in
		for (auto Module : CompiledModules)
		{
			if (Module->ScriptModule != nullptr)
			{
				auto* OldScriptModule = (asCModule*)Module->ScriptModule;
				OldScriptModule->RemoveTypesAndGlobalsFromEngineAvailability();
				OldScriptModule->InternalReset();
				Engine->DiscardModule(OldScriptModule->GetName());

				Module->ScriptModule = nullptr;
			}
		}
	}


	// If we have any new diagnostics, emit them again
	if (bDiagnosticsDirty)
		EmitDiagnostics();

	// Reset reload state on all modules
	for (int i = 0, Count = Engine->scriptModules.GetLength(); i < Count; ++i)
	{
		asCModule* ScriptModule = Engine->scriptModules[i];
		if (ScriptModule == nullptr)
			continue;

		ScriptModule->ReloadState = asCModule::EReloadState::None;
		ScriptModule->ReloadOldModule = nullptr;
		ScriptModule->ReloadNewModule = nullptr;
	}

	ECompileResult Result = ECompileResult::FullyHandled;
	if (!bShouldSwapInModules || bHadCompileErrors)
		Result = bFullReloadRequired ? ECompileResult::ErrorNeedFullReload : ECompileResult::Error;
	else if (!bWasFullyHandled)
		Result = ECompileResult::PartiallyHandled;

                                                                                                  
	if (CompileType == ECompileType::Initial)
	{
		check(UASClass::IsActorBindingStateEmpty());
	}
	else
	{
		check(ExecutionWriteScope.IsValid());
		UASClass::ResetActorBindingState();
	}
                                                                                                
                                                                                                               
	ExecutionWriteScope.Reset();
                                                                                                             
                                                                                                                
	if (bNativeReloadFailed)
	{
		// The module swap and its cleanup are already complete. Do not announce
		// success or replay this failure through the compilation retry queues.
		FAngelscriptCodeModule::GetReloadHadErrors().Broadcast();
		OutCompiledModules = MoveTemp(CompiledModules);
		return ECompileResult::NativeReloadFailed;
	}
                                                                                                              
	if (bShouldSwapInModules && !bHadCompileErrors)
	{
		FAngelscriptCompilationDelegate& PostCompileDelegate = FAngelscriptCodeModule::GetPostCompile();
		if (PostCompileDelegate.IsBound())
			PostCompileDelegate.Broadcast();

#if WITH_EDITOR
		if (FAngelscriptManager::Get().bIsInitialCompileFinished && bCompletedAssetScan
			&& !FAngelscriptManager::bSimulateCooked && !IsRunningCookCommandlet()
			&& GetDefault<UAngelscriptTestSettings>()->bEnableTestDiscovery)
		{
			for (auto Module : CompiledModules)
			{
				// Avoid discovering tests if Asset Manager has not finised scanning.
				// Test discovery will be performed after initial scan is completed.
				DiscoverUnitTests(*Module, Module->UnitTestFunctions);
				DiscoverIntegrationTests(*Module, Module->IntegrationTestFunctions);
			}
		}
#endif
	}
	else
	{
		FAngelscriptCompilationDelegate& ReloadErrorsDelegate = FAngelscriptCodeModule::GetReloadHadErrors();
		if (ReloadErrorsDelegate.IsBound())
			ReloadErrorsDelegate.Broadcast();
	}

	if (CompileType != ECompileType::Initial
		&& Result != ECompileResult::FullyHandled)
	{
		TArray<FFilenamePair> AllCompiledFiles;
		for (auto Module : CompiledModules)
		{
			for (auto& Section : Module->Code)
				AllCompiledFiles.Add(FFilenamePair{ Section.AbsoluteFilename, Section.RelativeFilename });
		}

		if (Result == ECompileResult::ErrorNeedFullReload)
		{
			// An error was caused because we need a full reload, so queue that up
			for (const auto& RepeatFile : AllCompiledFiles)
				QueuedFullReloadFiles.Add(RepeatFile);

			PreviouslyFailedReloadFiles.Append(AllCompiledFiles);
		}
		else if (Result == ECompileResult::Error)
		{
			// Store failed files so we retry them next reload automatically
			PreviouslyFailedReloadFiles.Append(AllCompiledFiles);
		}
		else if (Result == ECompileResult::PartiallyHandled)
		{
			// If the compilation wasn't fully handled, queue up the files we soft reloaded
			// for a full reload later when it is possible.
			for (const auto& RepeatFile : AllCompiledFiles)
				QueuedFullReloadFiles.Add(RepeatFile);
		}
	}

	OutCompiledModules = MoveTemp(CompiledModules);

	return Result;
}

void FAngelscriptManager::UpdateScriptReferencesInUnrealData(struct asModuleReferenceUpdateMap& UpdateMap, TSharedRef<FAngelscriptModuleDesc> Module)
{
	auto UpdateTypeUsage = [&](FAngelscriptTypeUsage& Type)
	{
		if (Type.ScriptType != nullptr)
		{
			auto* NewTypeInfo = UpdateMap.Types.FindRef((asCTypeInfo*)Type.ScriptType);
			if (NewTypeInfo != nullptr)
				Type.ScriptType = NewTypeInfo;
		}
	};

	auto UpdateFunctionDesc = [&](FAngelscriptFunctionDesc& Function)
	{
		UpdateTypeUsage(Function.ReturnType);

		for (auto& Argument : Function.Arguments)
		{
			UpdateTypeUsage(Argument.Type);
		}
	};

	auto UpdateUnrealFunction = [&](UASFunction* Function)
	{
		UpdateTypeUsage(Function->ReturnArgument.Type);
		for (auto& Argument : Function->Arguments)
			UpdateTypeUsage(Argument.Type);
		for (auto& Argument : Function->DestroyArguments)
			UpdateTypeUsage(Argument.Type);
	};

	for (auto Class : Module->Classes)
	{
		for (auto Property : Class->Properties)
		{
			UpdateTypeUsage(Property->PropertyType);
		}

		for (auto Method : Class->Methods)
		{
			UpdateFunctionDesc(*Method);
			if (Method->Function != nullptr)
				UpdateUnrealFunction((UASFunction*)Method->Function);
		}
	}

	for (auto Delegate : Module->Delegates)
	{
		UpdateFunctionDesc(*Delegate->Signature);
	}
}

void FAngelscriptManager::CompileModule_Types_Stage1(ECompileType CompileType, TSharedRef<struct FAngelscriptModuleDesc> Module)
{
	// Modules always compile with a temporary name, the code
	// then later decides whether to use them and rename them.
	FString TempName = Module->ModuleName;
	if (CompileType != ECompileType::Initial)
	{
		TempName = FString::Printf(TEXT("%s_NEW_%d"), *TempName, TempNameIndex);
		TempNameIndex += 1;
	}

	// Generate the angelscript module
	auto* ScriptModule = (asCModule*)Engine->GetModule(TCHAR_TO_ANSI(*TempName), asGM_ALWAYS_CREATE);
	if (CompileType != ECompileType::Initial)
		ScriptModule->unsuffixedModuleName = TCHAR_TO_ANSI(*Module->ModuleName);
                                                                                            
    ScriptModule->cuvissTypeScope = Module->CoreTypeScope;
                                                                                          

                                                                                                  
    if (!FPreparedModuleCacheSet::IsApplying(Module->ModuleCacheContext))
    {
        Module->CoreCacheSetGuid.Invalidate();
        Module->CoreCacheFileIdentity.Reset();
        Module->CoreCacheRelativePath.Reset();
    }
    Module->ScriptModule = ScriptModule;
                                                                                                
                                                                                                   
    Module->CoreGenerationId = AngelscriptCoreExtensionPoints::Private::GetModuleGeneration(ScriptModule);
                                                                                                 
                                                                                                  
    FString GenerationError;
    if (!AngelscriptCoreExtensionPoints::Private::BindExecutionBudgetGeneration(Module, GenerationError))
    {
        Module->bCompileError = true;
        ScriptCompileError(Module, 1, GenerationError.IsEmpty() ? TEXT("Execution budget generation binding rejected") : GenerationError, true);
        return;
    }
                                                                                                

	// Check if we have precompiled data for this module and use it if we can

                                                                                                       
	if (Module->ModuleCacheContext)
	{
		const auto* Cached = Module->ModuleCacheContext->Modules.Find(Module->ModuleName);
		if (!Cached)
		{
			Module->ScriptModule = ScriptModule;
			Module->bCompileError = true;
			return;
		}
		Cached->ApplyToModule_Stage1(*Module->ModuleCacheContext, ScriptModule);
		Module->PrecompiledData = Cached;
		Module->bCompileError = false;
		Module->ScriptModule = ScriptModule;
		Module->bLoadedPrecompiledCode = true;
		return;
	}
                                                                                                     

	if (PrecompiledData != nullptr && bUsePrecompiledData)
	{
		const FAngelscriptPrecompiledModule* CompiledModule = PrecompiledData->Modules.Find(Module->ModuleName);
		if (CompiledModule != nullptr)
		{
			CompiledModule->ApplyToModule_Stage1(*PrecompiledData, ScriptModule);

			Module->PrecompiledData = CompiledModule;
                                                                                                                     
						Module->bCompileError = false;
                                                                                                                   
			Module->ScriptModule = ScriptModule;
			Module->bLoadedPrecompiledCode = true;
			return;
		}
		else
		{
			UE_LOG(Angelscript, Warning, TEXT("Angelscript precompiled data did not include any code for module '%s'."), *Module->ModuleName);
		}
	}

	// Set up proper pre-class data, this tells angelscript how
	// to treat compilation for classes derived from code classes.
	for (auto ClassDesc : Module->Classes)
	{
		if (ClassDesc->CodeSuperClass == nullptr)
			continue;

                                                                                                   
        FString CarrierError;
        if (!AngelscriptCoreExtensionPoints::Private::ValidateBlueprintCarrierForCompilation(
            Module->ModuleName, ClassDesc->ClassName, ClassDesc->CodeSuperClass, CarrierError))
        {
            Module->bCompileError = true;
            ScriptCompileError(Module, ClassDesc->LineNumber,
                TEXT("ASR-CLASS-CARRIER-INVALID: ") + CarrierError, true);
            return;
        }
                                                                                                 

		asPreClassData Data;
		Data.PropertyOffset = ClassDesc->CodeSuperClass->GetPropertiesSize();

		FString SuperClassName = FAngelscriptType::GetBoundClassName(ClassDesc->CodeSuperClass);
		Data.ShadowType = Engine->allRegisteredTypesByName.FindFirst_CaseInsensitive(TCHAR_TO_ANSI(*SuperClassName));

		checkf(Data.ShadowType != nullptr, TEXT("Unable to find C++ class %s to inherit from"), *SuperClassName);

		ScriptModule->AddPreClassData(TCHAR_TO_ANSI(*ClassDesc->ClassName), Data);
	}

	// Delegates need to be tagged with a userdata tag so they can be detected correctly during compilation
	for (auto DelegateDesc : Module->Delegates)
	{
		asPreClassData Data;
		if (DelegateDesc->bIsMulticast)
		{
			Data.InitialUserData = FAngelscriptType::TAG_UserData_Multicast_Delegate;
			Data.ShadowType = FAngelscriptType::MulticastTypeInfo;
		}
		else
		{
			Data.InitialUserData = FAngelscriptType::TAG_UserData_Delegate;
			Data.ShadowType = FAngelscriptType::DelegateTypeInfo;
		}

		ScriptModule->AddPreClassData(TCHAR_TO_ANSI(*DelegateDesc->DelegateName), Data);
	}

	// Add all code we need
	for (auto& Section : Module->Code)
	{
		ScriptModule->AddScriptSection(TCHAR_TO_ANSI(*Section.AbsoluteFilename), TCHAR_TO_UTF8(*Section.Code), 0, 0);
                                                                                                     
		if (!Section.SourceLines.IsEmpty())
		{
			auto* Code = ScriptModule->builder->scripts[ScriptModule->builder->scripts.GetLength() - 1];
			for (int32 Line : Section.SourceLines)
				Code->sourceLines.PushLast(Line);
		}
                                                                                                   
	}

#if WITH_EDITOR
	// Allow the script compiler to see which lines are editor-only so it can emit warnings
	ScriptModule->builder->SetEditorOnlyBlockLinePositions(Module->EditorOnlyBlockLines);
	ScriptModule->builder->isEditorOnlyModule = Module->ModuleName.StartsWith(TEXT("Editor.")) || Module->ModuleName.Contains(TEXT(".Editor."));
#endif

	Module->ScriptModule = ScriptModule;
}

void FAngelscriptManager::CompileModule_Functions_Stage2(ECompileType CompileType, TSharedRef<struct FAngelscriptModuleDesc> Module)
{
	auto* ScriptModule = (asCModule*)Module->ScriptModule;
	if (Module->bCompileError)
		return;
	if (ScriptModule == nullptr)
		return;

	if (Module->bLoadedPrecompiledCode)
	{
                                                                                                       
		if (Module->ModuleCacheContext)
			Module->PrecompiledData->ApplyToModule_Stage2(*Module->ModuleCacheContext, ScriptModule);
		else
                                                                                                     
                                                                                                                     
				Module->PrecompiledData->ApplyToModule_Stage2(*PrecompiledData, ScriptModule);
                                                                                                                   
		return;
	}

	auto Result = ScriptModule->builder->BuildGenerateFunctions();
                                                                                                     
	if (Result == asSUCCESS)
	{
		for (const auto& Section : Module->Code)
		{
			if (Section.UserGeneratedFunctions.IsEmpty()) continue;
			for (asUINT Index = 0; Index < ScriptModule->scriptFunctions.GetLength(); ++Index)
			{
				auto* Function = ScriptModule->scriptFunctions[Index];
				const char* Filename = Function->GetScriptSectionName();
				if (Filename && Section.AbsoluteFilename == ANSI_TO_TCHAR(Filename)
					&& Section.UserGeneratedFunctions.Contains(ANSI_TO_TCHAR(Function->name.AddressOf())))
				{
					Function->userMappedGeneratedFunction = true;
					ScriptModule->hasUserMappedGeneratedFunctions = true;
				}
			}
		}
	}
                                                                                                   
	if (Result != asSUCCESS)
		Module->bCompileError = true;
                                                                                                  
	if (Result == asSUCCESS)
		PrepareAngelscriptFieldDestruction(Module);
                                                                                                
}

void FAngelscriptManager::CompileModule_Code_Stage3(ECompileType CompileType, TSharedRef<struct FAngelscriptModuleDesc> Module)
{
                                                                                                       
    if (Module->ModuleCacheContext && Module->bCompileError) return;
                                                                                                     
	auto* ScriptModule = (asCModule*)Module->ScriptModule;
	if (ScriptModule == nullptr)
		return;

	if (Module->bLoadedPrecompiledCode)
	{
                                                                                                       
		if (Module->ModuleCacheContext)
			Module->PrecompiledData->ApplyToModule_Stage3(*Module->ModuleCacheContext, ScriptModule);
		else
                                                                                                     
                                                                                                                     
				Module->PrecompiledData->ApplyToModule_Stage3(*PrecompiledData, ScriptModule);
                                                                                                                   
		return;
	}

                                                                                                   
	if (Module->bCompileError && ScriptModule->builder == nullptr) return;
                                                                                                 
	auto Result = ScriptModule->builder->BuildCompileCode();
	if (Result != asSUCCESS)
		Module->bCompileError = true;

	asDELETE(ScriptModule->builder, asCBuilder);
	ScriptModule->builder = nullptr;

                                                                                                  
	// Admission publishes the candidate generation's policy before JIT queries it.
	if (!AngelscriptCoreExtensionPoints::Private::GExecutionBudgetRegistered.load(std::memory_order_acquire))
                                                                                                
	ScriptModule->JITCompile();
}

void FAngelscriptManager::CompileModule_Globals_Stage4(ECompileType CompileType, TSharedRef<struct FAngelscriptModuleDesc> Module)
{
	auto* ScriptModule = (asCModule*)Module->ScriptModule;
	if (ScriptModule == nullptr)
		return;

	check(!Module->bCompileError);
	ScriptModule->ResetGlobalVars(0);

#if WITH_AS_COVERAGE
	if (CodeCoverage != nullptr && !Module->bCompileError)
	{
		CodeCoverage->MapExecutableLines(*Module);
	}
#endif
}

#if WITH_AS_DEBUGSERVER
bool FAngelscriptManager::IsEvaluatingDebuggerWatch()
{
	if (DebugServer == nullptr)
		return false;
	if (DebugServer->bIsEvaluatingDebuggerWatch)
		return true;
	return false;
}
#endif

void FAngelscriptManager::BroadcastDebugDatabase() const
{
#if WITH_AS_DEBUGSERVER
	if (DebugServer == nullptr)
		return;
	
	DebugServer->BroadcastDebugDatabase();
#endif
}

FString FAngelscriptManager::FormatDiagnostics()
{
	// Prefer to display errors above warnings
	FString ErrorsStr;
	FString WarningsStr;
	for (auto& FileDiagElem : Diagnostics)
	{
		if (FileDiagElem.Value.Diagnostics.Num() == 0)
		{
			continue;
		}

		FString FileStr = "\n" + FileDiagElem.Value.Filename + ":\n";
		bool bHasError = false;
		for (auto& Diag : FileDiagElem.Value.Diagnostics)
		{
			if (Diag.Row || Diag.Column)
			{
				FileStr += FString::Printf(TEXT("(%d:%d) "), Diag.Row, Diag.Column);
			}
			FileStr += Diag.Message;
			FileStr += TEXT("\n");
			bHasError |= Diag.bIsError;
		}

		if (bHasError)
		{
			ErrorsStr += FileStr;
		}
		else
		{
			WarningsStr += FileStr;
		}
	}
	return ErrorsStr + "\n" + WarningsStr;
}

void FAngelscriptManager::ResetDiagnostics()
{
	Diagnostics.Empty();
}

void FAngelscriptManager::EmitDiagnostics(class FSocket* Client)
{
	// Output captured diagnostic messages to debugger
	for (auto Iterator = Diagnostics.CreateIterator(); Iterator; ++Iterator)
	{
		if (Iterator->Value.Diagnostics.Num() == 0)
		{
			if (Iterator->Value.bHasEmittedAny || Iterator->Value.bIsCompiling)
				EmitDiagnostics(Iterator->Value, Client);

#if WITH_AS_DEBUGSERVER
			if (Client == nullptr && (DebugServer == nullptr || DebugServer->HasAnyClients()))
				Iterator.RemoveCurrent();
#else
			Iterator.RemoveCurrent();
#endif
		}
		else
		{
			EmitDiagnostics(Iterator->Value, Client);
			Iterator->Value.bHasEmittedAny = true;
		}
	}

	bDiagnosticsDirty = false;
}

void FAngelscriptManager::EmitDiagnostics(FDiagnostics& Diag, class FSocket* Client)
{
#if WITH_AS_DEBUGSERVER
	if (DebugServer == nullptr)
		return;

                                                                                              
    using namespace AngelscriptCoreExtensionPoints;
    if (Private::DebugAccess().Enabled.load(std::memory_order_acquire))
    {
        if (!IsInGameThread()) return;
        for (FSocket* Target : DebugServer->GetDebugClients())
        {
            if (Client && Client != Target) continue;
            FAngelscriptDiagnostics Message;
            TOptional<Private::FDebugReadScope> Read;
            for (const auto& Ms : Diag.Diagnostics)
            {
                auto View = DebugServer->DebugView(Target, EDebugMessageType::Diagnostics, EDebugAccessPhase::Read);
                View.Scope = Ms.DebugGeneration ? EDebugAccessScope::Script : EDebugAccessScope::Unknown;
                View.SourceIdentity = Diag.Filename;
                if (Ms.DebugGeneration) View.ModuleGenerationId = *Ms.DebugGeneration;
                if (!DebugServer->IsDebugIdentityLive(View) || !Private::DebugAccess().Allow(View)) continue;
                if (!Read.IsSet()) Read.Emplace(View);
                Read->Reads.Add(View);
                if (Message.Filename.IsEmpty()) Message.Filename = Diag.Filename;
                FAngelscriptDiagnostic New;
                New.Message = Ms.Message;
                New.Line = Ms.Row;
                New.Character = Ms.Column;
                New.bIsError = Ms.bIsError;
                New.bIsInfo = Ms.bIsInfo;
                Message.Diagnostics.Add(MoveTemp(New));
            }
            if (!Read.IsSet() && Diag.Diagnostics.IsEmpty())
            {
                auto Module = GetModuleByFilenameOrModuleName(Diag.Filename, TEXT(""));
                auto View = DebugServer->DebugView(Target, EDebugMessageType::Diagnostics, EDebugAccessPhase::Read);
                View.Scope = Module.IsValid() ? EDebugAccessScope::Script : EDebugAccessScope::Unknown;
                View.SourceIdentity = Diag.Filename;
                if (Module.IsValid()) View.ModuleGenerationId = { Module->ModuleName,
                    Private::GetModuleGeneration(static_cast<asCModule*>(Module->ScriptModule)) };
                if (DebugServer->IsDebugIdentityLive(View) && Private::DebugAccess().Allow(View))
                {
                    Read.Emplace(View);
                    Read->Reads.Add(View);
                    Message.Filename = Diag.Filename;
                }
            }
            if (Read.IsSet()) DebugServer->SendMessageToClient(Target, EDebugMessageType::Diagnostics, Message);
        }
        return;
    }
                                                                                            
	FAngelscriptDiagnostics Message;
	Message.Filename = Diag.Filename;
	for (auto& Ms : Diag.Diagnostics)
	{
		FAngelscriptDiagnostic New;
		New.Message = Ms.Message;
		New.Line = Ms.Row;
		New.Character = Ms.Column;
		New.bIsError = Ms.bIsError;
		New.bIsInfo = Ms.bIsInfo;
		Message.Diagnostics.Add(New);
	}

	if (Client == nullptr)
		DebugServer->SendMessageToAll(EDebugMessageType::Diagnostics, Message);
	else
		DebugServer->SendMessageToClient(Client, EDebugMessageType::Diagnostics, Message);
#endif
}

#if WITH_EDITOR
void FAngelscriptManager::CheckUsageRestrictions(const TArray<TSharedRef<struct FAngelscriptModuleDesc>>& Modules)
{
	// Figure out which modules have restrictions
	// We do this for both modules that are compiling right now, and modules that were previously compiled
	TMap<asCModule*, TSharedRef<FAngelscriptModuleDesc>> ModulesWithRestrictions;
	for (auto Module : Modules)
	{
		auto* ScriptModule = (asCModule*)Module->ScriptModule;
		if (ScriptModule == nullptr)
			return;
		if (Module->Code.Num() == 0)
			return;

		if (Module->UsageRestrictions.Num() != 0)
			ModulesWithRestrictions.Add(ScriptModule, Module);
	}

	for (auto ModuleElem : ActiveModules)
	{
		auto Module = ModuleElem.Value;
		auto* ScriptModule = (asCModule*)Module->ScriptModule;
		if (ScriptModule == nullptr)
			return;
		if (Module->Code.Num() == 0)
			return;

		if (Module->UsageRestrictions.Num() != 0)
			ModulesWithRestrictions.Add(ScriptModule, Module);
	}

	// Early out if we don't have any restrictions at all
	if (ModulesWithRestrictions.Num() == 0)
		return;

	// Check each module we're compiling if it violates any restrictions
	for (auto Module : Modules)
	{
		auto* ScriptModule = (asCModule*)Module->ScriptModule;
		if (ScriptModule == nullptr)
			return;
		if (Module->Code.Num() == 0)
			return;

		for (const auto& DependencyElement : ScriptModule->moduleDependencies)
		{
			const auto& DependencyInfo = DependencyElement.Value;
			asCModule* Dependency = DependencyElement.Key;

			auto* DependencyModuleDescPtr = ModulesWithRestrictions.Find(Dependency);
			if (DependencyModuleDescPtr == nullptr)
				continue;

			auto DependencyModuleDesc = *DependencyModuleDescPtr;
			bool bMatchesAllow = false;
			bool bMatchesDisallow = false;
			bool bHasAnyDisallow = false;

			for (auto& Restriction : DependencyModuleDesc->UsageRestrictions)
			{
				if (Restriction.bIsAllow)
				{
					if (Module->ModuleName.MatchesWildcard(Restriction.Pattern))
						bMatchesAllow = true;
				}
				else
				{
					bHasAnyDisallow = true;
					if (Module->ModuleName.MatchesWildcard(Restriction.Pattern))
						bMatchesDisallow = true;
				}
			}

			if (!bMatchesAllow && (bMatchesDisallow || !bHasAnyDisallow))
			{
				ScriptCompileError(
					Module, DependencyInfo.FirstLineNumber,
					FString::Printf(
						TEXT("Restricted usage of module %s within module %s is disallowed."),
						*DependencyModuleDesc->ModuleName,
						*Module->ModuleName
					)
				);
			}
		}
	}
}
#endif

void* FAngelscriptManager::GetCurrentFunctionUserDataPtr()
{
	auto* Function = (asCScriptFunction*)asGetActiveFunction();
	if (Function == nullptr)
		return nullptr;
	return Function->userData;
}

asITypeInfo* FAngelscriptManager::GetCurrentFunctionObjectType()
{
	auto* Function = (asCScriptFunction*)asGetActiveFunction();
	if (Function == nullptr)
		return nullptr;
	return Function->GetObjectType();
}

asCContext* FAngelscriptManager::GetCurrentScriptContext()
{
	return (asCContext*)asGetActiveContext();
}

int FAngelscriptManager::GetPreviousReturnInfo()
{
#if !UE_BUILD_SHIPPING
	auto* tld = asCThreadManager::GetLocalData();
	return tld->ReturnInfo;
#else
	return -1;
#endif
}

asCContext* FAngelscriptManager::GetPreviousScriptContext()
{
	auto* tld = asCThreadManager::GetLocalData();
	if (tld->activeContext != nullptr)
		return tld->activeContext;

	auto* Execution = tld->activeExecution;
	while (Execution != nullptr)
	{
		if (Execution->prevContext != nullptr)
			return Execution->prevContext;
		Execution = Execution->prevExecution;
	}

	return nullptr;
}

bool FAngelscriptManager::IsOutdated(asIScriptFunction* Function)
{
	// Outdated functions will have a null module set,
	// since the module has been discarded.
	return Function->GetModule() == nullptr;
}

void FAngelscriptManager::SetOutdated(asIScriptModule* OldModule)
{
}

TSharedPtr<FAngelscriptClassDesc> FAngelscriptManager::GetClass(const FString& ClassName, TSharedPtr<FAngelscriptModuleDesc>* FoundInModule)
{

#if AS_CAN_HOTRELOAD
	if (ActiveClassesByName.Num() != 0)
	{
		auto* FoundEntry = ActiveClassesByName.Find(ClassName);
		if (FoundEntry != nullptr)
		{
			if (FoundInModule != nullptr)
				*FoundInModule = FoundEntry->Key;
			return FoundEntry->Value;
		}
		else
		{
			return nullptr;
		}
	}
#endif

	for (auto ModulePair : ActiveModules)
	{
		auto Module = ModulePair.Value;
		for (auto Class : Module->Classes)
		{
                                                                                                                     
			if ((Class->ScriptType != nullptr || Class->Class != nullptr || Class->Struct != nullptr) && Class->GetTypeIdentity() == ClassName)
                                                                                                                   
			{
				if (FoundInModule != nullptr)
					*FoundInModule = Module;
				return Class;
			}
		}
	}

	if (FoundInModule != nullptr)
		*FoundInModule = nullptr;
	return nullptr;
}

TSharedPtr<FAngelscriptEnumDesc> FAngelscriptManager::GetEnum(const FString& EnumName, TSharedPtr<FAngelscriptModuleDesc>* FoundInModule)
{

#if AS_CAN_HOTRELOAD
	if (ActiveEnumsByName.Num() != 0)
	{
		auto* FoundEntry = ActiveEnumsByName.Find(EnumName);
		if (FoundEntry != nullptr)
		{
			if (FoundInModule != nullptr)
				*FoundInModule = FoundEntry->Key;
			return FoundEntry->Value;
		}
		else
		{
			return nullptr;
		}
	}
#endif

	for (auto ModulePair : ActiveModules)
	{
		auto Module = ModulePair.Value;
		for (auto EnumDesc : Module->Enums)
		{
                                                                                                                     
			if (EnumDesc->GetTypeIdentity() == EnumName)
                                                                                                                   
			{
				if (FoundInModule != nullptr)
					*FoundInModule = Module;
				return EnumDesc;
			}
		}
	}

	if (FoundInModule != nullptr)
		*FoundInModule = nullptr;
	return nullptr;
}

TSharedPtr<FAngelscriptDelegateDesc> FAngelscriptManager::GetDelegate(const FString& DelegateName, TSharedPtr<FAngelscriptModuleDesc>* FoundInModule)
{

#if AS_CAN_HOTRELOAD
	if (ActiveDelegatesByName.Num() != 0)
	{
		auto* FoundEntry = ActiveDelegatesByName.Find(DelegateName);
		if (FoundEntry != nullptr)
		{
			if (FoundInModule != nullptr)
				*FoundInModule = FoundEntry->Key;
			return FoundEntry->Value;
		}
		else
		{
			return nullptr;
		}
	}
#endif

	for (auto ModulePair : ActiveModules)
	{
		auto Module = ModulePair.Value;
		for (auto DelegateDesc : Module->Delegates)
		{
                                                                                                                     
			if (DelegateDesc->GetTypeIdentity() == DelegateName)
                                                                                                                   
			{
				if (FoundInModule != nullptr)
					*FoundInModule = Module;
				return DelegateDesc;
			}
		}
	}

	if (FoundInModule != nullptr)
		*FoundInModule = nullptr;
	return nullptr;
}

TSharedPtr<struct FAngelscriptModuleDesc> FAngelscriptManager::GetModuleContainingLiteralAsset(const FString& AssetName)
{
#if AS_CAN_HOTRELOAD
	auto* FoundEntry = ActiveLiteralAssetsByName.Find(AssetName);
	if (FoundEntry != nullptr)
		return *FoundEntry;
	else
		return nullptr;
#else
	return nullptr;
#endif
}

bool FAngelscriptFunctionDesc::SignatureMatches(TSharedPtr<FAngelscriptFunctionDesc> OtherFunction, bool bCheckNames) const
{
	if (ReturnType != OtherFunction->ReturnType)
		return false;
	
	return ParametersMatches(OtherFunction, bCheckNames);
}
bool FAngelscriptFunctionDesc::ParametersMatches(TSharedPtr<FAngelscriptFunctionDesc> OtherFunction, bool bCheckNames) const
{
	if (Arguments.Num() != OtherFunction->Arguments.Num())
		return false;

	for (int32 i = 0, ArgCount = Arguments.Num(); i < ArgCount; ++i)
	{
		if (!Arguments[i].IsDefinitionEquivalent(OtherFunction->Arguments[i]))
			return false;
		if (bCheckNames && Arguments[i].ArgumentName != OtherFunction->Arguments[i].ArgumentName)
			return false;
	}

	return true;
}

void FAngelscriptManager::Throw(const ANSICHAR* Exception)
{
	auto* tld = asCThreadManager::GetLocalData();
	if (tld->activeExecution != nullptr)
	{
		tld->activeExecution->bExceptionThrown = true;
		HandleExceptionFromJIT(Exception);
	}
	else if (tld->activeContext != nullptr)
	{
		tld->activeContext->SetException(Exception);
	}
}

void FAngelscriptManager::ScriptCompileError(const FString& AbsoluteFilename, const FDiagnostic& Diagnostic)
{
                                                                                                       
	if (AngelscriptCoreExtensionPoints::GCollectingReloadDiagnostics)
		AngelscriptCoreExtensionPoints::CaptureReloadDiagnostic(AbsoluteFilename, Diagnostic.Message,
			Diagnostic.Row, Diagnostic.Column, Diagnostic.bIsError, Diagnostic.bIsInfo);
                                                                                                     
	bDiagnosticsDirty = true;

	auto& FileDiagnostics = Diagnostics.FindOrAdd(AbsoluteFilename);
	FileDiagnostics.Filename = AbsoluteFilename;
	FileDiagnostics.Diagnostics.Add(Diagnostic);
                                                                                              
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire)
        && !FileDiagnostics.Diagnostics.Last().DebugGeneration)
        FileDiagnostics.Diagnostics.Last().DebugGeneration = DiagnosticGenerationForSource(AbsoluteFilename);
                                                                                            


	if (Diagnostic.bIsError)
	{
		UE_LOG(Angelscript, Error, TEXT("%s"), *Diagnostic.Message);
	}
	else
	{
		UE_LOG(Angelscript, Warning, TEXT("%s"), *Diagnostic.Message);
	}
}

void FAngelscriptManager::ScriptCompileError(TSharedPtr<FAngelscriptModuleDesc> Module, int32 LineNumber, const FString& Message, bool bIsError)
{
	FAngelscriptManager::FDiagnostic Diagnostic;
	Diagnostic.Message = Message;
	Diagnostic.Row = LineNumber;
	Diagnostic.Column = 1;
	Diagnostic.bIsError = bIsError;
	Diagnostic.bIsInfo = false;

                                                                                              
    if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
        Diagnostic.DebugGeneration = DiagnosticGeneration(*Module);
                                                                                            
	if (Module->Code.Num() != 0)
		ScriptCompileError(Module->Code[0].AbsoluteFilename, Diagnostic);
	else
		ScriptCompileError(Module->ModuleName, Diagnostic);
}

void FAngelscriptManager::ScriptCompileError(UClass* InsideClass, const FString& FunctionName, const FString& Message, bool bIsError)
{
                                                                                                                                        
	auto* ScriptTypePtr = GetAngelscriptClassScriptType(InsideClass);
                                                                                                                                      
	if (ScriptTypePtr == nullptr || ScriptTypePtr->GetModule() == nullptr)
	{
		ensureMsgf(false, TEXT("Not a script class."));
		return;
	}

	auto* ScriptModule = ScriptTypePtr->GetModule();
	TSharedPtr<FAngelscriptModuleDesc> ModuleDesc;
	for (auto Elem : ActiveModules)
	{
		if (Elem.Value->ScriptModule == ScriptModule)
		{
			ModuleDesc = Elem.Value;
			break;
		}
	}
	if (!ModuleDesc.IsValid())
	{
		ensureMsgf(false, TEXT("Could not find compiled module."));
		return;
	}

	int32 LineNumber = 1;
	auto ClassDesc = ModuleDesc->GetClass(ScriptTypePtr);
	if (ClassDesc.IsValid())
	{
		LineNumber = ClassDesc->LineNumber;

		if (FunctionName.Len() != 0)
		{
			auto MethodDesc = ClassDesc->GetMethod(FunctionName);
			if (!MethodDesc.IsValid())
				MethodDesc = ClassDesc->GetMethodByScriptName(FunctionName);
			if (MethodDesc.IsValid())
				LineNumber = MethodDesc->LineNumber;
		}
	}

	ScriptCompileError(ModuleDesc, LineNumber, Message, bIsError);
}

void LogAngelscriptError(asSMessageInfo* Message, void* DataPtr)
{
	static FString PreviousSection;
	static int32 PreviousType;

	auto& Manager = FAngelscriptManager::Get();
	if (Manager.bIgnoreCompileErrorDiagnostics)
		return;

	// Some compilation steps can happen on different threads, so we need to lock sending messages
	FScopeLock MessageLock(&Manager.CompilationLock);

	bool bPrintSection = false;
	if (Message->section)
	{
		if (PreviousSection != Message->section || PreviousType != Message->type)
		{
			PreviousSection = Message->section;
			PreviousType = Message->type;

			bPrintSection = true;
		}
	}

	FString ErrorMessage;
	if (Message->col || Message->row)
	{
		ErrorMessage = FString::Printf(TEXT("(%d:%d): %s"),
			Message->row, Message->col,
			ANSI_TO_TCHAR(Message->message)
		);
	}
	else
	{
		ErrorMessage = Message->message;
	}

	FString Section = ANSI_TO_TCHAR(Message->section);

	if (Message->type == asMSGTYPE_INFORMATION)
	{
		if (bPrintSection)
		{
			UE_LOG(Angelscript, Log, TEXT("%s:"), *Section);
		}
		UE_LOG(Angelscript, Log, TEXT(" %s"), *ErrorMessage);
	}
	else if (Message->type == asMSGTYPE_ERROR)
	{
		if (bPrintSection)
		{
			UE_LOG(Angelscript, Error, TEXT("%s:"), *Section);
		}
		UE_LOG(Angelscript, Error, TEXT(" %s"), *ErrorMessage);
	}
	else
	{
		if (bPrintSection)
		{
			UE_LOG(Angelscript, Warning, TEXT("%s:"), *Section);
		}
		UE_LOG(Angelscript, Warning, TEXT(" %s"), *ErrorMessage);
	}

	// Check if this message should be captured as a diagnostic
	auto* FileDiagnostics = Manager.Diagnostics.Find(Section);
	if (FileDiagnostics != nullptr)
	{
                                                                                                       
		if (AngelscriptCoreExtensionPoints::GCollectingReloadDiagnostics)
			AngelscriptCoreExtensionPoints::CaptureReloadDiagnostic(Section, ANSI_TO_TCHAR(Message->message),
				Message->row, Message->col, Message->type == asMSGTYPE_ERROR, Message->type == asMSGTYPE_INFORMATION);
                                                                                                     
		FileDiagnostics->Diagnostics.Add({ ANSI_TO_TCHAR(Message->message), Message->row, Message->col,
			Message->type == asMSGTYPE_ERROR, Message->type == asMSGTYPE_INFORMATION });
                                                                                              
        if (AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
            FileDiagnostics->Diagnostics.Last().DebugGeneration = DiagnosticGenerationForSource(Section);
                                                                                            
		Manager.bDiagnosticsDirty = true;
	}
}

void GetStackTrace(TArray<FString>& OutTrace)
{
	auto* tld = asCThreadManager::GetLocalData();
	asCContext* Context = nullptr;

	struct FStackFrameDescription
	{
		FString Frame;
		FString Module;
		UObject* ThisObject;
	};

	TArray<FStackFrameDescription, TInlineAllocator<16>> Stack;

	if (tld->activeExecution != nullptr)
	{
		FScriptExecution* Execution = tld->activeExecution;
		while (Execution != nullptr)
		{
#if AS_JIT_DEBUG_CALLSTACKS
			auto* DebugStack = (FScopeJITDebugCallstack*)Execution->debugCallStack;
			while (DebugStack != nullptr)
			{
				auto* ThisObject = (UObject*)DebugStack->ThisObject;

				Stack.Add({
					FString::Printf(TEXT("  %s | Line %d"),
									ANSI_TO_TCHAR(DebugStack->FunctionName),
									DebugStack->LineNumber),
					ANSI_TO_TCHAR(DebugStack->Filename),
					ThisObject
				});

				DebugStack = DebugStack->PrevFrame;
			}
#endif

			Context = Execution->prevContext;
			Execution = Execution->prevExecution;
		}
	}
	else
	{
		Context = tld->activeContext;
		if (Context == nullptr)
		{
			OutTrace.Add(TEXT("No Angelscript Context"));
			return;
		}
	}

	if (Context != nullptr)
	{
		int32 FrameCount = FMath::Min((int32)Context->GetCallstackSize(), 64);
		for (int32 i = 0; i < FrameCount; ++i)
		{
			asIScriptFunction* ScriptFunction = Context->GetFunction(i);
			if (ScriptFunction != nullptr)
			{
				int32 Line, Column;
				Line = Context->GetLineNumber(i, &Column, nullptr);

				FStackFrameDescription& Desc = Stack.Emplace_GetRef();
				Desc.Frame = FString::Printf(TEXT("  %s | Line %d | Col %d"),
					ANSI_TO_TCHAR(ScriptFunction->GetDeclaration(true, false, false, true)),
					Line, Column);
				Desc.Module = ANSI_TO_TCHAR(ScriptFunction->GetModuleName());
				Desc.ThisObject = nullptr;

				int ThisTypeId = Context->GetThisTypeId(i);
				if (ThisTypeId != 0)
				{
					auto* ThisType = Context->GetEngine()->GetTypeInfoById(ThisTypeId);
					if (ThisType != nullptr && (ThisType->GetFlags() & asOBJ_REF) != 0)
					{
						// All ref objects are UObjects
						UObject* ThisPtr = (UObject*)Context->GetThisPointer(i);
						Desc.ThisObject = ThisPtr;
					};
				}
			}
		}
	}

	AActor* PreviousThisActor = nullptr;
	OutTrace.Reserve(Stack.Num());

	for (int32 i = Stack.Num() - 1; i >= 0; --i)
	{
		// All ref objects are UObjects
		UObject* ThisPtr = Stack[i].ThisObject;
		AActor* ThisActor = nullptr;

		// Find the actor that contains the object we're in
		while (ThisPtr != nullptr)
		{
			if (Cast<UPackage>(ThisPtr) != nullptr)
			{
				break;
			}
			if (Cast<AActor>(ThisPtr) != nullptr)
			{
				ThisActor = CastChecked<AActor>(ThisPtr);
				break;
			}

			ThisPtr = ThisPtr->GetOuter();
		}

		// Display the found actor unless we already displayed it earlier
		if (ThisActor != nullptr && ThisActor != PreviousThisActor)
		{
			FString OuterStr;
			if (auto* InLevel = ThisActor->GetLevel())
			{
				if (auto* LevelWorld = InLevel->GetOuter())
				{
					OuterStr = FString::Printf(TEXT(" in %s"), *LevelWorld->GetName());
				}
			}

#if WITH_EDITOR
			OutTrace.Insert(FString::Printf(TEXT("    (Actor: %s (Label: %s)%s)"),
				*ThisActor->GetName(), *ThisActor->GetActorLabel(), *OuterStr), 0);
#else
			OutTrace.Insert(FString::Printf(TEXT("    (Actor: %s%s)"),
				*ThisActor->GetName(), *OuterStr), 0);
#endif
			PreviousThisActor = ThisActor;
		}

		OutTrace.Insert(MoveTemp(Stack[i].Frame), 0);

		// Show the module name on top of the stack
		if (i == 0)
			OutTrace.Insert(MoveTemp(Stack[i].Module), 0);
	}
}

void LogScriptStack()
{
	TArray<FString> Trace;
	GetStackTrace(Trace);

	for (FString& Line : Trace)
		UE_LOG(Angelscript, Warning, TEXT("%s"),*Line);
}

FString GetScriptStack()
{
	TArray<FString> Trace;
	GetStackTrace(Trace);
	return FString::Join(Trace, TEXT("\n"));
}

void LogAngelscriptException(const ANSICHAR* ExceptionString)
{
#if WITH_AS_DEBUGSERVER
	if (FAngelscriptManager::Get().IsEvaluatingDebuggerWatch())
		return;
#endif

	TGuardValue<bool> LineReentry(GAngelscriptLineReentry, true);

	if (ExceptionString == nullptr)
		ExceptionString = "NO EXCEPTION";

	UE_LOG(Angelscript, Error, TEXT("%s"), ANSI_TO_TCHAR(ExceptionString));

	TArray<FString> Trace;
	GetStackTrace(Trace);

	for (FString& Line : Trace)
		UE_LOG(Angelscript, Error, TEXT("%s"),*Line);

	// Print angelscript exceptions on screen
	if (GEngine != nullptr && IsInGameThread())
	{
		UKismetSystemLibrary::PrintString(
			FAngelscriptManager::CurrentWorldContext,
			FString::Printf(
				TEXT("Angelscript Exception: %s\n%s"),
				ANSI_TO_TCHAR(ExceptionString),
				Trace.Num() >= 2 ? *Trace[1] : TEXT("")),
			true, false,
			FLinearColor::Red, 30.f);
	}

	// If we are in the middle of a hotreload or compilation step, show the exception as a compile error as well
	// This happens if an exception occurs within a default statement when creating a CDO, for example
	if (FAngelscriptManager::Get().bIsCompilingModules)
	{
		asCContext* Context = (asCContext*)asGetActiveContext();
		if (Context != nullptr)
		{
			int32 FrameCount = FMath::Min((int32)Context->GetCallstackSize(), 64);
			int LineNumber = 0;
			int ColumnNumber = 0;
			const char* SectionName = nullptr;
			for (int32 i = 0; i < FrameCount; ++i)
			{
				asCScriptFunction* FrameFunction = (asCScriptFunction*)Context->GetFunction(i);
				if (FrameFunction != nullptr && FrameFunction->module != nullptr)
				{
					LineNumber = Context->GetLineNumber(i, &ColumnNumber, &SectionName);
					break;
				}
			}

			if (SectionName != nullptr)
			{
				FAngelscriptManager& Manager = FAngelscriptManager::Get();

				FAngelscriptManager::FDiagnostic Diagnostic;
				Diagnostic.Message = ANSI_TO_TCHAR(ExceptionString);
				Diagnostic.Row = LineNumber;
				Diagnostic.Column = ColumnNumber;
				Diagnostic.bIsError = true;
				Diagnostic.bIsInfo = false;

				Manager.ScriptCompileError(ANSI_TO_TCHAR(SectionName), Diagnostic);
			}
		}
	}

#if !WITH_EDITOR && WITH_ANGELSCRIPT_HAZE
#if !DO_CHECK && UE_BUILD_TEST
	// In test builds we still want to show an error for the first exception
	static TSet<FString> ShownStacks;
	if (Trace.Num() >= 2 && !ShownStacks.Contains(Trace[1]))
	{
		ShownStacks.Add(Trace[1]);

		FText Title = FText::FromString(TEXT("Angelscript Exception"));
		FString Message;
		Message += FString::Printf(TEXT("Angelscript Exception: %s\n"), ANSI_TO_TCHAR(ExceptionString));
		Message += TEXT("\n\n");
		Message += FAngelscriptManager::FormatAngelscriptCallstack();
		Message += TEXT("\n\nFurther exceptions on this line will not show popups.");
		
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message), Title);
	}
#else
	// In cooked, the first angelscript exception is a devEnsure,
	// that way we can see them more easily.
	devEnsure(false, TEXT("Angelscript Exception:\n\n%s"), ANSI_TO_TCHAR(ExceptionString));
#endif
#endif
}

void LogAngelscriptException(asIScriptContext* Context)
{
	const ANSICHAR* ExceptionString = Context->GetExceptionString();
	LogAngelscriptException(ExceptionString);

#if WITH_AS_DEBUGSERVER
	if (IsInGameThread())
	{
		if (auto* DebugServer = FAngelscriptManager::Get().DebugServer)
			DebugServer->ProcessException(Context);
	}
#endif
}

void FAngelscriptManager::HandleExceptionFromJIT(const ANSICHAR* ExceptionString)
{
	LogAngelscriptException(ExceptionString);
}

void FAngelscriptManager::TraceError(const ANSICHAR* Error)
{
	UE_LOG(Angelscript, Error, TEXT("%s"), ANSI_TO_TCHAR(Error));

	TArray<FString> Trace;
	GetStackTrace(Trace);

	for (FString& Line : Trace)
		UE_LOG(Angelscript, Error, TEXT("%s"),*Line);
}

FAngelscriptManager::FAngelscriptDebugStack& GetStack(asIScriptContext* Context)
{
	asCContext* Ctx = (asCContext*)Context;
	if (Ctx->DebugFramePtr == nullptr)
		Ctx->DebugFramePtr = new FAngelscriptManager::FAngelscriptDebugStack;
	return *(FAngelscriptManager::FAngelscriptDebugStack*)Ctx->DebugFramePtr;
}

FAngelscriptManager::FAngelscriptDebugFrame::~FAngelscriptDebugFrame()
{
}

void FAngelscriptManager::UpdateLineCallbackState()
{
	bool bEverRunLineCallback = false;
	bool bAlwaysRunLineCallback = false;

#if WITH_AS_DEBUGSERVER
	if (DebugServer != nullptr)
	{
		if (DebugServer->bIsDebugging)
			bEverRunLineCallback = true;
		if (DebugServer->DataBreakpoints.Num() != 0)
			bEverRunLineCallback = true;
		if (DebugServer->bBreakNextScriptLine)
			bAlwaysRunLineCallback = true;
	}
#endif

#if WITH_AS_COVERAGE
	if (CodeCoverage != nullptr)
	{
		bEverRunLineCallback = true;
		bAlwaysRunLineCallback = true;
	}
#endif

#if AS_DEBUG_GANGELSCRIPTSTACK
	bEverRunLineCallback = true;
	bAlwaysRunLineCallback = true;
#endif

	asCContext::CanEverRunLineCallback = bEverRunLineCallback;
	asCContext::ShouldAlwaysRunLineCallback = bAlwaysRunLineCallback;
}

void AngelscriptLineCallback(asCContext* Context)
{
	// Only do this for things running on the game thread
	if (!IsInGameThread())
		return;

	// Guard for reentry on this function. Script called
	// inside of a line callback is not considered for line callbacks.
	if (GAngelscriptLineReentry)
		return;
	GAngelscriptLineReentry = true;

	FAngelscriptManager& AngelscriptManager = FAngelscriptManager::Get();

#if AS_DEBUG_GANGELSCRIPTSTACK
	auto& Stack = GetStack(Context);
	GAngelscriptStack = &Stack;

	int32 StackSize = Context->GetCallstackSize();
	if (StackSize != Stack.Frames.Num()
		|| (StackSize != 0 && Stack.Frames[0].ScriptFunction != Context->GetFunction(0)))
	{
		Stack.Frames.SetNum(StackSize, EAllowShrinking::No);

		for (int32 i = 0; i < StackSize; ++i)
		{
			auto& Frame = Stack.Frames[i];
			auto* ScriptFunction = Context->GetFunction(i);
			if (ScriptFunction == Frame.ScriptFunction)
				continue;

			Frame.ScriptFunction = Context->GetFunction(i);
			Frame.LineNumber = Context->GetLineNumber(i, nullptr, &Frame.File);

			if (Frame.ScriptFunction != nullptr)
			{
				Frame.Function = Frame.ScriptFunction->GetName();
				auto* ScriptClass = Frame.ScriptFunction->GetObjectType();
				Frame.Class = ScriptClass ? ScriptClass->GetName() : nullptr;
			}
			else
			{
				Frame.Function = nullptr;
				Frame.Class = nullptr;
			}

			Frame.This = (UObject*)Context->GetThisPointer(i);
		}
	}
	else if(StackSize != 0)
	{
		auto& Frame = Stack.Frames[0];
		Frame.LineNumber = Context->GetLineNumber(0, nullptr, nullptr);
	}
#endif

#if WITH_AS_DEBUGSERVER
	if (auto* DebugServer = AngelscriptManager.DebugServer)
		DebugServer->ProcessScriptLine(Context);
#endif

#if WITH_AS_COVERAGE
	if (AngelscriptManager.CodeCoverage != nullptr)
	{
		int Column;
		int Line = Context->GetLineNumber(0, &Column, nullptr);
		asIScriptFunction* CurrentFunction = Context->GetFunction(0);
		FString ModuleName = ANSI_TO_TCHAR(CurrentFunction->GetModuleName());
		TSharedPtr<struct FAngelscriptModuleDesc> Module = AngelscriptManager.GetModule(ModuleName);
		if (Module != nullptr)
		{
			AngelscriptManager.CodeCoverage->HitLine(*Module, Line);
		}
	}
#endif

	GAngelscriptLineReentry = false;
}

void AngelscriptStackPopCallback(asCContext* Context, void* OldStackFrameStart, void* OldStackFrameEnd)
{
#if WITH_AS_DEBUGSERVER
	FAngelscriptManager& AngelscriptManager = FAngelscriptManager::Get();
	if (auto* DebugServer = AngelscriptManager.DebugServer)
		DebugServer->ProcessScriptStackPop(Context, OldStackFrameStart, OldStackFrameEnd);
#endif
}

void AngelscriptLoopDetectionCallback(asCContext* Context)
{
	float MaximumScriptExecutionTime = UAngelscriptSettings::Get().EditorMaximumScriptExecutionTime;
	if (MaximumScriptExecutionTime > 0)
	{
		if (Context->m_loopDetectionExclusionCounter != 0)
			return;

		// Loop detection triggers every 100,000 executed lines of script code or so,
		// and should kill script functions that run for too long.
		// Note that loop detection won't happen in release builds.
		double CurrentTime = FPlatformTime::Seconds();
		if (Context->m_loopDetectionTimer == -1.0)
		{
			// No time has been established for this context yet, so set it and see if we time out later
			Context->m_loopDetectionTimer = CurrentTime;
			return;
		}

		if (Context->m_loopDetectionTimer < CurrentTime - MaximumScriptExecutionTime)
		{
			Context->SetException("Script function took too long to execute. Potentially an infinite loop? (timeout controlled by EditorMaximumScriptExecutionTime setting)");
			return;
		}
	}
}


#if WITH_EDITOR
FAngelscriptExcludeScopeFromLoopTimeout::FAngelscriptExcludeScopeFromLoopTimeout()
{
	Context = (asCContext*)asGetActiveContext();
	if (Context != nullptr)
	{
		Context->m_loopDetectionExclusionCounter += 1;
		StartTime = FPlatformTime::Seconds();
	}
}

FAngelscriptExcludeScopeFromLoopTimeout::~FAngelscriptExcludeScopeFromLoopTimeout()
{
	if (Context != nullptr)
	{
		Context->m_loopDetectionExclusionCounter -= 1;

		// If the scope took 1 second we remove 1 second from the timeout
		if (Context->m_loopDetectionExclusionCounter == 0 && Context->m_loopDetectionTimer != -1.0)
		{
			double NowTime = FPlatformTime::Seconds();
			Context->m_loopDetectionTimer = FMath::Min(Context->m_loopDetectionTimer + (NowTime - StartTime), NowTime);
		}
	}
}
#endif

TArray<FString> FAngelscriptManager::GetAngelscriptCallstack()
{
	TArray<FString> Trace;
	GetStackTrace(Trace);
	return Trace;
}

FString FAngelscriptManager::FormatAngelscriptCallstack()
{
	return GetScriptStack();
}

FString FAngelscriptManager::GetAngelscriptExecutionPosition()
{
	auto* tld = asCThreadManager::GetLocalData();
	if (tld->activeExecution != nullptr)
	{
#if AS_JIT_DEBUG_CALLSTACKS
		auto* DebugStack = (FScopeJITDebugCallstack*)tld->activeExecution->debugCallStack;
		if (DebugStack == nullptr)
			return TEXT("");

		return FString::Printf(TEXT("%s::%d"),
			ANSI_TO_TCHAR(DebugStack->Filename),
			DebugStack->LineNumber);
#else
		return TEXT("");
#endif
	}
	else
	{
		auto* Context = asGetActiveContext();
		if (Context == nullptr)
			return TEXT("");

		if (Context->GetCallstackSize() == 0)
			return TEXT("");

		const char* Filename;
		int32 LineNumber = Context->GetLineNumber(0, nullptr, &Filename);

		return FString::Printf(TEXT("%s::%d"), ANSI_TO_TCHAR(Filename), LineNumber);
	}
}

void FAngelscriptManager::GetAngelscriptExecutionFileAndLine(FString& OutFilename, int& OutLineNumber)
{
	auto* tld = asCThreadManager::GetLocalData();
	if (tld->activeExecution != nullptr)
	{
#if AS_JIT_DEBUG_CALLSTACKS
		auto* DebugStack = (FScopeJITDebugCallstack*)tld->activeExecution->debugCallStack;
		if (DebugStack == nullptr)
		{
			OutFilename = ANSI_TO_TCHAR(DebugStack->Filename);
			OutLineNumber = DebugStack->LineNumber;
			return;
		}
#endif

		OutFilename = TEXT("");
		OutLineNumber = -1;
	}
	else
	{
		auto* Context = asGetActiveContext();
		if (Context == nullptr)
			return;

		if (Context->GetCallstackSize() == 0)
			return;

		const char* Filename;
		int32 LineNumber = Context->GetLineNumber(0, nullptr, &Filename);

		OutFilename = ANSI_TO_TCHAR(Filename);
		OutLineNumber = LineNumber;
	}
}

UObject* FAngelscriptManager::GetAngelscriptExecutionThisObject(int32 StackFrame)
{
	auto* Context = asGetActiveContext();
	if (Context == nullptr)
		return nullptr;

	void* ThisPtr = Context->GetThisPointer(StackFrame);
	if (ThisPtr != nullptr)
	{
		asITypeInfo* ThisType = Context->GetEngine()->GetTypeInfoById(Context->GetThisTypeId(StackFrame));
		if (ThisType != nullptr && (ThisType->GetFlags() & asOBJ_REF) != 0)
		{
			return (UObject*)ThisPtr;
		}
	}
	return nullptr;
}

bool FAngelscriptManager::TryBreakpointAngelscriptDebugging(const TCHAR* Message)
{
                                                                                              
    if (!IsInGameThread() && AngelscriptCoreExtensionPoints::Private::DebugAccess().Enabled.load(std::memory_order_acquire))
    {
        AngelscriptCoreExtensionPoints::FDebugAccessView View;
        if (auto* Read = AngelscriptCoreExtensionPoints::Private::CurrentDebugRead()) View = Read->View;
        (void)AngelscriptCoreExtensionPoints::Private::DebugAccess().Allow(View);
        return false;
    }
                                                                                            
#if WITH_AS_DEBUGSERVER
	auto& Manager = FAngelscriptManager::Get();
	if (Manager.DebugServer == nullptr)
		return false;
	if (!Manager.DebugServer->bIsDebugging)
		return false;
	if (Manager.DebugServer->bIsPaused)
		return false;

	auto* Context = asGetActiveContext();
	if (Context == nullptr)
		return false;

                                                                                              
    if (!Manager.DebugServer->HasDebugStopReaders(Context->GetFunction(0))) return false;
                                                                                            
	FStoppedMessage StopMessage;
	if (Message != nullptr)
	{
		StopMessage.Reason = TEXT("exception");
		StopMessage.Text = Message;
	}
	else
	{
		StopMessage.Reason = TEXT("breakpoint");
	}

	Manager.DebugServer->PauseExecution(&StopMessage);
	return true;
#else
	return false;
#endif
}


UStruct* FAngelscriptManager::GetUnrealStructFromAngelscriptTypeId(int TypeId)
{
	auto* TypeInfo = (asCTypeInfo*)Engine->GetTypeInfoById(TypeId);
	if (TypeInfo == nullptr)
		return nullptr;
	if (TypeInfo->GetSubTypeCount() != 0)
		return nullptr;
	void* UserData = (void*)TypeInfo->plainUserData;
	if (UserData == FAngelscriptType::TAG_UserData_Delegate)
		return nullptr;
	if (UserData == FAngelscriptType::TAG_UserData_Multicast_Delegate)
		return nullptr;
	if ((TypeInfo->flags & asOBJ_ENUM) != 0)
		return nullptr;
	return (UStruct*)UserData;
}

UEnum* FAngelscriptManager::GetUnrealEnumFromAngelscriptTypeId(int TypeId)
{
	auto* TypeInfo = (asCTypeInfo*)Engine->GetTypeInfoById(TypeId);
	if (TypeInfo == nullptr)
		return nullptr;
	if ((TypeInfo->flags & asOBJ_ENUM) == 0)
		return nullptr;
	return (UEnum*)TypeInfo->plainUserData;
}

#if AS_PRINT_STATS
FAngelscriptScopeTimer::FAngelscriptScopeTimer(const TCHAR* InName)
	: StartTime(FPlatformTime::Seconds())
	, Name(InName)
{
}

FAngelscriptScopeTimer::~FAngelscriptScopeTimer()
{
	double EndTime = FPlatformTime::Seconds();
	OutputTime(*Name, EndTime - StartTime);
}

void FAngelscriptScopeTimer::OutputTime(const TCHAR* Name, double Time)
{
	UE_LOG(Angelscript, Log, TEXT("%s took %.3f ms"), Name, Time * 1000);
}
#endif
#if AS_PRINT_STATS && AS_PRECOMPILED_STATS
FAngelscriptScopeTotalTimer::FAngelscriptScopeTotalTimer(double& TotalTime)
	: Timer(&TotalTime)
	, StartTime(FPlatformTime::Seconds())
{
}

FAngelscriptScopeTotalTimer::~FAngelscriptScopeTotalTimer()
{
	double EndTime = FPlatformTime::Seconds();
	*Timer += (EndTime - StartTime);
}
#endif

// Copied from FPaths::MakePathRelativeTo, but with a case-insensitive equals
bool MakePathRelativeTo_IgnoreCase( FString& InPath, const TCHAR* InRelativeTo )
{
	FString Target = FPaths::ConvertRelativePathToFull(InPath);
	FString Source = FPaths::ConvertRelativePathToFull(InRelativeTo);
	
	Source = FPaths::GetPath(Source);
	Source.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);
	Target.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);

	TArray<FString> TargetArray;
	Target.ParseIntoArray(TargetArray, TEXT("/"), true);
	TArray<FString> SourceArray;
	Source.ParseIntoArray(SourceArray, TEXT("/"), true);

	if (TargetArray.Num() && SourceArray.Num())
	{
		// Check for being on different drives
		if ((TargetArray[0][1] == TEXT(':')) && (SourceArray[0][1] == TEXT(':')))
		{
			if (FChar::ToUpper(TargetArray[0][0]) != FChar::ToUpper(SourceArray[0][0]))
			{
				// The Target and Source are on different drives... No relative path available.
				return false;
			}
		}
	}

	while (TargetArray.Num() && SourceArray.Num() && TargetArray[0].Equals(SourceArray[0], ESearchCase::IgnoreCase))
	{
		TargetArray.RemoveAt(0);
		SourceArray.RemoveAt(0);
	}
	FString Result;
	for (int32 Index = 0; Index < SourceArray.Num(); Index++)
	{
		Result += TEXT("../");
	}
	for (int32 Index = 0; Index < TargetArray.Num(); Index++)
	{
		Result += TargetArray[Index];
		if (Index + 1 < TargetArray.Num())
		{
			Result += TEXT("/");
		}
	}
	
	InPath = Result;
	return true;
}

double asStringScanDouble(const char *string)
{
	return FCStringAnsi::Atod(string);
}

float asStringScanFloat(const char *string)
{
	return FCStringAnsi::Atof(string);
}

static bool asStringEquals(const asCString& ASString, const FString& UnrealString)
{
	int32 Length = UnrealString.Len();
	if (Length != ASString.GetLength())
		return false;

	const auto* APtr = ASString.AddressOf();
	const auto* BPtr = *UnrealString;

	for (int32 i = 0; i < Length; ++i)
	{
		if (APtr[i] != BPtr[i])
			return false;
	}

	return true;
}

TSharedPtr<FAngelscriptPropertyDesc> FAngelscriptClassDesc::GetProperty(asCString& PropName)
{
	int32 Length = PropName.GetLength();
	for (auto PropDesc : Properties)
	{
		if (asStringEquals(PropName, PropDesc->PropertyName))
			return PropDesc;
	}

	return nullptr;
}

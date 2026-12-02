// SPDX-License-Identifier: MPL-2.0
// Copyright Cuviss Studio.
// GetMacAddress is deprecated by the engine.

#include "Runtime/Launch/Resources/Version.h"
#include "CoreMinimal.h"
#include "AngelscriptBinds.h"
#include "AngelscriptDocs.h"

AS_FORCE_LINK FAngelscriptBinds::FBind Bind_FPlatformMisc_Addon((int32)FAngelscriptBinds::EOrder::Late + 101, []
{
	FAngelscriptBinds::FNamespace ns("FPlatformMisc");

PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FAngelscriptBinds::BindGlobalFunction("TArray<uint8> GetMacAddress()", &FPlatformMisc::GetMacAddress);
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	FAngelscriptBinds::BindGlobalFunction("bool Is64bitOperatingSystem()", &FPlatformMisc::Is64bitOperatingSystem);

	FAngelscriptBinds::BindGlobalFunction("void CreateGuid(FGuid& Result)", &FPlatformMisc::CreateGuid);

	FAngelscriptBinds::BindGlobalFunction("int32 NumberOfCores()", &FPlatformMisc::NumberOfCores);

	FAngelscriptBinds::BindGlobalFunction("int32 NumberOfCoresIncludingHyperthreads()", &FPlatformMisc::NumberOfCoresIncludingHyperthreads);
	FAngelscriptBinds::BindGlobalFunction("int32 NumberOfWorkerThreadsToSpawn()", &FPlatformMisc::NumberOfWorkerThreadsToSpawn);

	FAngelscriptBinds::BindGlobalFunction("FString GetDefaultLanguage()", &FPlatformMisc::GetDefaultLanguage);
	FAngelscriptBinds::BindGlobalFunction("FString GetDefaultLocale()", &FPlatformMisc::GetDefaultLocale);

// SOLOAS-COMPAT-BEGIN(<5.5) UE 5.4 does not export IsWine [test: Editor build]
#if PLATFORM_WINDOWS && (ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5))
	FAngelscriptBinds::BindGlobalFunction("bool IsWine()", &FPlatformMisc::IsWine);
	SCRIPT_BIND_DOCUMENTATION("Determines if we are running under Wine rather than a real version of Windows\n"
		"@return	Returns true if the current runtime environment is Wine")
#endif
// SOLOAS-COMPAT-END

// SOLOAS-COMPAT-BEGIN(<5.6) Older engines do not expose these platform APIs [test: Editor build]
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6)
#if PLATFORM_WINDOWS
	FAngelscriptBinds::BindGlobalFunction("bool SupportsWindows11()", &FPlatformMisc::SupportsWindows11);
	SCRIPT_BIND_DOCUMENTATION("Checks whether this device has the required hardware and software capabilities required to run Windows 11.\n@return True if the Windows 11 min spec is met.")

#endif

	FAngelscriptBinds::BindGlobalFunction("FString GetHostArchitecture()", &FPlatformMisc::GetHostArchitecture);
	SCRIPT_BIND_DOCUMENTATION("@return architecture of the host machine (x64, arm64)")
#endif
// SOLOAS-COMPAT-END

	FAngelscriptBinds::BindGlobalFunction("bool IsRunningOnBattery()", &FPlatformMisc::IsRunningOnBattery);
	SCRIPT_BIND_DOCUMENTATION("Returns whether the platform is running on battery power or not. For Windows laptops this is true regardless of charging state.")
	FAngelscriptBinds::BindGlobalFunction("int GetBatteryLevel()", &FPlatformMisc::GetBatteryLevel);
	SCRIPT_BIND_DOCUMENTATION("Returns the current battery level between 0 and 100, or -1 if a battery is not present or if the current battery level cannot be retrieved.")
// SOLOAS-COMPAT-BEGIN(<5.6) Older engines do not expose the battery saver API [test: Editor build]
#if PLATFORM_WINDOWS && (ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6))
	FAngelscriptBinds::BindGlobalFunction("bool IsUsingBatterySaver()", &FPlatformMisc::IsUsingBatterySaver);
	SCRIPT_BIND_DOCUMENTATION("Returns whether the platform is currently running with battery saver enabled.")
#endif
// SOLOAS-COMPAT-END

	FAngelscriptBinds::BindGlobalFunction("FText GetFileManagerName()", &FPlatformMisc::GetFileManagerName);
	SCRIPT_BIND_DOCUMENTATION("Get the name of the platform specific file manager (Explorer)")

	FAngelscriptBinds::BindGlobalFunction("bool HasActiveWiFiConnection()", &FPlatformMisc::HasActiveWiFiConnection);
	SCRIPT_BIND_DOCUMENTATION("Returns whether WiFi connection is currently active")

	FAngelscriptBinds::BindGlobalFunction("FString GetOperatingSystemId()", &FPlatformMisc::GetOperatingSystemId);
	SCRIPT_BIND_DOCUMENTATION("Gets a globally unique ID the represents a particular operating system install.")

	FAngelscriptBinds::BindGlobalFunction("int32 GetMaxRefreshRate()", &FPlatformMisc::GetMaxRefreshRate);
});

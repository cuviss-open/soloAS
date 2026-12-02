@echo off
@REM SPDX-License-Identifier: MPL-2.0
setlocal
if "%~1"=="" goto :missing_host_argument
if "%~2"=="" goto :missing_host_argument
if not exist "%~1" (
  echo AngelscriptAutoBind build host: EngineDir does not exist 1>&2
  exit /b 2
)
if not exist "%~2" (
  echo AngelscriptAutoBind build host: HostDir does not exist 1>&2
  exit /b 2
)
goto :arguments_ready
:missing_host_argument
echo AngelscriptAutoBind build host: EngineDir and HostDir are required 1>&2
exit /b 2
:arguments_ready
set "ENGINE_DIR=%~1"
set "HOST_DIR=%~2"
if not "%HOST_DIR:~-1%"=="\" set "HOST_DIR=%HOST_DIR%\"
shift
shift
set "PLUGIN_DIR=%~2"
shift
shift
set "PROJECT_FILE=%~2"
shift
shift
set "TARGET=%~2"
shift
shift
if /I not "%~1"=="-TargetType" goto :invalid_target_type_argument
set "TARGET_TYPE=%~2"
shift
shift
set "PLATFORM=%~2"
shift
shift
set "CONFIGURATION=%~2"
shift
shift
set "OUTPUT_ROOT=%~2"
rem Use the same bundled SDK as the selected engine, never a system fallback.
set "UE_USE_SYSTEM_DOTNET="
set "UE_DOTNET_VERSION="
call "%ENGINE_DIR%\Build\BatchFiles\GetDotnetPath.bat"
if errorlevel 1 exit /b %errorlevel%
set "DOTNET=%UE_DOTNET_DIR%\dotnet.exe"
if not exist "%DOTNET%" (
  echo AngelscriptAutoBind build host: bundled dotnet was not found below EngineDir 1>&2
  exit /b 1
)
for /f "delims=" %%V in ('"%DOTNET%" --version') do set "DOTNET_VERSION=%%V"
set "HOST_FRAMEWORK="
if "%DOTNET_VERSION:~0,2%"=="8." set "HOST_FRAMEWORK=net8.0"
if "%DOTNET_VERSION:~0,3%"=="10." set "HOST_FRAMEWORK=net10.0"
if not defined HOST_FRAMEWORK (
  echo AngelscriptAutoBind build host: unsupported bundled SDK %DOTNET_VERSION% 1>&2
  exit /b 1
)
set "HOST_OUTPUT=%OUTPUT_ROOT%\BuildHost\%TARGET%\%PLATFORM%\%CONFIGURATION%"
"%DOTNET%" restore "%HOST_DIR%AutoBindBuildTool.csproj" -p:TargetFramework=%HOST_FRAMEWORK% -p:Configuration=Release -p:Platform=AnyCPU --configfile "%HOST_DIR%NuGet.Config" --ignore-failed-sources --nologo
if errorlevel 1 exit /b %errorlevel%
"%DOTNET%" build "%HOST_DIR%AutoBindBuildTool.csproj" -p:TargetFramework=%HOST_FRAMEWORK% -p:Configuration=Release -p:Platform=AnyCPU --no-restore --nologo -o "%HOST_OUTPUT%"
if errorlevel 1 exit /b %errorlevel%
"%DOTNET%" "%HOST_OUTPUT%\AutoBindBuildTool.dll" -EngineDir "%ENGINE_DIR%" -PluginDir "%PLUGIN_DIR%" -ProjectFile "%PROJECT_FILE%" -Target "%TARGET%" -TargetType "%TARGET_TYPE%" -Platform "%PLATFORM%" -Configuration "%CONFIGURATION%" -OutputRoot "%OUTPUT_ROOT%"
exit /b %errorlevel%

:invalid_target_type_argument
echo AngelscriptAutoBind build host: -TargetType must follow -Target 1>&2
exit /b 2

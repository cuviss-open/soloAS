# SPDX-License-Identifier: MPL-2.0
# Copyright Cuviss Studio. All Rights Reserved.
param(
    [Parameter(Mandatory=$true)][string]$IncludeDir,
    [Parameter(Mandatory=$true)][string]$OutputDir
)
$ErrorActionPreference='Stop'
$VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$VSPaths = @(& $VsWhere -latest -products '*' -property installationPath)
if ($LASTEXITCODE -ne 0 -or !$VSPaths.Count) { throw 'Visual Studio installation not found' }
$VS = $VSPaths[0].Trim()
if (!$VS) { throw 'Visual Studio installation not found' }
$LLVM=Join-Path $VS 'VC/Tools/Llvm/x64'
$Dll=Join-Path $LLVM 'bin/libclang.dll'
if ((Get-Item -LiteralPath $Dll).VersionInfo.ProductVersion -notmatch '^19\.1\.5\b') { throw 'libclang 19.1.5 is required' }
if (!(Test-Path -LiteralPath (Join-Path $IncludeDir 'clang-c/Index.h') -PathType Leaf)) { throw 'LLVM 19.1.5 headers not found' }
Import-Module (Join-Path $VS 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $VS -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
$Source=Join-Path $PSScriptRoot '../Tools/HeaderCollector/main.cpp'
$Exe=Join-Path $OutputDir 'AngelscriptAutoBindHeaderCollector.exe'
& (Join-Path $LLVM 'bin/clang-cl.exe') /nologo /std:c++17 /EHsc /Brepro ('/I'+$IncludeDir) $Source ('/Fo'+(Join-Path $OutputDir 'collector.obj')) ('/Fe'+$Exe) /link /Brepro (Join-Path $LLVM 'lib/libclang.lib') /INCREMENTAL:NO
if ($LASTEXITCODE -ne 0) { throw 'HeaderCollector build failed' }
Copy-Item -LiteralPath $Dll -Destination $OutputDir -Force
Remove-Item -LiteralPath (Join-Path $OutputDir 'collector.obj') -Force

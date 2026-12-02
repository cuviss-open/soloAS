# SPDX-License-Identifier: MPL-2.0
param([Parameter(Mandatory=$true)][string]$ObjectRoot)
$ErrorActionPreference = 'Stop'
$FfiRoot = Join-Path (Split-Path -Parent $PSScriptRoot) 'ThirdParty/libffi'
$VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$VsRoot = & $VsWhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$VsRoot) { throw 'MSVC x64 tools are required to rebuild libffi' }
Import-Module (Join-Path $VsRoot 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $VsRoot -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
New-Item -ItemType Directory -Path $ObjectRoot -Force | Out-Null
$Includes = @(foreach ($Directory in @('include/win64', 'include', 'src/x86')) { '/I' + (Join-Path $FfiRoot $Directory) })
$Objects = @()
foreach ($Source in @('src/prep_cif.c', 'src/types.c', 'src/x86/ffiw64.c')) {
    $Object = Join-Path $ObjectRoot ([IO.Path]::GetFileNameWithoutExtension($Source) + '.obj')
    & cl.exe /nologo /c /TC /O2 /MD /DFFI_BUILDING /DFFI_STATIC_BUILD @Includes (Join-Path $FfiRoot $Source) "/Fo$Object"
    if ($LASTEXITCODE) { throw ('libffi C compilation failed: ' + $Source) }
    $Objects += $Object
}
$Assembly = Join-Path $ObjectRoot 'win64.asm'
& cl.exe /nologo /EP /P /TC @Includes (Join-Path $FfiRoot 'src/x86/win64_intel.S') "/Fi$Assembly"
if ($LASTEXITCODE) { throw 'libffi assembly preprocessing failed' }
$Object = Join-Path $ObjectRoot 'win64.obj'
& ml64.exe /nologo /c "/Fo$Object" $Assembly
if ($LASTEXITCODE) { throw 'libffi assembly failed' }
$Objects += $Object
$Library = Join-Path $FfiRoot 'lib/Win64/ffi.lib'
New-Item -ItemType Directory -Path (Split-Path -Parent $Library) -Force | Out-Null
& lib.exe /nologo /Brepro "/OUT:$Library" @Objects
if ($LASTEXITCODE) { throw 'libffi archive failed' }
Get-FileHash -Algorithm SHA256 -LiteralPath $Library

# SPDX-License-Identifier: MPL-2.0
# Copyright Cuviss Studio.
param([string]$EngineRoot,[string]$ProjectRoot,[string]$Logs,[string]$CppTest)
$ErrorActionPreference='Stop'
$Packs=@('PCG','Niagara','GameFeatures','CommonUI','GameplayGraph')
$Isolation=Join-Path $Logs 'PacksIsolationProject'
[void](New-Item -ItemType Directory -Path $Isolation -Force)
try {
Copy-Item -LiteralPath (Join-Path $ProjectRoot 'Config') -Destination (Join-Path $Isolation 'Config') -Recurse
foreach($Name in @('Binaries','Inputs','Source','Plugins')){
    [void](New-Item -ItemType Junction -Path (Join-Path $Isolation $Name) -Target (Join-Path $ProjectRoot $Name))
}
$ProjectFile=Join-Path $Isolation 'P0Consumer.uproject'
$AllEnabledProject=Get-Content -LiteralPath (Join-Path $ProjectRoot 'P0Consumer.uproject') -Raw
$Editor=Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$Before=@{}
foreach($Pack in $Packs){
    $Dll=Join-Path $ProjectRoot ('Plugins/soloAS/SoloASPacks/'+$Pack+'/Binaries/Win64/UnrealEditor-Angelscript'+$Pack+'Bindings.dll')
    if(!(Test-Path -LiteralPath $Dll)){throw ('missing previously built pack DLL '+$Pack)}
    $Before[$Pack]=(Get-FileHash -LiteralPath $Dll -Algorithm SHA256).Hash
}
$Combined=Join-Path $Logs 'editor.log'
foreach($Pack in $Packs){
    $DisabledProject=$AllEnabledProject | ConvertFrom-Json
    $Entry=@($DisabledProject.Plugins | Where-Object {$_.Name -eq ('Angelscript'+$Pack+'Bindings')})
    if($Entry.Count -ne 1){throw ('missing unique consumer plugin entry '+$Pack)}
    $Entry[0].Enabled=$false
    $DisabledProject | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $ProjectFile -Encoding utf8NoBOM
    $Selectors=@($Packs | Where-Object {$_ -ne $Pack} | ForEach-Object {'SoloAS.Packs.'+$_+'.ScriptBehavior'})
    $Probe=if($Pack -eq 'PCG'){'Niagara'}else{'PCG'}
    $Selectors+=('SoloAS.Packs.'+$Probe+'.Isolation')
    $Pattern=($Selectors | ForEach-Object {'^'+$_+'$'}) -join '+'
    $PackLog=Join-Path $Logs ('isolation-'+$Pack+'.log')
    $Arguments=@($ProjectFile,'-unattended','-nocrashreports','-NoMessaging','-NoSound','-NullRHI','-NoSplash','-NoASDebugServer','-notraceserver','-notracethreading','-traceautostart=0','-as-exit-on-error','-nosourcecontrol',
        ('-DisablePlugins=Angelscript'+$Pack+'Bindings'),('-SoloASPacksDisabled='+$Pack),
        ('-ExecCmds=Automation RunTests '+$Pattern+';Quit'),'-TestExit=Automation Test Queue Empty',('-abslog='+$PackLog))
    $Info=[Diagnostics.ProcessStartInfo]::new($Editor)
    foreach($Argument in $Arguments){[void]$Info.ArgumentList.Add($Argument)}
    $Process=[Diagnostics.Process]::Start($Info)
    $PidValue=$Process.Id
    if(!$Process.WaitForExit(180000)){
        & taskkill.exe /PID $PidValue /T /F | Out-Null
        throw ('isolation process hard timeout '+$Pack)
    }
    $Exit=$Process.ExitCode
    $Text=Get-Content -LiteralPath $PackLog -Raw
    Add-Content -LiteralPath $Combined -Value $Text
    foreach($Selector in $Selectors){
        $Success='Test Completed[.] Result=\{Success\}[^\r\n]*Path=\{'+[regex]::Escape($Selector)+'\}'
        $Failure='Test Completed[.] Result=\{Fail\}[^\r\n]*Path=\{'+[regex]::Escape($Selector)+'\}'
        if($Text -notmatch $Success -or $Text -match $Failure){throw ('missing/failed isolation receipt '+$Pack+' '+$Selector)}
    }
    if($Exit -ne 0){throw ('isolation process exited '+$Exit+' '+$Pack)}
}
# Re-enable every pack in a fresh Editor and rerun the full AS suite on the same DLLs.
$EnabledLog=Join-Path $Logs 'reenabled-editor.log'
$Pattern=($CppTest.Split(',') | ForEach-Object {'^'+$_+'$'}) -join '+'
$Arguments=@((Join-Path $ProjectRoot 'P0Consumer.uproject'),'-unattended','-nocrashreports','-NoMessaging','-NoSound','-NullRHI','-NoSplash',
    '-NoASDebugServer','-notraceserver','-notracethreading','-traceautostart=0','-as-exit-on-error','-nosourcecontrol',
    ('-ExecCmds=Automation RunTests '+$Pattern+';Quit'),'-TestExit=Automation Test Queue Empty',('-abslog='+$EnabledLog))
$Info=[Diagnostics.ProcessStartInfo]::new($Editor)
foreach($Argument in $Arguments){[void]$Info.ArgumentList.Add($Argument)}
$Process=[Diagnostics.Process]::Start($Info)
$PidValue=$Process.Id
if(!$Process.WaitForExit(180000)){& taskkill.exe /PID $PidValue /T /F | Out-Null;throw 're-enabled Editor hard timeout'}
if($Process.ExitCode -ne 0){throw ('re-enabled Editor exited '+$Process.ExitCode)}
$Text=Get-Content -LiteralPath $EnabledLog -Raw
foreach($Selector in $CppTest.Split(',')){
    $Success='Test Completed[.] Result=\{Success\}[^\r\n]*Path=\{'+[regex]::Escape($Selector)+'\}'
    $Failure='Test Completed[.] Result=\{Fail\}[^\r\n]*Path=\{'+[regex]::Escape($Selector)+'\}'
    if($Text -notmatch $Success -or $Text -match $Failure){throw ('re-enabled selector failed '+$Selector)}
}
Add-Content -LiteralPath $Combined -Value $Text
$AsLog=Join-Path $Logs 'editor-as.log'
$Arguments=@((Join-Path $ProjectRoot 'P0Consumer.uproject'),'-unattended','-nocrashreports','-NoMessaging','-NoSound','-NullRHI','-NoSplash',
    '-NoASDebugServer','-notraceserver','-notracethreading','-traceautostart=0','-as-exit-on-error','-nosourcecontrol','-run=AngelscriptTest',('-abslog='+$AsLog))
$Info=[Diagnostics.ProcessStartInfo]::new($Editor)
foreach($Argument in $Arguments){[void]$Info.ArgumentList.Add($Argument)}
$Process=[Diagnostics.Process]::Start($Info)
$PidValue=$Process.Id
if(!$Process.WaitForExit(180000)){& taskkill.exe /PID $PidValue /T /F | Out-Null;throw 're-enabled AS regression hard timeout'}
if($Process.ExitCode -ne 0){throw ('re-enabled AS regression exited '+$Process.ExitCode)}
foreach($Pack in $Packs){
    $Dll=Join-Path $ProjectRoot ('Plugins/soloAS/SoloASPacks/'+$Pack+'/Binaries/Win64/UnrealEditor-Angelscript'+$Pack+'Bindings.dll')
    if((Get-FileHash -LiteralPath $Dll -Algorithm SHA256).Hash -cne $Before[$Pack]){throw ('matrix changed DLL '+$Pack)}
}
$HashLines=foreach($Pack in $Packs){
    $Before[$Pack].ToLowerInvariant()+'  Plugins/soloAS/SoloASPacks/'+$Pack+'/Binaries/Win64/UnrealEditor-Angelscript'+$Pack+'Bindings.dll'
}
$HashLines | Set-Content -LiteralPath (Join-Path $Logs 'packs-matrix-dlls.sha256') -Encoding utf8NoBOM
}
finally {
    foreach($Name in @('Binaries','Inputs','Source','Plugins')){
        $Link=Join-Path $Isolation $Name
        if(Test-Path -LiteralPath $Link){
            $Item=Get-Item -LiteralPath $Link -Force
            if(!($Item.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw ('expected a test junction: '+$Name)}
            [IO.Directory]::Delete($Link)
        }
    }
}
exit 0

param(
    [ValidateSet('client','host','clean','run','host-run','host-pattern','test-ui','test','test-integration','dist')]
    [string]$Target='client',
    [ValidateSet('true','false')][string]$BundleRuntime='false'
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
. "$PSScriptRoot/development-env.ps1"
Import-ArcsecDevelopmentEnvironment

function Invoke-Tool([string]$Name,[string[]]$Arguments) {
    & $Name @Arguments
    if($LASTEXITCODE -ne 0){throw "$Name failed with exit code $LASTEXITCODE"}
}
function Build-Assets {
    Invoke-Tool dotnet @('run','--project','tools/Assets/Assets.csproj','-c','Release','--',"$repo/build/assets")
}
function Build-Client([bool]$IncludeUi=$true) {
    Build-Assets
    Invoke-Tool cmake @('-S','client-windows','-B','build/windows','-G','Visual Studio 17 2022','-A','x64')
    Invoke-Tool cmake @('--build','build/windows','--config','Release','--target','ArcsecClient')
    if($IncludeUi){Invoke-Tool dotnet @('build','client-windows/launcher/ArcsecClient.csproj','-c','Release','-p:ArcsecDeveloperTools=true','-o','build/client')}
}
function Remove-Output([string]$Path) {
    $resolved=[IO.Path]::GetFullPath($Path)
    if(!$resolved.StartsWith($repo+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){
        throw 'Cleanup target outside workspace'
    }
    if(Test-Path -LiteralPath $resolved){Remove-Item -LiteralPath $resolved -Recurse -Force}
}
function Clear-Output {
    $processPaths=@(Get-Process ArcsecClient,ArcsecStream -ErrorAction SilentlyContinue | ForEach-Object {$_.Path})
    foreach($relative in @('artifacts','build','dist','client-windows/launcher/bin','client-windows/launcher/obj','tools/Assets/bin','tools/Assets/obj')){
        $path=[IO.Path]::GetFullPath((Join-Path $repo $relative))
        $inUse=@($processPaths | Where-Object {$_ -and $_.StartsWith($path+'\',[StringComparison]::OrdinalIgnoreCase)})
        if($inUse.Count){
            Write-Host "Keeping in-use output: $relative"
            foreach($child in Get-ChildItem -LiteralPath $path -Force){
                if(!@($inUse | Where-Object {$_ -eq $child.FullName -or $_.StartsWith($child.FullName+'\',[StringComparison]::OrdinalIgnoreCase)}).Count){Remove-Output $child.FullName}
            }
        }else{Remove-Output $path}
    }
}

Push-Location $repo
try {
    switch($Target){
        client {Build-Client}
        host {Build-Assets; & "$PSScriptRoot/build-host.ps1"}
        clean {Clear-Output}
        run {& "$PSScriptRoot/launch-dev.ps1"}
        host-run {& "$PSScriptRoot/run-host.ps1" -Background}
        host-pattern {& "$PSScriptRoot/run-host.ps1" -Background -TestPattern}
        test-ui {
            $exe=Join-Path $repo 'build/client/ArcsecClient.exe'
            if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $repo 'dist/ArcsecClient.exe'}
            # GUI executables must be waited on explicitly in Windows PowerShell.
            $check=Start-Process -FilePath $exe -ArgumentList '--check-ui' -WindowStyle Hidden -Wait -PassThru
            if($check.ExitCode -ne 0){throw "UI checks failed: $($check.ExitCode)"}
        }
        test {
            Invoke-Tool cmake @('--build','build/windows','--config','Release','--target','ArcsecCoreTests','ArcsecCursorTests','ArcsecSecretsTests')
            Invoke-Tool ctest @('--test-dir','build/windows','-C','Release','--output-on-failure')
        }
        test-integration {
            $mac=Resolve-ArcsecDevelopmentMac ''
            Invoke-Tool dotnet @('run','--file','scripts/test-shared-files.cs','--',$mac)
        }
        dist {
            Build-Client $false
            Invoke-Tool dotnet @('publish','client-windows/launcher/ArcsecClient.csproj','-c','Release','-r','win-x64','--self-contained',$BundleRuntime,'-p:ArcsecDeveloperTools=false','-p:PublishSingleFile=true','-p:IncludeNativeLibrariesForSelfExtract=true','-p:DebugType=embedded','-p:DebugSymbols=false','-o','dist')
            & "$PSScriptRoot/build-host.ps1"
            $mac=Resolve-ArcsecDevelopmentMac ''
            # ditto preserves Mac executable modes; select a staged update if newer.
            $archive=@'
set -eu
root="$HOME/arcsec-dev"
app="$root/ArcsecHost.app"
for candidate in "$root"/updates/*/ArcsecHost.app; do
    if [ -d "$candidate" ] && [ "$candidate" -nt "$app" ]; then app="$candidate"; fi
done
/usr/bin/ditto -c -k --keepParent "$app" "$root/host-dist.zip"
'@
            $archive.Replace("`r",'') | & ssh $mac 'bash -s'
            if($LASTEXITCODE -ne 0){throw 'Mac archive creation failed'}
            Invoke-Tool scp @("${mac}:arcsec-dev/host-dist.zip","$repo/dist/ArcsecHost.app.zip")
            Expand-Archive -LiteralPath "$repo/dist/ArcsecHost.app.zip" -DestinationPath "$repo/dist" -Force
        }
    }
}finally{Pop-Location}

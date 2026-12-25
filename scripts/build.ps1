param(
    [ValidateSet('client','host','clean','run','host-run','host-pattern','test','dist')]
    [string]$Target='client'
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
. "$PSScriptRoot/development-env.ps1"
Import-ArcsecDevelopmentEnvironment

function Invoke-Tool([string]$Name,[string[]]$Arguments) {
    & $Name @Arguments
    if($LASTEXITCODE -ne 0){throw "$Name failed with exit code $LASTEXITCODE"}
}
function Configure-Client([bool]$Distribution=$false) {
    $development=if($Distribution){'OFF'}else{'ON'}
    Invoke-Tool cmake @('-S','client-windows','-B','build/windows','-G','Visual Studio 17 2022','-A','x64',"-DARCSEC_DEVELOPMENT_UI=$development")
}
function Build-Assets {
    Configure-Client
    Invoke-Tool cmake @('--build','build/windows','--config','Release','--target','ArcsecIcons')
}
function Build-Client([bool]$Distribution=$false) {
    Configure-Client $Distribution
    Invoke-Tool cmake @('--build','build/windows','--config','Release','--target','ArcsecClient')
}
function Publish-Client {
    New-Item -ItemType Directory -Path 'dist' -Force | Out-Null
    $source=Join-Path $repo 'build/client/ArcsecClient.exe'
    $destination=Join-Path $repo 'dist/ArcsecClient.exe'
    $running=@(Get-Process ArcsecClient -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $destination})
    if($running.Count -and (Test-Path -LiteralPath $destination)){
        $backup=Join-Path $repo ('build/in-use-client-'+[Guid]::NewGuid().ToString('N')+'.exe')
        Move-Item -LiteralPath $destination -Destination $backup
    }
    Copy-Item -LiteralPath $source -Destination $destination -Force
    Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $repo 'dist/LICENSE') -Force
    if((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $destination).Hash){throw 'Windows distribution does not match the build'}
    $previous=Join-Path $repo 'dist/native'
    $previousInUse=@(Get-Process ArcsecClient -ErrorAction SilentlyContinue | Where-Object {$_.Path -and $_.Path.StartsWith($previous+'\',[StringComparison]::OrdinalIgnoreCase)})
    if(!$previousInUse.Count -and (Test-Path -LiteralPath $previous)){Remove-Output $previous}
}
function Remove-Output([string]$Path) {
    $resolved=[IO.Path]::GetFullPath($Path)
    if(!$resolved.StartsWith($repo+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){
        throw 'Cleanup target outside workspace'
    }
    if(Test-Path -LiteralPath $resolved){Remove-Item -LiteralPath $resolved -Recurse -Force}
}
function Clear-Output {
    $processPaths=@(Get-Process ArcsecClient -ErrorAction SilentlyContinue | ForEach-Object {$_.Path})
    foreach($relative in @('artifacts','build','dist')){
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
        test {
            Configure-Client
            Invoke-Tool cmake @('--build','build/windows','--config','Release','--target','ArcsecCoreTests','ArcsecCursorTests','ArcsecSecretsTests','ArcsecNativeTests','ArcsecDatagramTests')
            Invoke-Tool ctest @('--test-dir','build/windows','-C','Release','--output-on-failure')
        }
        dist {
            Build-Client $true
            Publish-Client
            & "$PSScriptRoot/build-host.ps1"
            $mac=Resolve-ArcsecDevelopmentMac ''
            # ditto preserves Mac executable modes; select a staged update if newer.
            $archive=@'
set -eu
root="$HOME/arcsec-dev"
app="$root/ArcsecHost.app"
for candidate in "$root"/updates/*/ArcsecHost.app; do
    if [ -d "$candidate" ] && [ "$candidate/Contents/MacOS/ArcsecHost" -nt "$app/Contents/MacOS/ArcsecHost" ]; then app="$candidate"; fi
done
/usr/bin/ditto -c -k --keepParent "$app" "$root/host-dist.zip"
/usr/bin/shasum -a 256 "$app/Contents/MacOS/ArcsecHost" | /usr/bin/awk '{print "ARCSEC_HOST_SHA256=" $1}'
'@
            $archiveOutput=@($archive.Replace("`r",'') | & ssh $mac 'tr -d ''\r'' | /bin/bash -s')
            if($LASTEXITCODE -ne 0){throw 'Mac archive creation failed'}
            $hostHashLine=@($archiveOutput | Where-Object {$_ -cmatch '^ARCSEC_HOST_SHA256=[a-f0-9]{64}$'})
            if($hostHashLine.Count -ne 1){throw 'Mac archive creation was not confirmed'}
            Invoke-Tool scp @("${mac}:arcsec-dev/host-dist.zip","$repo/dist/ArcsecHost.app.zip")
            Expand-Archive -LiteralPath "$repo/dist/ArcsecHost.app.zip" -DestinationPath "$repo/dist" -Force
            if((Get-FileHash -Algorithm SHA256 -LiteralPath "$repo/dist/ArcsecHost.app/Contents/MacOS/ArcsecHost").Hash -ne $hostHashLine[0].Split('=')[1]){throw 'Mac distribution does not match the signed build'}
        }
    }
}finally{Pop-Location}

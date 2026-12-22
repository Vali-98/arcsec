param(
    [string]$Mac = '',
    [switch]$Rebuild,
    [switch]$CheckOnly
)
. "$PSScriptRoot/development-env.ps1"
Import-ArcsecDevelopmentEnvironment
$Mac = Resolve-ArcsecDevelopmentMac $Mac

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$client = Join-Path $repo 'build/client/ArcsecClient.exe'
$native = Join-Path $repo 'build/windows/Release/ArcsecStream.exe'
$sshOptions = @('-o','BatchMode=yes','-o','ConnectTimeout=5')
if ($Mac -notmatch '^[A-Za-z0-9_][A-Za-z0-9_.@:-]*$') { throw 'Invalid SSH development host.' }

# SSH is used only to start the development host. The applications connect
# directly over TLS; this script does not create a tunnel or change pairing.
if ($Rebuild -or !(Test-Path -LiteralPath $client) -or !(Test-Path -LiteralPath $native)) {
    & "$PSScriptRoot/build.ps1" client
}
Write-Host 'Checking Mac host...'
& ssh @sshOptions $Mac 'test -d ~/arcsec-dev/ArcsecHost.app'
if ($LASTEXITCODE -ne 0) {
    & ssh @sshOptions $Mac 'true'
    if ($LASTEXITCODE -ne 0) { throw "Cannot reach $Mac over development SSH. Check that the Mac is awake and SSH is configured." }
    & "$PSScriptRoot/build-host.ps1" -Mac $Mac
} elseif ($Rebuild) {
    & "$PSScriptRoot/build-host.ps1" -Mac $Mac
}

$remoteStart = @'
mkdir -p ~/arcsec-dev/logs
if ! pgrep -x ArcsecHost >/dev/null; then
  open -g ~/arcsec-dev/ArcsecHost.app --stdout ~/arcsec-dev/logs/host.log --stderr ~/arcsec-dev/logs/host-error.log --args --background --host || exit 1
fi
for i in {1..60}; do
  if /usr/sbin/lsof -nP -a -c ArcsecHost -iTCP:47990 -sTCP:LISTEN >/dev/null; then exit 0; fi
  if ! pgrep -x ArcsecHost >/dev/null; then echo 'ArcsecHost exited during startup.' >&2; exit 1; fi
  if (( i % 15 == 0 )); then echo 'Waiting for Mac host startup...'; fi
  sleep 1
done
echo 'ArcsecHost did not begin listening. Check ~/arcsec-dev/logs/host-error.log.' >&2
exit 1
'@
$remoteStart.Replace("`r", '') | & ssh @sshOptions $Mac 'tr -d ''\r'' | /bin/bash -s'
if ($LASTEXITCODE -ne 0) { throw 'Mac host failed to start. Check the host logs or open the Mac host logs.' }

# Seed the address only when the user has not saved one. Never replace a
# credential, fingerprint, or existing stream preferences.
$configuration = & ssh -G $Mac
if ($LASTEXITCODE -ne 0) { throw 'Cannot resolve the SSH development alias.' }
$address = ($configuration | Select-String '^hostname ' | Select-Object -First 1).ToString().Substring(9).Trim()
if ($address -notmatch '^[A-Za-z0-9_.:-]+$') { throw 'Invalid Mac network address.' }

# Verify the same direct TLS path the client will use. A listening socket on
# the Mac alone does not prove that its firewall allows the Windows machine.
$checkFolder = Join-Path $repo 'artifacts/launch'
New-Item -ItemType Directory -Force $checkFolder | Out-Null
$checkId = [Guid]::NewGuid().ToString('N')
$checkOut = Join-Path $checkFolder "$checkId.out"
$checkError = Join-Path $checkFolder "$checkId.err"
try {
    $probe = Start-Process -FilePath $native -ArgumentList @('--probe','--address',$address,'--port','47990') -WindowStyle Hidden -RedirectStandardOutput $checkOut -RedirectStandardError $checkError -PassThru -Wait
    $output = [IO.File]::ReadAllText($checkOut) + [IO.File]::ReadAllText($checkError)
    if ($probe.ExitCode -ne 2 -or $output -notmatch 'PAIRING_REQUIRED=[0-9A-F]{64}') {
        throw "Cannot reach the Mac over direct TLS. In macOS Firewall Options, allow incoming connections for ArcsecHost. Also check both devices are on the same network.`n$output"
    }
} finally {
    Remove-Item -LiteralPath $checkOut,$checkError -Force -ErrorAction SilentlyContinue
}
if (!$CheckOnly) {
    $portable=Join-Path $repo 'artifacts/client-dev/ArcsecClient.exe'
    $buildNewest=(@($client,$native,(Join-Path (Split-Path $client) 'ArcsecClient.dll')) | Where-Object {Test-Path -LiteralPath $_} | ForEach-Object {(Get-Item -LiteralPath $_).LastWriteTimeUtc} | Sort-Object -Descending | Select-Object -First 1)
    if ((Test-Path -LiteralPath $portable) -and (Get-Item -LiteralPath $portable).LastWriteTimeUtc -ge $buildNewest) { $client=$portable }
    $settings = Join-Path $env:LOCALAPPDATA 'Arcsec/settings.ini'
    if (!(Test-Path -LiteralPath $settings)) {
        New-Item -ItemType Directory -Force (Split-Path $settings) | Out-Null
        [IO.File]::WriteAllLines($settings, @('[connection]',"host=$address",'port=47990'), [Text.Encoding]::Unicode)
    }
    Start-Process -FilePath $client -WorkingDirectory (Split-Path $client)
    Write-Host 'Mac host running. Windows client opened; click Connect.'
} else {
    Write-Host "Direct TLS verified at ${address}:47990. Windows client build found."
}

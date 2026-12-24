param([string]$Mac = '')
. "$PSScriptRoot/development-env.ps1"
Import-ArcsecDevelopmentEnvironment
$Mac = Resolve-ArcsecDevelopmentMac $Mac

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
New-Item -ItemType Directory -Force "$repo/build" | Out-Null
& "$env:SystemRoot/System32/tar.exe" -czf "$repo/build/host-source.tgz" --exclude=.build --exclude=.env --exclude='.env.*' --exclude='*.p12' --exclude='*.pfx' --exclude='*.key' --exclude='*.pem' --exclude='*.password' -C $repo host-macos LICENSE -C "$repo/build" assets
if ($LASTEXITCODE) { throw 'Source archive failed' }
ssh $Mac 'mkdir -p ~/arcsec-dev/source ~/arcsec-dev/logs'
if ($LASTEXITCODE) { throw 'Remote directory setup failed' }
scp "$repo/build/host-source.tgz" "${Mac}:arcsec-dev/host-source.tgz"
if ($LASTEXITCODE) { throw 'Source upload failed' }
ssh $Mac 'tar -xzf ~/arcsec-dev/host-source.tgz -C ~/arcsec-dev/source && bash ~/arcsec-dev/source/host-macos/scripts/build-gui.sh'
if ($LASTEXITCODE) { throw 'Mac build failed' }

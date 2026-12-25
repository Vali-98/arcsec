param([string]$Mac = '')
. "$PSScriptRoot/development-env.ps1"
Import-ArcsecDevelopmentEnvironment
$Mac = Resolve-ArcsecDevelopmentMac $Mac

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
New-Item -ItemType Directory -Force "$repo/build" | Out-Null
& "$env:SystemRoot/System32/tar.exe" -czf "$repo/build/host-source.tgz" --exclude=.build --exclude=.env --exclude='.env.*' --exclude='*.p12' --exclude='*.pfx' --exclude='*.key' --exclude='*.pem' --exclude='*.password' -C $repo host-macos shared/DatagramTransport LICENSE -C "$repo/build" assets
if ($LASTEXITCODE) { throw 'Source archive failed' }
ssh $Mac 'mkdir -p ~/arcsec-dev/source ~/arcsec-dev/logs'
if ($LASTEXITCODE) { throw 'Remote directory setup failed' }
scp "$repo/build/host-source.tgz" "${Mac}:arcsec-dev/host-source.tgz"
if ($LASTEXITCODE) { throw 'Source upload failed' }
$deploy=@'
set -eu
root="$HOME/arcsec-dev"
stage=$(/usr/bin/mktemp -d "$root/.source-stage.XXXXXX")
cleanup(){ case "$stage" in "$root"/.source-stage.*) /bin/rm -rf "$stage" ;; esac; }
trap cleanup EXIT
if [ -L "$root/source" ];then echo 'Development source directory must not be a symlink' >&2;exit 1;fi
/usr/bin/tar -xzf "$root/host-source.tgz" -C "$stage"
# Mirror sources so removed entry points cannot remain in the signed app.
# Preserve build caches and any machine-local secrets; none enter the archive.
/usr/bin/rsync -a --delete --exclude='.build' --exclude='.env' --exclude='.env.*' --exclude='*.p12' --exclude='*.pfx' --exclude='*.pem' --exclude='*.key' --exclude='*.password' "$stage/" "$root/source/"
/bin/bash "$root/source/host-macos/scripts/build-gui.sh"
'@
$deploy.Replace("`r",'') | ssh $Mac 'tr -d ''\r'' | /bin/bash -s'
if ($LASTEXITCODE) { throw 'Mac build failed' }

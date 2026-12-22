param([switch]$TestPattern, [switch]$CaptureNV12, [switch]$CaptureRec709, [switch]$EncodeRec709, [switch]$DumpSource, [switch]$Background, [string]$Mac = '')
. "$PSScriptRoot/development-env.ps1"
Import-ArcsecDevelopmentEnvironment
$Mac = Resolve-ArcsecDevelopmentMac $Mac

$ErrorActionPreference = 'Stop'
$hostArgs = @('--host')
if ($Background) { $hostArgs += '--background' }
if ($TestPattern) { $hostArgs += '--test-pattern' }
if ($CaptureNV12) { $hostArgs += '--capture-nv12' }
if ($CaptureRec709) { $hostArgs += '--capture-rec709' }
if ($EncodeRec709) { $hostArgs += '--encode-rec709' }
if ($DumpSource) { $hostArgs += '--dump-source' }
$arguments = if ($hostArgs.Count) { ' --args ' + ($hostArgs -join ' ') } else { '' }
# Terminate only this development app, leaving recovery tools alone.
ssh $Mac 'pkill -x ArcsecHost || true'
$wait = @'
for i in {1..50};do
  if ! pgrep -x ArcsecHost >/dev/null;then exit 0;fi
  sleep 0.1
done
exit 1
'@
$wait.Replace("`r",'') | ssh $Mac 'tr -d ''\r'' | /bin/bash -s'
if ($LASTEXITCODE) { throw 'Existing host did not finish graceful shutdown.' }
ssh $Mac "open -n ~/arcsec-dev/ArcsecHost.app --stdout ~/arcsec-dev/logs/host.log --stderr ~/arcsec-dev/logs/host-error.log$arguments"
if ($LASTEXITCODE) { throw 'Host launch failed' }

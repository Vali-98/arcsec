function Import-ArcsecDevelopmentEnvironment {
    $file = Join-Path (Split-Path $PSScriptRoot -Parent) '.env'
    if (!(Test-Path -LiteralPath $file)) { return }
    foreach ($line in [IO.File]::ReadAllLines($file)) {
        $text = $line.Trim()
        if (!$text -or $text.StartsWith('#')) { continue }
        if ($text -notmatch '^([A-Z][A-Z0-9_]*)=(.*)$') { throw 'Invalid .env entry. Use NAME=value, one entry per line.' }
        $name = $Matches[1]; $value = $Matches[2]
        # Parse data only: do not execute shell expressions or expand variables.
        if ($name -eq 'ARCSEC_DEV_MAC' -and ![Environment]::GetEnvironmentVariable($name, 'Process')) {
            [Environment]::SetEnvironmentVariable($name, $value, 'Process')
        }
    }
}

function Resolve-ArcsecDevelopmentMac([string]$Mac) {
    if (!$Mac) { $Mac = $env:ARCSEC_DEV_MAC }
    if (!$Mac) { throw 'Set ARCSEC_DEV_MAC in .env or pass -Mac with your development SSH alias.' }
    if ($Mac -notmatch '^[A-Za-z0-9_][A-Za-z0-9_.@:-]*$') { throw 'Invalid SSH development host.' }
    return $Mac
}

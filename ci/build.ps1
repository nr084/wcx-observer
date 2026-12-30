[CmdletBinding()]
param(
    [string]$Samples,
    [switch]$Imapi,
    [switch]$WinXP,
    [string]$AdvancedSample
)
$ErrorActionPreference='Stop'

$root=Split-Path -Parent $PSScriptRoot

try {
    & (Join-Path $root 'build.ps1') @PSBoundParameters
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    exit 0
} catch {
    Write-Error $_
    exit 1
}

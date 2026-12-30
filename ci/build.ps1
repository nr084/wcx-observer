[CmdletBinding()]
param(
    [string]$Samples,
    [switch]$Imapi,
    [string]$AdvancedSample,
    [switch]$WinXP,
    [switch]$StandardOnly,
    [switch]$VerifyOnly,
    [string]$OutputDirectory='dist'
)
$ErrorActionPreference='Stop'

$root=Split-Path -Parent $PSScriptRoot
& (Join-Path $root 'build.ps1') @PSBoundParameters

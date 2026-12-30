[CmdletBinding()]
param(
    [string]$Samples,
    [switch]$Imapi,
    [string]$AdvancedSample
)
$ErrorActionPreference='Stop'

$root=Split-Path -Parent $PSScriptRoot
$forward=@()
if ($PSBoundParameters.ContainsKey('Samples')) { $forward+=@('-Samples',$Samples) }
if ($Imapi) { $forward+='-Imapi' }
if ($PSBoundParameters.ContainsKey('AdvancedSample')) { $forward+=@('-AdvancedSample',$AdvancedSample) }

try {
    & (Join-Path $root 'build.ps1') @forward
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    exit 0
} catch {
    Write-Error $_
    exit 1
}

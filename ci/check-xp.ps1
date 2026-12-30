param([Parameter(Mandatory)][string]$Reader,[Parameter(Mandatory)][string]$Plugin)
$ErrorActionPreference='Stop'
$report=& $Reader --file-headers --coff-imports --coff-exports $Plugin
if ($LASTEXITCODE) { throw 'Cannot inspect WCX image' }
foreach ($field in 'MajorOperatingSystemVersion: 5','MinorOperatingSystemVersion: 1',
                   'MajorSubsystemVersion: 5','MinorSubsystemVersion: 1','Format: COFF-i386') {
    if ($report.Trim() -notcontains $field) { throw "XP target mismatch: $field" }
}
# This is the plugin's own known-good import set, not an OS-wide API list.
# Check any new symbols against XP SP3 exports before adding them.
$allowed=Get-Content "$PSScriptRoot\xp-imports.txt"
$imports=0
$exports=@()
$kind=''
foreach ($line in $report) {
    if ($line -match '^(Import|Export|DelayImport) \{') {
        $kind=$Matches[1]
        if ($kind -eq 'DelayImport') { throw 'Unexpected delayed dependency' }
    } elseif ($line -match '^  Name: (\S+)$') {
        if ($kind -eq 'Import') { $dll=$Matches[1].ToLowerInvariant() }
        if ($kind -eq 'Export') { $exports+=$Matches[1] }
    } elseif ($line -match '^  Symbol: (\S*) ') {
        $symbol="$dll!$($Matches[1])"
        if ($allowed -cnotcontains $symbol) { throw "Unverified XP import: $symbol" }
        $imports++
    }
}
if (!$imports) { throw 'No imports found' }
$api='CanYouHandleThisFile CanYouHandleThisFileW CloseArchive GetBackgroundFlags GetPackerCaps OpenArchive OpenArchiveW ProcessFile ProcessFileW ReadHeader ReadHeaderEx ReadHeaderExW SetChangeVolProc SetChangeVolProcW SetProcessDataProc SetProcessDataProcW'
if (Compare-Object ($api.Split(' ')) $exports -CaseSensitive) { throw 'WCX exports differ' }
Write-Output "XP x86 PE 5.1: $imports imports, $($exports.Count) WCX exports checked"

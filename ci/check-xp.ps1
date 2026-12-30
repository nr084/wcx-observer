param([Parameter(Mandatory)][string]$Reader,[Parameter(Mandatory)][string]$Plugin,
      [ValidateSet('i686','x86_64')][string]$Architecture='i686')
$ErrorActionPreference='Stop'
$report=& $Reader --file-headers --coff-imports --coff-exports $Plugin
if ($LASTEXITCODE) { throw 'Cannot inspect WCX image' }
$minor=if($Architecture -eq 'x86_64'){2}else{1}
$format=if($Architecture -eq 'x86_64'){'COFF-x86-64'}else{'COFF-i386'}
foreach ($field in "MajorOperatingSystemVersion: 5","MinorOperatingSystemVersion: $minor",
                   "MajorSubsystemVersion: 5","MinorSubsystemVersion: $minor","Format: $format") {
    if ($report.Trim() -notcontains $field) { throw "XP target mismatch: $field" }
}
# This is the plugin's own known-good import set, not an OS-wide API list.
# Check any new symbols against XP SP3 exports before adding them.
$allowed=Get-Content "$PSScriptRoot\xp-imports.txt"
$imports=0
$unknown=@()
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
        if ($allowed -cnotcontains $symbol) { $unknown+=$symbol; continue }
        $imports++
    }
}
if (!$imports) { throw 'No imports found' }
if ($unknown.Count) { throw "Unverified XP imports: $($unknown -join ', ')" }
$api='CanYouHandleThisFile CanYouHandleThisFileW CloseArchive GetBackgroundFlags GetPackerCaps OpenArchive OpenArchiveW ProcessFile ProcessFileW ReadHeader ReadHeaderEx ReadHeaderExW SetChangeVolProc SetChangeVolProcW SetProcessDataProc SetProcessDataProcW'
if (Compare-Object ($api.Split(' ')) $exports -CaseSensitive) { throw 'WCX exports differ' }
Write-Output "XP $Architecture PE 5.${minor}: $imports imports, $($exports.Count) WCX exports checked"

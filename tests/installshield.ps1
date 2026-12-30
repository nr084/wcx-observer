# InstallShield fixtures used by the regular WCX integration run.
if (-not (Get-Command Verify-Package -ErrorAction SilentlyContinue)) { throw 'synthetic.ps1 helpers are required' }
function Put-Bytes($b,$at,[byte[]]$value) { $value.CopyTo($b,$at) }

function New-IsPe([byte[]]$payload,[byte[]]$manifest=@()) {
    $b=[byte[]]::new(0x300)
    Put-Text $b 0 'MZ'; Put-Number $b 0x3c 0x80
    ([byte[]](80,69,0,0)).CopyTo($b,0x80)
    Put-Number $b 0x84 0x14c 2; Put-Number $b 0x86 1 2
    Put-Number $b 0x94 0xe0 2; Put-Number $b 0x98 0x10b 2
    $sec=0x178; Put-Text $b $sec '.text'
    Put-Number $b ($sec+8) 0x100; Put-Number $b ($sec+16) 0x100
    Put-Number $b ($sec+20) 0x200
    if($manifest.Length){$manifest.CopyTo($b,0x120)}
    return ,($b+$payload)
}

function New-Is3 {
    $dcl=[byte[]](0,4,0x82,0x24,0x25,0x8f,0x80,0x7f)
    $head=[byte[]]::new(59); $dirOff=59; $dir=[byte[]]::new(13)
    Put-Number $dir 0 1 2; Put-Number $dir 2 13 2; Put-Number $dir 4 7 2; Put-Text $dir 6 'payload'
    $fileOff=$dirOff+$dir.Length; $f=[byte[]]::new(39)
    Put-Number $f 3 13; Put-Number $f 7 $dcl.Length; Put-Number $f 11 ($fileOff+$f.Length)
    Put-Number $f 23 $f.Length 2; $f[29]=9; Put-Text $f 30 'hello.txt'
    $total=$fileOff+$f.Length+$dcl.Length
    Put-Number $head 0 2355453203; Put-Number $head 12 1 2; Put-Number $head 18 $total
    Put-Number $head 22 12; Put-Number $head 41 $dirOff; Put-Number $head 45 $dir.Length
    Put-Number $head 49 1 2; Put-Number $head 51 $fileOff; Put-Number $head 55 $f.Length
    return ,($head+$dir+$f+$dcl)
}

function New-IsCab([int]$major,[bool]$unicode=$false,[string]$compression='none',[bool]$encrypted=$false) {
    $data=[Text.Encoding]::ASCII.GetBytes('InstallShield'); $packed=$data
    if($encrypted){$packed=[byte[]]::new($data.Length); for($i=0;$i -lt $data.Length;$i++){ $v=[byte](($data[$i]+$i)%256); $packed[$i]=[byte]((($v -shl 2)-bor($v -shr 6))-bxor 0xd5) }}
    if($compression -eq 'new' -or $compression -eq 'old') {
        $m=[IO.MemoryStream]::new(); $z=[IO.Compression.DeflateStream]::new($m,[IO.Compression.CompressionMode]::Compress,$true)
        $z.Write($data,0,$data.Length); $z.Dispose(); $raw=$m.ToArray()
        if($compression -eq 'new'){$prefix=[byte[]]::new(2); Put-Number $prefix 0 $raw.Length 2; $packed=$prefix+$raw}
        else {$packed=$raw+([byte[]](0,0,0xff,0xff))}
    }
    $descOff=0x60; $descSize=0x300; $dftOff=$descOff+$descSize; $dftSize=512; $dataOff=$dftOff+$dftSize
    $dft=[byte[]]::new($dftSize); $dirOff=200; $nameOff=if($unicode){220}else{210}; Put-Number $dft 0 $dirOff
    if($unicode){Put-Text $dft $dirOff 'payload'; [Text.Encoding]::Unicode.GetBytes('payload').CopyTo($dft,$dirOff); Put-Number $dft ($dirOff+14) 0 2; [Text.Encoding]::Unicode.GetBytes('hello.txt').CopyTo($dft,$nameOff)}
    else {Put-Text $dft $dirOff 'payload'; Put-Text $dft ($dirOff+7) "`0"; Put-Text $dft $nameOff 'hello.txt'; Put-Text $dft ($nameOff+9) "`0"}
    $filesRel=8
    $status=if($encrypted){2}elseif($compression -eq 'none'){0}else{4}
    if($major -eq 5){Put-Number $dft 4 16; $fd=[byte[]]::new(42); Put-Number $fd 0 $nameOff; Put-Number $fd 8 $status 2; Put-Number $fd 10 $data.Length; Put-Number $fd 14 $packed.Length; Put-Number $fd 38 $dataOff; Put-Bytes $dft 16 $fd; $ver=0x01005000}
    else {$fd=[byte[]]::new(87); Put-Number $fd 0 $status 2; Put-Number $fd 2 $data.Length 8; Put-Number $fd 10 $packed.Length 8; Put-Number $fd 18 $dataOff 8; Put-Number $fd 58 $nameOff; Put-Number $fd 62 0 2; Put-Number $fd 85 0 2; Put-Bytes $dft $filesRel $fd; $ver=if($major -ge 17){0x020006a4}else{0x01006000}}
    $desc=[byte[]]::new($descSize); Put-Number $desc 12 $descSize; Put-Number $desc 20 $dftSize
    Put-Number $desc 28 1 $(if($major -ge 6){2}else{4}); Put-Number $desc 40 1; if($major -ge 6){Put-Number $desc 44 $filesRel}
    $head=[byte[]]::new(0x60); Put-Number $head 0 0x28635349; Put-Number $head 4 $ver; Put-Number $head 12 $descOff; Put-Number $head 16 $descSize
    return ,($head+$desc+$dft+$packed)
}

function New-IsPlain([bool]$unicode=$false) {
    $payload=[Text.Encoding]::ASCII.GetBytes('plain-data')
    if($unicode){$body=[byte[]](1,0,0,0); foreach($s in 'file','payload.txt','1',"$($payload.Length)"){ $body+=[Text.Encoding]::Unicode.GetBytes($s)+[byte[]](0,0) }}
    else {$body=[Text.Encoding]::ASCII.GetBytes("file`0payload.txt`01`0$($payload.Length)`0")}
    return ,(New-IsPe ($body+$payload) ([Text.Encoding]::ASCII.GetBytes('InstallShield.Setup')))
}

function New-IsEncoded([bool]$unicode=$false) {
$payload=[Text.Encoding]::ASCII.GetBytes('encoded-data'); $body=[byte[]]::new(46); Put-Text $body 0 $(if($unicode){'ISSetupStream'}else{'InstallShield'}); $body[13]=0; Put-Number $body 14 1 2; Put-Number $body 16 $(if($unicode){2}else{0})
if($unicode){
$name='payload.txt'; $nb=[Text.Encoding]::Unicode.GetBytes($name); $special=[byte[]](0xec,0xca,0x79,0xf8); $key=New-Object 'System.Collections.Generic.List[byte]'; $k=0; foreach($v in $nb){ if($v -ne 0){ [void]$key.Add([byte]($v -bxor $special[$k % 4])); $k++ } }
$m=[IO.MemoryStream]::new(); $z=[IO.Compression.DeflateStream]::new($m,[IO.Compression.CompressionMode]::Compress,$true); $z.Write($payload,0,$payload.Length); $z.Dispose(); $raw=$m.ToArray(); $enc=[byte[]]::new($raw.Length); $k=0; foreach($i in 0..($raw.Length-1)){ $x=$raw[$i] -bxor $key[$k % $key.Count]; $enc[$i]=[byte](($x -shr 4)-bor(($x-band 15)-shl 4)); $k++ }
$eh=[byte[]]::new(24); Put-Number $eh 0 $nb.Length; Put-Number $eh 4 2 2; Put-Number $eh 10 $enc.Length; Put-Number $eh 22 1 2; return ,(New-IsPe ($body+$eh+$nb+$enc))
}
$eh=[byte[]]::new(312); Put-Text $eh 0 'payload.txt'; Put-Number $eh 260 0; Put-Number $eh 268 $payload.Length; return ,(New-IsPe ($body+$eh+$payload))
}
function New-IsEncodedType6Large([int]$size) {
    $name='large.bin'; $nb=[Text.Encoding]::Unicode.GetBytes($name)
    $special=[byte[]](0xec,0xca,0x79,0xf8); $key=New-Object 'System.Collections.Generic.List[byte]'; $k=0
    foreach($v in $nb){ if($v -ne 0){ [void]$key.Add([byte]($v -bxor $special[$k % 4])); $k++ } }
    $payload=[byte[]]::new($size)
    for($i=0;$i -lt $payload.Length;$i++){ $payload[$i]=[byte]($i % 251) }
    $m=[IO.MemoryStream]::new(); $z=[IO.Compression.ZLibStream]::new($m,[IO.Compression.CompressionLevel]::Optimal,$true)
    $z.Write($payload,0,$payload.Length); $z.Dispose(); $raw=$m.ToArray(); $m.Dispose()
    $enc=[byte[]]::new($raw.Length); $k=0; $chunk=0
    for($i=0;$i -lt $raw.Length;$i++){
        $x=$raw[$i] -bxor $key[$k % $key.Count]
        $enc[$i]=[byte](($x -shr 4)-bor(($x-band 15)-shl 4))
        $k++; if($k -eq $key.Count){$k=0}; $chunk++; if($chunk -eq 1024){$chunk=0;$k=0}
    }
    $body=[byte[]]::new(46); Put-Text $body 0 'ISSetupStream'; $body[13]=0; Put-Number $body 14 1 2; Put-Number $body 16 3 2
    $eh=[byte[]]::new(24); Put-Number $eh 0 $nb.Length; Put-Number $eh 4 6 2; Put-Number $eh 10 $enc.Length; Put-Number $eh 22 1 2
    return ,(New-IsPe ($body+$eh+$nb+$enc))
}
function New-IsPlainLarge([int]$size) {
    $payload=[byte[]]::new($size)
    for($i=0;$i -lt $payload.Length;$i++){ $payload[$i]=[byte]($i % 251) }
    $body=[byte[]](1,0,0,0)
    foreach($s in 'file','large.bin','1',"$($payload.Length)") {
        $body+=[Text.Encoding]::Unicode.GetBytes($s)+[byte[]](0,0)
    }
    return ,(New-IsPe ($body+$payload) ([Text.Encoding]::ASCII.GetBytes('InstallShield.Setup')))
}
Verify-Package (New-Is3) @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('AIAIAIAIAIAIA') } 'is3'
Verify-Package (New-IsCab 5) @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'is5'
Verify-Package (New-IsCab 5 $false 'new') @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'is5z'
Verify-Package (New-IsCab 6) @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'is6'
Verify-Package (New-IsCab 6 $false 'old') @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'is6old'
Verify-Package (New-IsCab 6) @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'hdr' @{'пример1.cab'=(New-IsCab 6)}

# IS6 stores the physical data%u.cab number in FILEDESC.Volume. Keep a
# regression where the header points at data1.cab, matching Total Observer.
$volume1=New-IsCab 6
Put-Number $volume1 (0x60+0x300+8+85) 1 2
Verify-Package $volume1 @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'hdr' @{'пример1.cab'=$volume1}

# When the locally supplied regression sample is present, compare its decoded
# payloads against the known-good output from Total Observer.
$realSample=Join-Path $PSScriptRoot '..\src\webpconverter-win.exe'
if (Test-Path -LiteralPath $realSample) {
    $script:cases++
    $realDir=New-Item -ItemType Directory "$Root\пакет-$script:cases"
    $realNames=@('0x0409.ini','Webp Converter.msi','Setup.ini')
    & $Runner $Plugin $realSample $realDir.FullName @realNames
    if ($LASTEXITCODE) { throw "InstallShield regression sample failed ($LASTEXITCODE)" }
    $realHashes=@{
        '0x0409.ini'='089D3068E42958DD2C0AEC668E5B7E57B7584ACA5C77132B1BCBE3A1DA33EF54'
        'Webp Converter.msi'='F425D1B167B634C2ACDFC6AD279FFAE1AAB81366FF8082E71222021910E50B2A'
        'Setup.ini'='70B00EFD8A70E5561F69CD2D42317C19FFBF0630DF94E226E54D1B177A6468DA'
    }
    foreach ($name in $realNames) {
        $file=Join-Path $realDir.FullName $name
        if (!(Test-Path -LiteralPath $file) ||
            (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -cne $realHashes[$name]) {
            throw "InstallShield regression output mismatch ($name)"
        }
    }
}

# A type-6 stream larger than the historical 128 MiB in-memory limit. Total
# Observer decodes this as a stream, so keep the same behavior in the WCX.
$largeSize=129*1024*1024
$script:cases++
$largeDir=New-Item -ItemType Directory "$Root\пакет-$script:cases"
$largeFile=Join-Path $largeDir.FullName 'large.is6sfx.exe'
[IO.File]::WriteAllBytes($largeFile,(New-IsEncodedType6Large $largeSize))
& $Runner $Plugin $largeFile $largeDir.FullName 'large.bin'
if ($LASTEXITCODE) { throw "InstallShield large type-6 regression failed ($LASTEXITCODE)" }
$largeOutput=Join-Path $largeDir.FullName 'large.bin'
if (!(Test-Path -LiteralPath $largeOutput) ||
    (Get-Item -LiteralPath $largeOutput).Length -ne $largeSize ||
    (Get-FileHash -LiteralPath $largeOutput -Algorithm SHA256).Hash -cne
    '7922AD7408372EA096A7136AF57CCC0BF625008910E82D71E556ECFCCEC119AE') {
    throw 'InstallShield large type-6 output mismatch'
}

# The same boundary for an unencrypted plain-SFX member. This keeps the
# streaming copy path generic instead of tying it to a vendor sample.
$plainSize=129*1024*1024
$script:cases++
$plainDir=New-Item -ItemType Directory "$Root\пакет-$script:cases"
$plainFile=Join-Path $plainDir.FullName 'large-plain.exe'
[IO.File]::WriteAllBytes($plainFile,(New-IsPlainLarge $plainSize))
& $Runner $Plugin $plainFile $plainDir.FullName 'large.bin'
if ($LASTEXITCODE) { throw "InstallShield large plain-SFX regression failed ($LASTEXITCODE)" }
$plainOutput=Join-Path $plainDir.FullName 'large.bin'
if (!(Test-Path -LiteralPath $plainOutput) ||
    (Get-Item -LiteralPath $plainOutput).Length -ne $plainSize ||
    (Get-FileHash -LiteralPath $plainOutput -Algorithm SHA256).Hash -cne
    '7922AD7408372EA096A7136AF57CCC0BF625008910E82D71E556ECFCCEC119AE') {
    throw 'InstallShield large plain-SFX output mismatch'
}

# A file whose packed bytes cross from volume 0 into volume 1.
$split=New-IsCab 6
Put-Number $split (0x60+0x300+8) 1 2
$dataOff=0x60+0x300+512
Put-Number $split 0x1c 0 4
Put-Number $split 0x20 0 4
Put-Number $split 0x24 0 8
Put-Number $split 0x3c $dataOff 8
$splitMain=[byte[]]$split[0..($dataOff+4)]
$splitVolume=[byte[]]::new(0x68)
[Array]::Copy($split,0,$splitVolume,0,0x60)
Put-Number $splitVolume 0x1c 0 4
Put-Number $splitVolume 0x20 0 4
Put-Number $splitVolume 0x24 0 8
Put-Number $splitVolume 0x3c 0x60 8
[Array]::Copy($split,($dataOff+5),$splitVolume,0x60,8)
Verify-Package $splitMain @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'cab' @{'пример1.cab'=$splitVolume}

# The legacy IS5 descriptor uses a different status layout, so keep a
# cross-volume regression for that reader too.
$split5=New-IsCab 5
Put-Number $split5 (0x60+0x300+16+8) 1 2
Put-Number $split5 0x1c 0 4
Put-Number $split5 0x20 0 4
Put-Number $split5 0x24 0 4
Put-Number $split5 0x30 $dataOff 4
$split5Main=[byte[]]$split5[0..($dataOff+4)]
$split5Volume=[byte[]]::new(0x68)
[Array]::Copy($split5,0,$split5Volume,0,0x60)
Put-Number $split5Volume 0x1c 0 4
Put-Number $split5Volume 0x20 0 4
Put-Number $split5Volume 0x24 0 4
Put-Number $split5Volume 0x30 0x60 4
[Array]::Copy($split5,($dataOff+5),$split5Volume,0x60,8)
Verify-Package $split5Main @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'cab' @{'пример1.cab'=$split5Volume}

# A compressed ZData stream can cross the same volume boundary.
$splitZ=New-IsCab 6 $false 'new'
Put-Number $splitZ (0x60+0x300+8) 5 2
Put-Number $splitZ 0x1c 0 4
Put-Number $splitZ 0x20 0 4
Put-Number $splitZ 0x24 0 8
Put-Number $splitZ 0x3c $dataOff 8
$splitZMain=[byte[]]$splitZ[0..($dataOff+4)]
$zrem=$splitZ.Length-($dataOff+5)
$splitZVolume=[byte[]]::new(0x60+$zrem)
[Array]::Copy($splitZ,0,$splitZVolume,0,0x60)
Put-Number $splitZVolume 0x1c 0 4
Put-Number $splitZVolume 0x20 0 4
Put-Number $splitZVolume 0x24 0 8
Put-Number $splitZVolume 0x3c 0x60 8
[Array]::Copy($splitZ,($dataOff+5),$splitZVolume,0x60,$splitZ.Length-($dataOff+5))
Verify-Package $splitZMain @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'cab' @{'пример1.cab'=$splitZVolume}
Verify-Package (New-IsCab 6 $false 'none' $true) @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'is6enc'
Verify-Package (New-IsCab 17 $true) @('payload','payload\hello.txt') @{'payload\hello.txt'=[Text.Encoding]::ASCII.GetBytes('InstallShield')} 'is17'
Verify-Package (New-IsPlain) @('payload.txt') @{'payload.txt'=[Text.Encoding]::ASCII.GetBytes('plain-data')} 'issfx'
Verify-Package (New-IsPlain $true) @('payload.txt') @{'payload.txt'=[Text.Encoding]::ASCII.GetBytes('plain-data')} 'issfxw'
Verify-Package (New-IsEncoded) @('payload.txt') @{'payload.txt'=[Text.Encoding]::ASCII.GetBytes('encoded-data')} 'isenc'
Verify-Package (New-IsEncoded $true) @('payload.txt') @{'payload.txt'=[Text.Encoding]::ASCII.GetBytes('encoded-data')} 'isencw'

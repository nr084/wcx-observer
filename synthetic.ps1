# WCX integration tests. All fixtures and outputs live under the build directory.
param($Runner,$Plugin,$Root)
$ErrorActionPreference='Stop'
$script:cases=0
function Put-Text($b,$at,$text) { [Text.Encoding]::ASCII.GetBytes($text).CopyTo($b,$at) }
function Put-Number($b,$at,[uint64]$n,$width=4) {
    [Array]::Copy([BitConverter]::GetBytes($n),0,$b,$at,$width)
}
function Verify-Package([byte[]]$bytes,[string[]]$names=@(),$check=@{},$suffix='pkg',$siblings=@{}) {
    $script:cases++
    $dir=New-Item -ItemType Directory "$Root\пакет-$script:cases"
    $file="$dir\пример.$suffix"
    foreach($side in $siblings.Keys){[IO.File]::WriteAllBytes("$dir\$side",$siblings[$side])}
    [IO.File]::WriteAllBytes($file,$bytes)
    $dest=if($names.Count){$dir.FullName}else{'bad'}
    & $Runner $Plugin $file $dest @names
    if($LASTEXITCODE){throw "Case $script:cases failed ($names)"}
    foreach($name in $names){
        if(!(Test-Path -LiteralPath "$dir\$name")){throw "Missing $name"}
    }
    foreach($name in $check.Keys){
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes("$dir\$name")) -cne
           [Convert]::ToBase64String($check[$name])){throw "Content mismatch $name"}
    }
    if(Get-ChildItem $dir -Recurse -Filter '*.tmp'){throw 'Temporary file left after cancellation'}
}
function Pack-Gzip([byte[]]$bytes) {
    $m=[IO.MemoryStream]::new()
    $g=[IO.Compression.GZipStream]::new($m,[IO.Compression.CompressionLevel]::Fastest)
    $g.Write($bytes,0,$bytes.Length)
    $g.Dispose()
    return ,$m.ToArray()
}
function Tar-Header($name,$type='0') {
    $b=[byte[]]::new(512)
    Put-Text $b 0 $name
    Put-Text $b 124 '00000000000'
    Put-Text $b 148 '        '
    Put-Text $b 156 $type
    $sum=($b | Measure-Object -Sum).Sum
    Put-Text $b 148 ([Convert]::ToString([int]$sum,8).PadLeft(6,'0'))
    $b[154]=0
    return ,$b
}
foreach($s in 'PK123456','ADB.1234','[Flatpak Ref]','EAPI=8  ','ordinary tar','!<arch>'){
    Verify-Package ([Text.Encoding]::ASCII.GetBytes($s))
}
foreach($n in 0..7){ Verify-Package ([byte[]]::new($n)) }
$sq=[byte[]]::new(160)
Put-Text $sq 0 'hsqs'
foreach($pair in @(@(4,2),@(12,4096),@(20,4),@(22,12),@(28,4),@(40,128),@(64,96),@(72,110))){
    Put-Number $sq $pair[0] $pair[1] 2
}
foreach($codec in 1..6){
    $sq[20]=$codec
    Verify-Package $sq @('info.txt','filesystem.squashfs') @{'filesystem.squashfs'=[byte[]]$sq[0..127]}
}
foreach($i in 0,4,13,20,22,28,40,64,72){
    $bad=$sq.Clone()
    $bad[$i]=255
    if($i -eq 4){$bad[$i]=0}
    Verify-Package $bad
}
foreach($class in 1,2){
    $elf=[byte[]]::new(128)
    Put-Text $elf 1 'ELF'
    Put-Text $elf 8 'AI'
    $elf[0]=127
    $elf[4]=$class
    $elf[5]=$elf[6]=1
    $elf[10]=2
    if($class -eq 1){ $elf[32]=88; $elf[46]=40; $elf[48]=1 }
    else{ $elf[40]=64; $elf[58]=64; $elf[60]=1 }
    Verify-Package ($elf+$sq) @('info.txt','runtime.elf','filesystem.squashfs') @{'runtime.elf'=$elf}
    Verify-Package $elf
    foreach($i in 4,5,8,10,32,40,46,48,58,60){
        if(!$elf[$i]){continue}
        $bad=$elf.Clone()
        $bad[$i]=255
        Verify-Package ($bad+$sq)
    }
}
$iso=[byte[]]::new(34816)
[Array]::Copy($elf,$iso,64)
$iso[10]=1
$iso[32768]=$iso[32774]=1
Put-Text $iso 32769 'CD001'
Verify-Package $iso @('info.txt','filesystem.iso') @{'filesystem.iso'=$iso}
$iso[32770]=0
Verify-Package $iso
$ctrl=Pack-Gzip (Tar-Header '.PKGINFO')
$sig=Pack-Gzip ((Tar-Header 'pax' 'x')+(Tar-Header '.SIGN.RSA.test'))
$data=Pack-Gzip ([byte[]]::new(1024))
Verify-Package ($ctrl+$data) @('control.tar.gz','data.tar.gz') @{'control.tar.gz'=$ctrl;'data.tar.gz'=$data}
Verify-Package ($sig+$ctrl+$data) @('signature.tar.gz','control.tar.gz','data.tar.gz') @{'signature.tar.gz'=$sig;'control.tar.gz'=$ctrl}
Verify-Package ($sig+$sig+$data)
Verify-Package ($sig+$data)
Verify-Package $ctrl
Verify-Package ($ctrl+$data[0..9])
Verify-Package ($ctrl+(Pack-Gzip ([byte[]]::new(32))))
Verify-Package ($ctrl+([byte[]]::new(128)))
Verify-Package ((Pack-Gzip (Tar-Header 'ordinary'))+$data)
$bad=$ctrl.Clone()
$bad[-8]=$bad[-8] -bxor 1
Verify-Package ($bad+$data)
$bad=Tar-Header '.PKGINFO'
$bad[148]=0
Verify-Package ((Pack-Gzip $bad)+$data)
# Minimal GVariant envelope with a{sv} metadata and one string.
$flat=[byte[]]::new(128)
Put-Text $flat 0 'flatpak'
$flat[8]=1
$flat[10]=137
$flat[11]=229
$flat[13]=117
$flat[14]=8
Put-Text $flat 16 'ref'
Put-Text $flat 24 'app/test/x86_64/stable'
$flat[48]=115
$flat[49]=4
$flat[50]=15
$flat[51]=50
([byte[]](115,112,110,96,64,52)).CopyTo($flat,122)
Verify-Package $flat @('info.txt','ref.txt') @{'ref.txt'=[byte[]]$flat[24..45]}
foreach($i in 8,14,16,48,49,50,51,122,125,127){
    $bad=$flat.Clone()
    $bad[$i]=255
    Verify-Package $bad
}
$rpm=[byte[]]::new(128)
([byte[]](237,171,238,219)).CopyTo($rpm,0)
foreach($i in 96,112){([byte[]](142,173,232,1)).CopyTo($rpm,$i)}
foreach($suffix in '.gz','.xz','.bz2','.zst','.lzma',''){
    $payload=switch($suffix){
        '.gz' {31,139,8,0,0,0}
        '.xz' {253,55,122,88,90,0}
        '.bz2' {66,90,104,57,0,0}
        '.zst' {40,181,47,253,0,0}
        '.lzma' {93,0,0,0,0,0}
        default {48,55,48,55,48,49}
    }
    Verify-Package ($rpm+$payload) @("payload.cpio$suffix") @{"payload.cpio$suffix"=[byte[]]$payload}
}
Verify-Package $rpm
$rpm[120]=255
Verify-Package ($rpm+$payload)
$deb=[byte[]]::new(72)
Put-Text $deb 0 ("!<arch>"+[char]10)
Put-Text $deb 8 ('debian-binary/'.PadRight(16)+'0'.PadRight(32)+'4'.PadRight(10)+[char]96+[char]10)
Put-Text $deb 68 ('2.0'+[char]10)
Verify-Package $deb @('debian-binary') @{'debian-binary'=[byte[]]$deb[68..71]}
$member=[byte[]]::new(62)
Put-Text $member 0 ('data.tar.zst/'.PadRight(16)+'0'.PadRight(32)+'1'.PadRight(10)+[char]96+[char]10+'x'+[char]10)
Verify-Package ($deb+$member) @('debian-binary','data.tar.zst') @{'data.tar.zst'=[byte[]]@(120)}
foreach($name in '../outside','NUL','aux.txt','CoM1','bad:stream','a\b','bad.','/root','padding'){
    $script:cases++
    $bad=$member.Clone()
    Put-Text $bad 0 $name.PadRight(16)
    if($name -eq 'padding'){ $bad[61]=42 }
    $file="$Root\bad-member.pkg"
    [IO.File]::WriteAllBytes($file,($deb+$bad))
    & $Runner $Plugin $file bad-member
    if($LASTEXITCODE){throw "Accepted invalid archive member $name"}
}
foreach($i in 8,24,56,66,68){
    $bad=$deb.Clone()
    $bad[$i]=255
    Verify-Package $bad
}
. "$PSScriptRoot\tests\disc.ps1"
. "$PSScriptRoot\tests\observer.ps1"
. "$PSScriptRoot\tests\payload.ps1"
. "$PSScriptRoot\tests\rpm.ps1"
. "$PSScriptRoot\tests\pdf.ps1"
. "$PSScriptRoot\tests\mac.ps1"
. "$PSScriptRoot\tests\ports.ps1"
. "$PSScriptRoot\tests\installshield.ps1"
Write-Output "$script:cases synthetic cases passed for $Plugin"

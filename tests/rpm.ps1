# Large gzip RPM: tiny compressed input with 17 MiB of file data.
# A metadata-only listing must succeed even when a trailer is corrupt.
function Set-BigEndian($buf,$offset,[uint32]$value){
    $v=[BitConverter]::GetBytes($value)
    [array]::Reverse($v)
    $v.CopyTo($buf,$offset)
}
$store=[byte[]]::new(26)
Set-BigEndian $store 0 17MB
$store[4]=129
$store[5]=164
Put-Text $store 10 'test.bin'
Put-Text $store 19 '/data/'
$header=[byte[]]::new(208)
[Array]::Copy($rp,0,$header,0,128)
Set-BigEndian $header 120 5
Set-BigEndian $header 124 $store.Length
$off=128
foreach($tag in @(@(1028,4,0),@(1030,3,4),@(1116,4,6),@(1117,8,10),@(1118,8,19))){
    foreach($value in ($tag+1)){Set-BigEndian $header $off $value; $off+=4}
}
$head=New-CpioEntry './data/test.bin'
Put-Text $head 54 '01100000'
$trailer=New-CpioEntry 'TRAILER!!!' '' 0
$stream=[IO.MemoryStream]::new()
$gzip=[IO.Compression.GZipStream]::new($stream,[IO.Compression.CompressionLevel]::Fastest,$true)
$gzip.Write($head,0,$head.Length)
$block=[byte[]]::new(1MB)
$block[27]=123
foreach($i in 1..17){$gzip.Write($block,0,$block.Length)}
$gzip.Write($trailer,0,$trailer.Length)
$gzip.Dispose()
$blob=$stream.ToArray()
$stream.Dispose()
$package=[byte[]]($header+$store+$blob)
Verify-Package $package @('payload.cpio.gz','payload','payload\data','payload\data\test.bin') @{'payload.cpio.gz'=$blob} 'rpm'
$actual=[IO.File]::ReadAllBytes("$Root\пакет-$script:cases\payload\data\test.bin")
if($actual.Length -ne 17MB -or $actual[16MB+27] -ne 123){throw 'Wrong large RPM data'}
$actual=$null
$package[-8]=$package[-8] -bxor 1
$broken="$Root\broken.rpm"
[IO.File]::WriteAllBytes($broken,$package)
& $Runner $Plugin $broken 'bench' '4'
if($LASTEXITCODE){throw 'Eager decoding of RPM data'}
& $Runner $Plugin $broken 'bad-payload'
if($LASTEXITCODE){throw 'Bad RPM checksum was ignored'}
if(Get-ChildItem $env:TEMP -Filter 'wcx-rpm-*.tmp'){throw 'Scratch file leak'}
Set-BigEndian $store 6 0xffffffffu
Verify-Package ($header+$store+$blob) @('payload.cpio.gz') @{'payload.cpio.gz'=$blob} 'rpm'

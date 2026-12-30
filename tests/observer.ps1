# Tests of new readers through their exported WCX API. No installer is run.
$ascii=[Text.Encoding]::ASCII
$msg="From: demo@invalid.example\r\nSubject: sample\r\nContent-Type: text/plain\r\n\r\nbody".Replace('\r', [string][char]13).Replace('\n',[string][char]10)
$mailBytes=$ascii.GetBytes($msg)
Verify-Package $mailBytes @('headers.txt','part-0001.txt') @{'part-0001.txt'=$ascii.GetBytes('body')} 'eml'
$mime=@(
    'MIME-Version: 1.0','Content-Type: multipart/mixed; boundary="b"','',
    '--b','Content-Type: text/plain','Content-Transfer-Encoding: quoted-printable','','one=20two',
    '--b','Content-Type: application/octet-stream','Content-Transfer-Encoding: base64',
    'Content-Disposition: attachment; filename="payload.bin"','','AAECAw==','--b--',''
) -join [Environment]::NewLine
Verify-Package ($ascii.GetBytes($mime)) @('headers.txt','part-0001.txt','payload.bin') @{'payload.bin'=[byte[]](0,1,2,3);'part-0001.txt'=$ascii.GetBytes('one two')} 'mht'
Verify-Package ($ascii.GetBytes($mime.Replace('AAECAw==','!!'))) @() @{} 'eml'
$mbox=('From unit Thu Jan  1 00:00:00 1970'+[Environment]::NewLine+$msg+[Environment]::NewLine)*2
Verify-Package ($ascii.GetBytes($mbox)) @('message-000001.eml','message-000002.eml') @{'message-000001.eml'=$ascii.GetBytes($msg+[Environment]::NewLine)} 'mbox'
$tbb=[byte[]]::new(56+$mailBytes.Length)
([byte[]](32,6,121,25,8,0,0,0,33,9,112,25,48)).CopyTo($tbb,0)
Put-Number $tbb 44 $mailBytes.Length
$mailBytes.CopyTo($tbb,56)
Verify-Package $tbb @('message-000001.eml') @{'message-000001.eml'=$mailBytes} 'tbb'
$tbb[44]=255
Verify-Package $tbb
Verify-Package ($ascii.GetBytes('!BDNxxxx'))
function New-TestZip($manifest,$filename) {
    $stream=[IO.MemoryStream]::new()
    $zip=[IO.Compression.ZipArchive]::new($stream,[IO.Compression.ZipArchiveMode]::Create,$true)
    foreach($member in $manifest,$filename){
        $s=$zip.CreateEntry($member).Open()
        $s.Write($mailBytes,0,$mailBytes.Length)
        $s.Dispose()
    }
    $zip.Dispose()
    return ,$stream.ToArray()
}
Verify-Package (New-TestZip 'AppxManifest.xml' 'Assets/журнал.txt') @('AppxManifest.xml','Assets','Assets\журнал.txt') @{'Assets\журнал.txt'=$mailBytes} 'msix'
Verify-Package (New-TestZip 'AppxMetadata/AppxBundleManifest.xml' 'app.msix') @('AppxMetadata','AppxMetadata\AppxBundleManifest.xml','app.msix')
Verify-Package (New-TestZip 'plain.xml' 'other.txt')
Verify-Package (New-TestZip 'AppxManifest.xml' '../escape')
# Minimal raw ext file systems. The directory uses legacy pointers and the file
# switches between an ext3 inode and a logical extent, with a leading hole.
$fs=[byte[]]::new(32*1024)
Put-Number $fs 1024 8
Put-Number $fs 1028 32
Put-Number $fs 1064 8
Put-Number $fs 1080 0xef53 2
Put-Number $fs 1116 4
Put-Number $fs 2056 4
$inode=4096+128
$fs[$inode+1]=64
Put-Number $fs ($inode+4) 1024
Put-Number $fs ($inode+40) 6
$inode+=128
$fs[$inode+1]=128
Put-Number $fs ($inode+4) 7
Put-Number $fs ($inode+40) 7
Put-Number $fs 6144 3
Put-Number $fs 6148 1024 2
$fs[6150]=5
Put-Text $fs 6152 'hello'
Put-Text $fs 7168 'content'
Verify-Package $fs @('hello') @{'hello'=$ascii.GetBytes('content')} 'img'
. "$PSScriptRoot\img.ps1"
$b=[byte[]]::new(512+$fs.Length)
$b[450]=131
Put-Number $b 454 1
Put-Number $b 510 0xaa55 2
$fs.CopyTo($b,512)
Verify-Package $b @('hello') @{'hello'=$ascii.GetBytes('content')} 'img'
Put-Number $fs ($inode+4) 1031
Put-Number $fs ($inode+32) 0x80000
Put-Number $fs ($inode+40) 0xf30a 2
Put-Number $fs ($inode+42) 1 2
Put-Number $fs ($inode+44) 4 2
Put-Number $fs ($inode+52) 1
Put-Number $fs ($inode+56) 1 2
Put-Number $fs ($inode+60) 7
Verify-Package $fs @('hello') @{'hello'=[byte[]]([byte[]]::new(1024)+$ascii.GetBytes('content'))} 'img'
$fs[$inode+60]=200
Verify-Package $fs
# The ISO array is created earlier by disc.ps1.
$expectIso=@{'HELLO.TXT'=$ascii.GetBytes('content')}
$cue=$ascii.GetBytes('FILE "track.bin" BINARY'+[Environment]::NewLine+' TRACK 01 MODE1/2048'+[Environment]::NewLine+' INDEX 01 00:00:00')
Verify-Package $cue @('HELLO.TXT') $expectIso 'cue' @{'track.bin'=$iso}
Verify-Package $cue @() @{} 'cue'
$mds=[byte[]]::new(96)
Put-Text $mds 0 'MEDIA DESCRIPTOR'
Verify-Package $mds @('HELLO.TXT') $expectIso 'mds' @{'пример.mdf'=$iso}
Verify-Package $iso @('HELLO.TXT') $expectIso 'mdf'
$nrg=[byte[]]::new(4096+$iso.Length+36)
$iso.CopyTo($nrg,4096)
$idx=4096+$iso.Length
Put-Text $nrg $idx 'ETNF'
$nrg[$idx+7]=20
$nrg[$idx+10]=16
Put-Text $nrg ($idx+28) 'NERO'
$nrg[$idx+33]=1
$nrg[$idx+34]=16
Verify-Package $nrg @('HELLO.TXT') $expectIso 'nrg'
$isz=[byte[]]::new(51+$iso.Length)
Put-Text $isz 0 'IsZ!'
$isz[4]=48
$isz[5]=1
$isz[11]=8
$isz[12]=32
$isz[25]=1
$isz[31]=1
$isz[33]=3
$isz[35]=48
$isz[43]=51
$iso.CopyTo($isz,51)
$isz[48]=182
$isz[49]=140
$isz[50]=228
Verify-Package $isz @('HELLO.TXT') $expectIso 'isz'
$isz[16]=1
Verify-Package $isz
# Non-executable PE-like data sections and overlays.
$pe=[byte[]]::new(1024)
Put-Text $pe 0 'MZ'
$pe[60]=128
Put-Text $pe 128 'PE'
$pe[134]=1
Put-Number $pe 168 512
Put-Number $pe 172 512
# Known CRC32 is generated from a ZIP stored by the .NET runtime.
function Test-Crc32([byte[]]$data){
    $m=[IO.MemoryStream]::new()
    $z=[IO.Compression.ZipArchive]::new($m,[IO.Compression.ZipArchiveMode]::Create,$true)
    $stream=$z.CreateEntry('x').Open()
    $stream.Write($data,0,$data.Length)
    $stream.Dispose()
    $z.Dispose()
    return [BitConverter]::ToUInt32($m.ToArray(),14)
}
$sf=[byte[]]::new(32768+12+24+8)
Put-Text $sf 0 'MZ'
([byte[]](224,225,226,227,228,229,230,231,1)).CopyTo($sf,32768)
Put-Text $sf 32780 'readme.txt'
$sf[32796]=8
([byte[]](0,4,130,36,37,143,128,127)).CopyTo($sf,32804)
Verify-Package $sf @('readme.txt') @{'readme.txt'=$ascii.GetBytes('AIAIAIAIAIAIA')}
$gea=[byte[]]::new(114)
Put-Text $gea 0 'GEA'
$gea[10]=1
$gea[24]=1
$gea[26]=102
$gea[38]=28
$gea[42]=114
$gea[84]=7
$gea[88]=12
Put-Text $gea 96 'hello'
$gea[103]=7
Put-Text $gea 107 'content'
Verify-Package $gea @('hello') @{'hello'=$ascii.GetBytes('content')}
Verify-Package ($pe+$gea) @('hello') @{'hello'=$ascii.GetBytes('content')}
$geabad=$gea.Clone()
$geabad[103]=255
$geabad[88]=250
Verify-Package $geabad

# LZGE test with two single-bit literals (A/B), a two-symbol pre-tree
# and an uncompressed file index. The bit counts include unused slots.
$bits='00010'+'0010'+'11'+('0'*18)+('0'*65)+'11'+('0'*(365-67))+'0101010'
$bits+='0'*8
$packed=[byte[]]::new([math]::Floor($bits.Length/8))
for($j=0;$j -lt $packed.Length;$j++){ $packed[$j]=[Convert]::ToByte($bits.Substring($j*8,8),2) }
$geaz=[byte[]]::new(107+$packed.Length)
[Array]::Copy($gea,$geaz,107)
$geaz[71]=1
$geaz[88]=5+$packed.Length
$geaz[42]=$geaz.Length
$geaz[102]=16
$geaz[103]=$packed.Length
$packed.CopyTo($geaz,107)
Verify-Package $geaz @('hello') @{'hello'=$ascii.GetBytes('ABABABA')}
# Classic Wise stream with a CRC trailer.
$wisePE=$pe.Clone()
Put-Text $wisePE 530 'Wise Installer'
$m=[IO.MemoryStream]::new()
$deflate=[IO.Compression.DeflateStream]::new($m,[IO.Compression.CompressionLevel]::Optimal)
$deflate.Write($mailBytes,0,$mailBytes.Length)
$deflate.Dispose()
Verify-Package ($wisePE+$m.ToArray()+[BitConverter]::GetBytes([uint32](Test-Crc32 $mailBytes))) @('file-00000.bin') @{'file-00000.bin'=$mailBytes}
# Setup Factory 7 with an encoded bootstrapper and a DCL-compressed resource.
$sf7=[byte[]]::new(1024+9+4+200+4+268+8)
$pe.CopyTo($sf7,0)
[Array]::Copy($sf,32768,$sf7,1024,8)
Put-Number $sf7 1033 200
Put-Number $sf7 1237 1
Put-Text $sf7 1241 'test.txt'
Put-Number $sf7 1501 8
[Array]::Copy($sf,32804,$sf7,1509,8)
Verify-Package $sf7 @('irsetup.exe','test.txt') @{'test.txt'=$ascii.GetBytes('AIAIAIAIAIAIA')}

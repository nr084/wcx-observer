# Called from synthetic.ps1. Generate small sector-level ISO fixtures in memory.
function Set-Record($b,$at,$sector,$size,$flags,[byte[]]$id,[byte[]]$extra=@()){
    $length=33+$id.Length+1-($id.Length%2)
    [Array]::Clear($b,$at,($length+$extra.Length))
    $b[$at]=$length+$extra.Length
    Put-Number $b ($at+2) $sector
    Put-Number $b ($at+10) $size
    $b[$at+25]=$flags
    $b[$at+32]=$id.Length
    $id.CopyTo($b,$at+33)
    $extra.CopyTo($b,$at+$length)
}
function Verify-Iso($bytes) {
    Verify-Package $bytes @('HELLO.TXT') @{'HELLO.TXT'=$payload}
}
$iso=[byte[]]::new(32*2048)
$pvd=16*2048
$rootOffset=20*2048
$file=$rootOffset+68
$payload=[Text.Encoding]::ASCII.GetBytes('content')
$id=[Text.Encoding]::ASCII.GetBytes('HELLO.TXT;1')
$iso[$pvd]=1
Put-Text $iso ($pvd+1) 'CD001'
$iso[$pvd+6]=1
Put-Number $iso ($pvd+128) 2048 2
Set-Record $iso ($pvd+156) 20 2048 2 @(0)
Set-Record $iso $rootOffset 20 2048 2 @(0)
Set-Record $iso ($rootOffset+34) 20 2048 2 @(1)
Set-Record $iso $file 21 7 0 $id
$payload.CopyTo($iso,21*2048)
Verify-Iso $iso
$gap=[byte[]]::new(182*2048)
$iso.CopyTo($gap,150*2048)
Verify-Iso $gap
$b=$iso.Clone()
Set-Record $b ($file+44) 21 7 0 ([Text.Encoding]::ASCII.GetBytes('hello.txt;1'))
Verify-Package $b @('HELLO.TXT','hello.txt~1') @{'hello.txt~1'=$payload}
$b=$iso.Clone()
Put-Number $b ($file+10) 2055
$b[$file+26]=$b[$file+27]=1
$payload.CopyTo($b,23*2048)
Verify-Package $b @('HELLO.TXT') @{'HELLO.TXT'=[byte[]]($payload+[byte[]]::new(2041)+$payload)}
foreach($layout in @(@(2352,16),@(2352,24),@(2336,8),@(2448,16),@(2448,24),@(2336,0))){
    $raw=[byte[]]::new(32*$layout[0])
    for($i=0;$i -lt 32;$i++){[Array]::Copy($iso,2048*$i,$raw,$layout[0]*$i+$layout[1],2048)}
    Verify-Iso $raw
}
foreach($block in 512,1024){
    $b=$iso.Clone()
    Put-Number $b ($pvd+128) $block 2
    Put-Number $b ($pvd+158) ($rootOffset/$block)
    Put-Number $b ($file+2) (21*2048/$block)
    Verify-Iso $b
}
$hs=$iso.Clone()
[Array]::Clear($hs,$pvd,2048)
$hs[$pvd+8]=1
Put-Text $hs ($pvd+9) 'CDROM'
Put-Number $hs ($pvd+136) 2048 2
Set-Record $hs ($pvd+180) 20 2048 2 @(0)
$hs[$pvd+204]=2
Verify-Iso $hs
foreach ($level in '@','C','E'){
    $j=$iso.Clone()
    $svd=$pvd+2048
    [Array]::Copy($j,$pvd,$j,$svd,2048)
    $j[$svd]=2
    Put-Text $j ($svd+88) "%/$level"
    Set-Record $j $file 21 7 0 ([Text.Encoding]::BigEndianUnicode.GetBytes('Диск.txt;1'))
    Verify-Package $j @('Диск.txt') @{'Диск.txt'=$payload}
}
$b=$iso.Clone()
[Array]::Copy($b,$pvd,$b,($pvd+2048),2048)
$b[$pvd+2048]=$b[$pvd+2054]=2
Verify-Iso $b
$b=$iso.Clone()
Set-Record $b $file 21 3 128 $id
Set-Record $b ($file+44) 24 4 0 $id
Put-Text $b (24*2048) 'tent'
Verify-Iso $b
$b=$iso.Clone()
Set-Record $b $file 21 0 0 $id
Verify-Package $b @('HELLO.TXT') @{'HELLO.TXT'=[byte[]]::new(0)}
# Rock Ridge direct NM, continuation area, symlink omission and zisofs.
$rr=$iso.Clone()
Set-Record $rr $rootOffset 20 2048 2 @(0) @(83,80,7,1,190,239,0,0)
Set-Record $rr ($rootOffset+42) 20 2048 2 @(1)
$nm=[byte[]](@(78,77,13,1,0)+[Text.Encoding]::ASCII.GetBytes('Long.txt'))
Set-Record $rr ($file+8) 21 7 0 $id $nm
Verify-Package $rr @('Long.txt') @{'Long.txt'=$payload}
$b=$rr.Clone()
$ce=[byte[]]::new(28)
Put-Text $ce 0 'CE'
$ce[2]=28
$ce[3]=1
$ce[4]=25
$ce[20]=$nm.Length
$nm.CopyTo($b,25*2048)
Set-Record $b ($file+8) 21 7 0 $id $ce
Verify-Package $b @('Long.txt') @{'Long.txt'=$payload}
$ce.CopyTo($b,25*2048)
$ce[20]=28
$ce.CopyTo($b,25*2048)
Set-Record $b ($file+8) 21 7 0 $id $ce
Verify-Package $b
$b=$rr.Clone()
Set-Record $b ($file+8+$rr[$file+8]) 21 7 0 $id @(83,76,5,1,0)
Verify-Package $b @('Long.txt')
$b=$rr.Clone()
$m=[IO.MemoryStream]::new()
$z=[IO.Compression.ZLibStream]::new($m,[IO.Compression.CompressionLevel]::Optimal)
$z.Write($payload,0,7)
$z.Dispose()
$zip=$m.ToArray()
$base=21*2048
([byte[]](55,228,83,150,201,219,214,7,7,0,0,0,4,15,0,0)).CopyTo($b,$base)
Put-Number $b ($base+16) 24
Put-Number $b ($base+20) (24+$zip.Length)
$zip.CopyTo($b,$base+24)
Set-Record $b ($file+8) 21 (24+$zip.Length) 0 $id @(90,70,16,1,112,122,4,15,7,0,0,0,0,0,0,7)
Verify-Iso $b
# BIOS + EFI entries in one El Torito catalog.
$b=$iso.Clone()
Put-Text $b ($pvd+2049) 'CD001'
Put-Text $b ($pvd+2055) 'EL TORITO SPECIFICATION'
$b[$pvd+2119]=22
$cat=22*2048
$b[$cat]=1
Put-Number $b ($cat+28) 0x55aa 2
Put-Number $b ($cat+30) 0xaa55 2
$b[$cat+64]=145
$b[$cat+65]=239
$b[$cat+66]=1
foreach($at in 32,96){
    $b[$cat+$at]=136
    $b[$cat+$at+6]=1
    $b[$cat+$at+8]=21
}
Verify-Package $b @('HELLO.TXT','[BOOT]','[BOOT]\01-BIOS.img','[BOOT]\02-EFI.img') @{'[BOOT]\01-BIOS.img'=[byte[]]$b[43008..43519]}
# CSO v1, both raw and deflated blocks.
foreach($raw in $false,$true){
    $b=[byte[]]::new(70000)
    Put-Text $b 0 'CISO'
    $b[4]=24
    Put-Number $b 8 $iso.Length 8
    Put-Number $b 16 2048
    $b[20]=1
    $pos=156
    for($i=0;$i -lt 32;$i++){
        Put-Number $b (24+4*$i) $pos
        if($raw){
            $b[27+4*$i]=128
            [Array]::Copy($iso,$i*2048,$b,$pos,2048)
            $pos+=2048
        }else{
            $m=[IO.MemoryStream]::new()
            $def=[IO.Compression.DeflateStream]::new($m,[IO.Compression.CompressionLevel]::Fastest)
            $def.Write($iso,$i*2048,2048)
            $def.Dispose()
            $m.ToArray().CopyTo($b,$pos)
            $pos+=$m.ToArray().Length
        }
    }
    Put-Number $b 152 $pos
    Verify-Iso $b
    $b[20]=2
    Verify-Package $b
}
foreach($offset in ($pvd+1),($pvd+129),($pvd+158),($file+2),($file+32),($file+26),($file+25)){
    $b=$iso.Clone()
    $b[$offset]=255
    Verify-Package $b
}
foreach($unsafe in '..','../escape','C:bad','A\B','CON','nul.txt','bad|name'){
    $b=$iso.Clone()
    Set-Record $b ($file+44) 21 7 0 ([Text.Encoding]::ASCII.GetBytes($unsafe))
    Verify-Iso $b
}
# UDF-only fixture generated with pycdlib. See make_udf.py.
$src=[IO.File]::OpenRead("$PSScriptRoot\udf.iso.gz")
$gzip=[IO.Compression.GZipStream]::new($src,[IO.Compression.CompressionMode]::Decompress)
$m=[IO.MemoryStream]::new()
try { $gzip.CopyTo($m) } finally { $gzip.Dispose() }
$udf=$m.ToArray()
$expect=[Text.Encoding]::ASCII.GetBytes('Hello, world!'*7000)
Verify-Package $udf @('УДФ','УДФ\тест.txt') @{'УДФ\тест.txt'=$expect}
[Array]::Copy($udf,16*2048,$udf,18*2048,3*2048)
[Array]::Copy($iso,$pvd,$udf,$pvd,2048)
[Array]::Clear($udf,17*2048,2048)
$udf[17*2048]=255
Put-Text $udf (17*2048+1) 'CD001'
Verify-Package $udf @('УДФ','УДФ\тест.txt') @{'УДФ\тест.txt'=$expect}




# WCX listing, extraction, test mode, cancellation and repeated opening.
function Put-BigNumber($b,$at,[uint64]$n,$width=8) {
 $bytes=[BitConverter]::GetBytes($n)
 [Array]::Reverse($bytes)
 [Array]::Copy($bytes,$bytes.Length-$width,$b,$at,$width)
}

$abc=$ascii.GetBytes('abc')
$ok=@{'ok.txt'=$abc}
$vp=[byte[]]::new(151)
Put-Text $vp 0 VPVP
$vp[4]=2;$vp[8]=19;$vp[12]=3
Put-Text $vp 16 abc
Put-Text $vp 27 root
$vp[63]=16;$vp[67]=3
Put-Text $vp 71 ok.txt
Put-Text $vp 115 '..'
Verify-Package $vp @('root','root\ok.txt') @{'root\ok.txt'=$abc} vp
$vp[8]=250
Verify-Package $vp
$pak=[byte[]]::new(79)
Put-Text $pak 0 PACK
$pak[4]=15;$pak[8]=64
Put-Text $pak 12 abc
Put-Text $pak 15 ok.txt
$pak[71]=12;$pak[75]=3
Verify-Package $pak @('ok.txt') $ok pak
Put-Text $pak 15 '../bad'
Verify-Package $pak
$wad=[byte[]]::new(47)
Put-Text $wad 0 WAD3
$wad[4]=1;$wad[8]=15
Put-Text $wad 12 abc
$wad[15]=12;$wad[19]=3;$wad[23]=3
Put-Text $wad 31 sprite
Verify-Package $wad @('sprite.lmp') @{'sprite.lmp'=$abc} wad
$wad[3]=50
Verify-Package $wad @('sprite.lmp') @{'sprite.lmp'=$abc} wad
$bsp=[byte[]]::new(127)
$bsp[0]=30;$bsp[4]=124;$bsp[8]=3
Put-Text $bsp 124 abc
Verify-Package $bsp @('lump-00.bin') @{'lump-00.bin'=$abc} bsp
$vb=[byte[]]::new(1039)
Put-Text $vb 0 VBSP
$vb[4]=20
Put-Number $vb 648 1036
$vb[652]=3
Put-Text $vb 1036 abc
Verify-Package $vb @('pakfile.zip') @{'pakfile.zip'=$abc} bsp
$xzp=[byte[]]::new(59)
Put-Text $xzp 0 piZx
$xzp[4]=6;$xzp[12]=1;$xzp[20]=36;$xzp[36]=18;$xzp[40]=3;$xzp[44]=48
Put-Text $xzp 48 abc
$xzp[51]=59
Put-Text $xzp 55 tFzX
Verify-Package $xzp @('00000012.bin') @{'00000012.bin'=$abc} xzp
foreach($version in 1,2){
 $base=if($version -eq 1){12}else{28}
 $v=[byte[]]::new($base+33)
 Put-Number $v 0 0x55aa1234
 $v[4]=$version;$v[8]=31
 if($version -eq 2){$v[12]=2}
 Put-Text $v $base txt
 Put-Text $v ($base+4) ' '
 Put-Text $v ($base+6) ok
 Put-Number $v ($base+9) (Test-Crc32 $abc)
 $v[$base+13]=1
 Put-Number $v ($base+15) 32767 2
 $v[$base+21]=2
 Put-Number $v ($base+25) 65535 2
 $v[$base+27]=97
 Put-Text $v ($base+31) bc
 Verify-Package $v @('ok.txt') $ok vpk
 Put-Number $v ($base+15) 0 2
 $script:cases++
 $dir=New-Item -ItemType Directory "$Root\пакет-$script:cases"
 [IO.File]::WriteAllBytes("$dir\parts_dir.vpk",$v)
 [IO.File]::WriteAllBytes("$dir\parts_000.vpk",$ascii.GetBytes('bc'))
 & $Runner $Plugin "$dir\parts_dir.vpk" $dir.FullName ok.txt
 if($LASTEXITCODE -or [IO.File]::ReadAllText("$dir\ok.txt") -cne 'abc'){throw 'split VPK'}
}
foreach($ver in 1,2,4,5){
 $t=if($ver -eq 5){188}elseif($ver -eq 4){184}else{180}
 $sga=[byte[]]::new($t+87)
 Put-Text $sga 0 _ARCHIVE
 $sga[8]=$ver;$sga[172]=80
 Put-Number $sga 176 ($t+80)
 if($ver -eq 5){$sga[180]=188;$sga[184]=1}
 if($ver -eq 4){$sga[180]=1}
 $sga[$t+6]=24;$sga[$t+10]=1;$sga[$t+12]=36;$sga[$t+16]=1
 $sga[$t+18]=60;$sga[$t+34]=1;$sga[$t+36]=1
 $f=$t+$(if($ver -eq 1){41}elseif($ver -eq 2){44}else{40})
 $sga[$f]=4;$sga[$f+4]=3;$sga[$f+8]=3
 Put-Text $sga ($t+61) ok.txt
 Put-Number $sga ($t+80) (Test-Crc32 $abc)
 Put-Text $sga ($t+84) abc
 Verify-Package $sga @('ok.txt') $ok $(if($ver -eq 1){'big'}else{'sga'})
}
$gcf=[byte[]]::new(515)
$gcf[0]=1;$gcf[4]=1;$gcf[8]=6;$gcf[44]=1;$gcf[84]=3;$gcf[92]=1;$gcf[104]=1
$gcf[136]=2;$gcf[148]=120;$gcf[152]=8
$gcf[208]=1;$gcf[212]=3;$gcf[221]=64
Put-Text $gcf 237 ok.txt
Put-Number $gcf 276 512
Put-Number $gcf 280 512
Put-Text $gcf 512 abc
Verify-Package $gcf @('ok.txt') $ok gcf
$pdb=[byte[]]::new(2048)
Put-Text $pdb 0 ("Microsoft C/C++ MSF 7.00"+[char]13+[char]10+[char]26+'DS')
$pdb[33]=2;$pdb[40]=4;$pdb[44]=12;$pdb[52]=1
$pdb[512]=2;$pdb[1024]=1;$pdb[1028]=3;$pdb[1032]=3
Put-Text $pdb 1536 abc
Verify-Package $pdb @('Streams','Streams\00000.bin') @{'Streams\00000.bin'=$abc} pdb
$pe4=[byte[]]::new(1024)
Put-Text $pe4 0 MZ
$pe4[60]=128
Put-Text $pe4 128 PE
$pe4[134]=1;$pe4[169]=2;$pe4[173]=2
$j=[byte[]]::new(30)
Set-MacNumber $j 0 3574850792
Set-MacNumber $j 4 3907261397
$j[11]=1;$j[13]=5
Put-Text $j 14 a.jar
$j[26]=3
Put-Text $j 27 PKx
Verify-Package ($pe4+$j) @('a.jar') @{'a.jar'=$ascii.GetBytes('PKx')} exe

$vdi=[byte[]]::new(1024+1MB)
Put-Number $vdi 64 3201962111
Put-Number $vdi 68 65537
Put-Number $vdi 72 400
$vdi[76]=1
Put-Number $vdi 340 512
Put-Number $vdi 344 1024
Put-Number $vdi 360 512
Put-Number $vdi 368 1MB
Put-Number $vdi 376 1MB
$vdi[384]=1;$vdi[388]=1
Put-Text $vdi 1024 abc
Verify-Package $vdi @('disk.img') @{'disk.img'=[byte[]]$vdi[1024..($vdi.Length-1)]} vdi
$vs=[byte[]]::new(56)
Put-Text $vs 0 ESIV
$vs[17]=1;$vs[19]=6
Put-Text $vs 20 ok.txt
$vs[38]=6
([byte[]](76,75,6,74,0,0)).CopyTo($vs,42)
Put-Text $vs 48 ESIV
Put-Number $vs 52 1024
Verify-Package ($pe4+$vs) @('ok.txt') $ok exe
$script:cases++
$dest=New-Item -ItemType Directory "$Root\msi-test"
$wi=New-Object -ComObject WindowsInstaller.Installer
$db=$wi.OpenDatabase("$dest\test.msi",3)
[IO.File]::WriteAllBytes("$dest\source.bin",$abc)
$row=$wi.CreateRecord(2)
$row.StringData(1)='ok.txt'
$row.SetStream(2,"$dest\source.bin")
$query=$db.OpenView('INSERT INTO _Streams (Name, Data) VALUES (?, ?)')
$query.Execute($row)
$query.Close()
$db.Commit()
foreach($com in $query,$row,$db,$wi){[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($com)}
& $Runner $Plugin "$dest\test.msi" $dest.FullName
if($LASTEXITCODE -or [IO.File]::ReadAllText("$dest\Streams\ok.txt") -cne 'abc'){throw 'MSI stream mismatch'}
$ns=[byte[]]::new(167)
$ns[0]=4
Put-Number $ns 4 3735928559
Put-Text $ns 8 NullsoftInst
$ns[20]=128;$ns[24]=167;$ns[28]=128
$ns[52]=68;$ns[56]=1;$ns[60]=96;$ns[68]=104
$ns[100]=20;$ns[108]=1
Put-Text $ns 129 ok.txt
$ns[160]=3
Put-Text $ns 164 abc
Verify-Package ($pe4+$ns) @('ok.txt') $ok exe
Verify-Package ($ascii.GetBytes('ok.txt 3 123 00000000000000000000000000000000')) @('ok.txt') $ok cat @{'пример.dat'=$abc}
Verify-Package ($ascii.GetBytes('ok.txt 4 123 00000000000000000000000000000000')) @() @{} cat @{'пример.dat'=$abc}
foreach($ver in 5,6,7){
 $t=if($ver -eq 5){184}else{152}
 $sga=[byte[]]::new($t+103)
 Put-Text $sga 0 _ARCHIVE
 $sga[8]=$ver
 Put-Number $sga ($t-12) 100
 Put-Number $sga ($t-8) ($t+100)
 $sga[$t+8]=40;$sga[$t+12]=1;$sga[$t+16]=60;$sga[$t+20]=1
 $sga[$t+24]=90;$sga[$t+56]=1;$sga[$t+60]=1
 $sga[$t+68]=3;$sga[$t+72]=3
 Put-Text $sga ($t+91) ok.txt
 Put-Text $sga ($t+100) abc
 Verify-Package $sga @('ok.txt') $ok sga
}
$blank=[byte[]]::new(65536)
Put-Text $blank 0 abc
$footer=[byte[]]::new(512)
Put-Text $footer 0 conectix
$footer[11]=2;$footer[13]=1
16..23|ForEach-Object {$footer[$_]=255}
$footer[45]=1;$footer[53]=1;$footer[63]=2
Set-MacNumber $footer 64 (4294967295-($footer|Measure-Object -Sum).Sum)
Verify-Package ($blank+$footer) @('disk.img') @{'disk.img'=$blank} vhd
$q=[byte[]]::new(2560)
Put-Text $q 0 QFI
$q[3]=251
Put-BigNumber $q 4 2 4
Put-BigNumber $q 20 9 4
Put-BigNumber $q 24 512 8
Put-BigNumber $q 36 1 4
Put-BigNumber $q 40 512 8
Put-BigNumber $q 48 2048 8
Put-BigNumber $q 56 1 4
Put-BigNumber $q 512 1024 8
Put-BigNumber $q 1024 1536 8
[Array]::Copy($blank,0,$q,1536,512)
Verify-Package $q @('disk.img') @{'disk.img'=[byte[]]$blank[0..511]} qcow2
$vm=[byte[]]::new(65536)
Put-Text $vm 0 KDMV
$vm[4]=1;$vm[12]=128;$vm[20]=128;$vm[45]=2
$vm[56]=1;$vm[64]=128;$vm[512]=2;$vm[1024]=128
Verify-Package ($vm+$blank) @('disk.img') @{'disk.img'=$blank} vmdk

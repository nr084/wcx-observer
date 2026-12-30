function Set-MacNumber($b,$at,[uint64]$val,$width=4) {
    $v=[BitConverter]::GetBytes($val)
    [array]::Reverse($v)
    [array]::Copy($v,8-$width,$b,$at,$width)
}
function New-TestDmg([byte[]]$disk,$compressed) {
    $payload=$disk
    if($compressed){
        $m=[IO.MemoryStream]::new()
        $z=[IO.Compression.ZLibStream]::new($m,[IO.Compression.CompressionLevel]::Fastest)
        $z.Write($disk);$z.Dispose();$payload=$m.ToArray()
    }
    $t=[byte[]]::new(284)
    Put-Text $t 0 mish
    Set-MacNumber $t 4 1
    Set-MacNumber $t 16 ($disk.Length/512) 8
    Set-MacNumber $t 200 2
    Set-MacNumber $t 204 $(if($compressed){2147483653}else{1})
    Set-MacNumber $t 220 ($disk.Length/512) 8
    Set-MacNumber $t 236 $payload.Length 8
    Set-MacNumber $t 244 4294967295
    $xml=[Text.Encoding]::ASCII.GetBytes('<plist><dict><key>blkx</key><array><dict><key>Data</key><data>'+[Convert]::ToBase64String($t)+'</data></dict></array></dict></plist>')
    $k=[byte[]]::new(512)
    Put-Text $k 0 koly
    Set-MacNumber $k 4 4
    Set-MacNumber $k 8 512
    Set-MacNumber $k 32 $payload.Length 8
    Set-MacNumber $k 216 $payload.Length 8
    Set-MacNumber $k 224 $xml.Length 8
    Set-MacNumber $k 492 ($disk.Length/512) 8
    return ,([byte[]]($payload+$xml+$k))
}
$disk=[byte[]]::new(8192)
Verify-Package (New-TestDmg $disk $false) @('disk.img') @{'disk.img'=$disk} dmg
Put-Text $disk 1024 'H+'
Set-MacNumber $disk 1026 4 2
Set-MacNumber $disk 1064 512
Set-MacNumber $disk 1296 1024 8
Set-MacNumber $disk 1312 4
Set-MacNumber $disk 1316 2
$disk[2056]=1
Set-MacNumber $disk 2072 1
Set-MacNumber $disk 2080 512 2
$disk[2568]=255
Set-MacNumber $disk 2570 2 2
Set-MacNumber $disk 3070 14 2
Set-MacNumber $disk 3068 112 2
Set-MacNumber $disk 3066 370 2
foreach($at in 2574,2672){
    Set-MacNumber $disk $at 8 2
    Set-MacNumber $disk ($at+6) 1 2
}
Set-MacNumber $disk 2576 2
Set-MacNumber $disk 2582 65 2
Set-MacNumber $disk 2584 1 2
Set-MacNumber $disk 2592 16
Set-MacNumber $disk 2674 16
Set-MacNumber $disk 2680 1071 2
Set-MacNumber $disk 2682 2 2
Set-MacNumber $disk 2770 3 8
Set-MacNumber $disk 2786 9
Set-MacNumber $disk 2790 1
Put-Text $disk 4608 abc
foreach($compress in $true,$false){
    Verify-Package (New-TestDmg $disk $compress) @('A','A\Я') @{'A\Я'=[byte[]](97,98,99)} dmg
}
$bad=New-TestDmg $disk $true
$bad[$bad.Length-296]=255
Verify-Package $bad @() @{} dmg
$ai=[byte[]]::new(1156)
Put-Text $ai 0 MZ
Put-Number $ai 60 128
Put-Text $ai 128 PE
Put-Number $ai 134 1 2
Put-Number $ai 168 256
Put-Number $ai 172 256
$plain=[byte[]]::new(520)
Put-Text $plain 0 MSCF
Put-Text $plain 512 'end-data'
$plain.CopyTo($ai,512)
for($i=512;$i -lt 1024;$i++){$ai[$i]=$ai[$i] -bxor 255}
Put-Number $ai 1044 520
Put-Number $ai 1048 512
Put-Number $ai 1052 13
[Text.Encoding]::Unicode.GetBytes('container.bin').CopyTo($ai,1056)
Put-Number $ai 1090 1
Put-Number $ai 1098 1082
Put-Number $ai 1102 1032
Put-Number $ai 1106 512
Put-Text $ai 1146 ADVINSTSFX
Verify-Package $ai @('container.bin') @{'container.bin'=$plain} exe
Put-Number $ai 1044 521
Verify-Package $ai @() @{} exe

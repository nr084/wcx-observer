# CPIO newc, crc and odc. Verify the raw wrapper and the expanded RPM tree.
function New-CpioEntry($name,$text='',$mode=0x81a4,$magic='070701',$links=1) {
    $path=[Text.Encoding]::UTF8.GetBytes($name+[char]0)
    $data=$ascii.GetBytes($text)
    $sum=0
    if($magic -eq '070702'){foreach($b in $data){$sum+=$b}}
    $header=$magic
    if($magic -eq '070707'){
        foreach($v in 0,1,$mode,0,0,$links,0){$header+=[Convert]::ToString($v,8).PadLeft(6,'0')}
        $header+='00000000000'+[Convert]::ToString($path.Length,8).PadLeft(6,'0')+[Convert]::ToString($data.Length,8).PadLeft(11,'0')
        return ,([byte[]]($ascii.GetBytes($header)+$path+$data))
    }
    foreach($v in 1,$mode,0,0,$links,0,$data.Length,0,0,0,0,$path.Length,$sum){$header+=$v.ToString('X8')}
    $a=$ascii.GetBytes($header)+$path
    return ,([byte[]]($a+[byte[]]::new((4-$a.Length%4)%4)+$data+[byte[]]::new((4-$data.Length%4)%4)))
}
foreach($magic in '070707','070702','070701'){
    $end=New-CpioEntry 'TRAILER!!!' '' 0 $magic
    $cp=(New-CpioEntry '.' '' 0x41ed $magic)+(New-CpioEntry './etc' '' 0x41ed $magic)+(New-CpioEntry './etc/файл' 'hello' 0x81a4 $magic)+$end
    Verify-Package $cp @('etc','etc\файл') @{'etc\файл'=$ascii.GetBytes('hello')} 'cpio'
}
$cpz=Pack-Gzip $cp
Verify-Package $cpz @('etc','etc\файл') @{'etc\файл'=$ascii.GetBytes('hello')} 'cpio.gz'
$rp=$rpm.Clone()
$rp[120]=0
Verify-Package ($rp+$cpz) @('payload.cpio.gz','payload','payload\etc','payload\etc\файл') @{'payload.cpio.gz'=$cpz;'payload\etc\файл'=$ascii.GetBytes('hello')} 'rpm'
Verify-Package ($rp+$cp) @('payload.cpio','payload','payload\etc','payload\etc\файл') @{'payload.cpio'=$cp;'payload\etc\файл'=$ascii.GetBytes('hello')} 'rpm'
Verify-Package ((New-CpioEntry './a' '' 0x81a4 '070701' 2)+(New-CpioEntry './b' 'abc' 0x81a4 '070701' 2)+$end) @('a','b') @{'a'=$ascii.GetBytes('abc');'b'=$ascii.GetBytes('abc')} 'cpio'
Verify-Package ((New-CpioEntry '../escape' 'x')+$end)
Verify-Package ((New-CpioEntry '/root' 'x')+$end)
Verify-Package (New-CpioEntry 'truncated' 'x')
$cpz[-5]=$cpz[-5] -bxor 8
Verify-Package $cpz @() @{} 'cpio.gz'

$ms=[byte[]]::new(84)
Put-Text $ms 0 'MSCF'
$ms[8]=84;$ms[16]=44;$ms[24]=3;$ms[25]=1;$ms[26]=1;$ms[28]=1
$ms[36]=69;$ms[40]=1;$ms[44]=7
Put-Text $ms 60 'note.txt'
$ms[73]=7;$ms[75]=7
Put-Text $ms 77 'content'
Verify-Package ($pe+$ms) @('setup.cab','Cabinet-1','Cabinet-1\note.txt') @{'setup.cab'=$ms;'Cabinet-1\note.txt'=$ascii.GetBytes('content')} 'exe'
Verify-Package $ms @('Cabinet-1','Cabinet-1\note.txt') @{'Cabinet-1\note.txt'=$ascii.GetBytes('content')} 'cab'
$plain=$pe.Clone()
Put-Text $plain 530 'Wise ordinary application'
Verify-Package ($plain+[byte[]]::new(1048576)) @() @{} 'exe'
Verify-Package ($pe+[byte[]]::new(1048576)) @() @{} 'exe'
Verify-Package $pe @() @{} 'exe'

# A large PE stub and unrelated "Wise" string used to trigger slow scans.
$dummy=$plain+[byte[]]::new(8MB)
Put-Number $dummy 168 8MB
$negative="$Root\ordinary.exe"
[IO.File]::WriteAllBytes($negative,$dummy)
& $Runner $Plugin $negative 'probe-only'
if($LASTEXITCODE){throw 'EXE probe regression'}

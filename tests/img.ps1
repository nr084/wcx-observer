# gzip-wrapped ext, and GNU TAR containing one or several ext partitions.
function New-ImageRecord($name,[byte[]]$bytes) {
    $h=Tar-Header $name
    Put-Text $h 124 ([Convert]::ToString($bytes.Length,8).PadLeft(11,'0'))
    Put-Text $h 148 '        '
    Put-Text $h 257 'ustar  '
    $sum=($h | Measure-Object -Sum).Sum
    Put-Text $h 148 ([Convert]::ToString([int]$sum,8).PadLeft(6,'0'))
    $h[154]=0
    return ,([byte[]]($h+$bytes+[byte[]]::new((512-$bytes.Length%512)%512)))
}
$part=New-ImageRecord 'part1-nobox.img' $fs
$tarImage=[byte[]]($part+[byte[]]::new(1024))
$paths=@('part1-nobox.img','part1-nobox.img.files','part1-nobox.img.files\hello')
$expected=@{'part1-nobox.img'=$fs;'part1-nobox.img.files\hello'=$ascii.GetBytes('content')}
Verify-Package (Pack-Gzip $fs) @('hello') @{'hello'=$ascii.GetBytes('content')} 'img'
Verify-Package $tarImage $paths $expected 'img'
$zImage=Pack-Gzip $tarImage
Verify-Package $zImage $paths $expected 'img'
$two=$part+(New-ImageRecord './part2.img' $fs)+[byte[]]::new(1024)
Verify-Package (Pack-Gzip $two) ($paths+@('part2.img','part2.img.files','part2.img.files\hello')) @{'part2.img.files\hello'=$ascii.GetBytes('content')} 'img'
$zImage[-8]=$zImage[-8] -bxor 1
Verify-Package $zImage @() @{} 'img'
$tarImage[148]=48
$tarImage[149]=49
$tarImage[150]=255
Verify-Package (Pack-Gzip $tarImage) @() @{} 'img'
Verify-Package ((New-ImageRecord '../escape.img' $fs)+[byte[]]::new(1024)) @() @{} 'img'
$short=New-ImageRecord 'short.img' ([byte[]]$fs[0..8191])
Verify-Package ($short+$part+[byte[]]::new(1024)) @() @{} 'img'

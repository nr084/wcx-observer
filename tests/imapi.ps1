# Optional independent Windows image generator, invoked with build.ps1 -Imapi.
param($Runner,$Plugin,$Root)
$ErrorActionPreference='Stop'
if (!('DiscStream' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices.ComTypes;
public static class DiscStream {
    public static void Save(object source, string file, long size) {
        IStream s=(IStream)source;
        var buf=new byte[65536];
        using(var dst=File.Create(file)) {
            while(size>0) {
                int n=(int)Math.Min(size,buf.Length);
                s.Read(buf,n,IntPtr.Zero);
                dst.Write(buf,0,n);
                size-=n;
            }
        }
    }
}
'@
}
$src=New-Item -ItemType Directory "$Root\imapi-src"
$sub=New-Item -ItemType Directory "$src\FILES"
[IO.File]::WriteAllBytes("$sub\TEST.TXT",[Text.Encoding]::ASCII.GetBytes('UDF check'*7777))
$hash=(Get-FileHash "$sub\TEST.TXT").Hash
foreach ($rev in 0x102,0x150,0x200,0x201,0x250) {
    $image=New-Object -ComObject IMAPI2FS.MsftFileSystemImage
    $image.FileSystemsToCreate=4
    $image.UDFRevision=$rev
    $image.Root.AddTree($src.FullName,$false)
    $result=$image.CreateResultImage()
    $path="$Root\imapi-$rev.iso"
    [DiscStream]::Save($result.ImageStream,$path,([long]$result.TotalBlocks*$result.BlockSize))
    $dest=New-Item -ItemType Directory "$Root\imapi-$rev"
    & $Runner $Plugin $path $dest.FullName
    if($LASTEXITCODE -or (Get-FileHash "$dest\FILES\TEST.TXT").Hash -ne $hash) { throw "UDF $rev failed" }
    'UDF {0:X} passed' -f $rev
}

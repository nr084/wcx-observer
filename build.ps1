param([string]$Samples,[switch]$Imapi,[string]$AdvancedSample,[switch]$WinXP,[switch]$VerifyOnly)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$tools=New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot '.tools') -Force
$standardName='wcx_Observer_2.1.zip'
$releaseName=$standardName
$cache=New-Item -ItemType Directory -Path (Join-Path $tools.FullName 'cache') -Force
$toolchains=New-Item -ItemType Directory -Path (Join-Path $tools.FullName 'toolchains') -Force
. (Join-Path $PSScriptRoot 'ci\prepare-toolchain.ps1')
$targets=@('i686','x86_64')
$targetFlags=@()
$targetLink=@()
if ($WinXP) {
    $bin=Get-XpToolchain -ToolchainsRoot $toolchains.FullName
    $targets=@('i686')
    $releaseName=$releaseName.Replace('.zip','_winxp.zip')
    $targetFlags=@('-DWCX_WINXP','-D_WIN32_WINNT=0x0501','-DWINVER=0x0501','-DPSAPI_VERSION=1')
    $targetLink=@('-Wl,--major-os-version=5,--minor-os-version=1,--major-subsystem-version=5,--minor-subsystem-version=1')
} else {
    $bin=Get-LlvmMingwToolchain -ToolchainsRoot $toolchains.FullName -Verbose
}
$work=(New-Item -ItemType Directory -Path (Join-Path $tools.FullName ('.build-'+[guid]::NewGuid()))).FullName
$before=$env:TEMP
$previousTmp=$env:TMP
function Invoke-Checked([string]$program,[string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE) { throw "$program failed ($LASTEXITCODE)" }
}
try {
    $env:TMP=$env:TEMP=$work
    Invoke-Checked "$bin\clang.exe" @('--version')
    function Get-CachedArchive([string]$name,[string]$url,[string]$sha256) {
        $cached=Join-Path $cache.FullName $name
        $valid=(Test-Path $cached -PathType Leaf)
        if ($valid) { $valid=(Get-FileHash $cached).Hash -eq $sha256 }
        if (!$valid) {
            $download=Join-Path $work ('download-'+$name)
            Invoke-Checked curl.exe @('-fsSL','--retry','3','--max-time','300',$url,'-o',$download)
            if ((Get-FileHash $download).Hash -ne $sha256) { throw "Bad checksum for $name" }
            Copy-Item $download $cached -Force
        }
        Copy-Item $cached (Join-Path $work $name) -Force
        return (Join-Path $work $name)
    }
    Get-CachedArchive 'zlib-1.4.zip' 'https://codeload.github.com/madler/zlib/zip/refs/tags/v1.4' '64F72BE1B529F25BFB3F004F9A0EF8D1E51EBC36CA13FE383AF1D5EE51CB7010' | Out-Null
    Copy-Item (Join-Path $work 'zlib-1.4.zip') "$work\z.zip" -Force
    Invoke-Checked tar.exe @('-xf',"$work\z.zip",'-C',$work)
    $z="$work\zlib-1.4"
    Get-CachedArchive 'libudfread-1.2.0.tar.xz' 'https://download.videolan.org/pub/videolan/libudfread/libudfread-1.2.0.tar.xz' 'BB477CBD4CFBFC7787D9D05B71EE5E70430F5CFEBF1297497F7E83547958050F' | Out-Null
    Copy-Item (Join-Path $work 'libudfread-1.2.0.tar.xz') "$work\udf.tar.xz" -Force
    Invoke-Checked tar.exe @('-xf',"$work\udf.tar.xz",'-C',$work)
    $udf="$work\libudfread-1.2.0"
    $bzHash='AB5A03176EE106D3F0FA90E381DA478DDAE405918153CCA248E682CD0C4A2269'
    Get-CachedArchive 'bzip2-1.0.8.tar.gz' 'https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz' $bzHash | Out-Null
    Copy-Item (Join-Path $work 'bzip2-1.0.8.tar.gz') "$work\bz.tgz" -Force
    Invoke-Checked tar.exe @('-xf',"$work\bz.tgz",'-C',$work)
    $bz="$work\bzip2-1.0.8"
    # Pin the upstream source snapshot. Only StormLib is unpacked.
    $rev='ddbe6b6d13a51c09d14c565e110b3e6b8b06a69a'
    Get-CachedArchive 'observer-ddbe6b6d13a51c09d14c565e110b3e6b8b06a69a.zip' "https://codeload.github.com/lazyhamster/Observer/zip/$rev" 'A8BD657F68BE47CD36D77D082869B6C4B645282199D6663CCFEE5ED0B4B7BF57' | Out-Null
    Copy-Item (Join-Path $work 'observer-ddbe6b6d13a51c09d14c565e110b3e6b8b06a69a.zip') "$work\observer.zip" -Force
    Invoke-Checked tar.exe @('-xf',"$work\observer.zip",'-C',$work,"Observer-$rev/src/depends/StormLib")
    $obs="$work\Observer-$rev"
    # Compile a static, read-only subset of the 7-Zip SDK.
    $sevenSource=Get-CachedArchive '7z2607-src.7z' 'https://github.com/ip7z/7zip/releases/download/26.07/7z2607-src.7z' '15FFD4DDBB2E161C2E42C620BEDD5683767612694E8FF2599C464CBBFDEAD5C0'
    $sdk=(New-Item -ItemType Directory "$work\7zip-26.07").FullName
    Invoke-Checked tar.exe @('-xf',$sevenSource,'-C',$sdk,'C','CPP','DOC')
    $lz="$sdk\C"
    $sources='uncompr','adler32','crc32','inflate','inffast','inftrees','zutil' | ForEach-Object { "$z\$_.c" }
    $sources+=@("$udf\src\ecma167.c","$udf\src\default_blockinput.c")
    if (!$WinXP) { $sources+="$udf\src\udfread.c" }
    $sources+=@("$z\contrib\blast\blast.c")
    $sources+=@("blocksort","huffman","crctable","randtable","compress","decompress" | ForEach-Object { "$bz\$_.c" })
    $sources+=@("$lz\LzmaDec.c","$lz\Lzma2Dec.c")
    $date=Get-Date
    @("#define BUILD_DATE ""$($date.ToString('yyyy-MM-dd'))""","#define BUILD_YEAR ""$($date.Year)""") |
        Set-Content "$work\date.h" -Encoding ascii
    $stage=New-Item -ItemType Directory "$work\stage"
    foreach ($arch in $targets) {
        $prefix="$bin\$arch-w64-mingw32"
        $file='WCX-Observer.wcx'
        if ($arch -eq 'x86_64') { $file+='64' }
        Invoke-Checked "$prefix-windres.exe" @('-I',$work,'version.rc',"$work\version.o")
        $flags=$targetFlags+@('-std=c17','-Wall','-Wextra','-Werror','-O2','-fstack-protector-strong')
        . "$PSScriptRoot\dependencies.ps1"
        $codecs=New-Item -ItemType Directory "$work\codecs-$arch"
        Push-Location $codecs
        try {
            Invoke-Checked "$prefix-clang.exe" ($targetFlags+@('-O2','-c','-I',$z,'-I',"$udf\src",'-I',$bz,'-I',$lz,'-DHAVE_FCNTL_H=1')+$sources+@("$bz\bzlib.c","$z\deflate.c","$z\trees.c"))
            if ($WinXP) {
                Invoke-Checked "$prefix-clang.exe" ($targetFlags+@('-O2','-c','-DHAVE_FCNTL_H=1','-include',"$PSScriptRoot\ci\udf-xp.h","$udf\src\udfread.c"))
            }
            Invoke-Checked "$bin\llvm-ar.exe" (@('rcs',"$work\codecs-$arch.a")+(Get-ChildItem *.o).FullName)
        } finally { Pop-Location }
        $inc=@('-DUNICODE','-D_UNICODE','-isystem',"$storm\src",'-I',$z,'-I',"$udf\src",'-I',"$z\contrib\blast",'-I',$bz,'-I',$lz)
        Invoke-Checked "$prefix-clang++.exe" ($targetFlags+@('-std=c++17','-O2','-w','-DUNICODE','-D_UNICODE','-I',"$PSScriptRoot",'-I',$z,'-I',"$z\contrib\blast",'-c',"$PSScriptRoot\ishield.cpp",'-o',"$work\ishield-$arch.o"))
        $objects=@("$work\version.o","$work\sdk-$arch.o","$work\ishield-$arch.o")+(Get-ChildItem "$seven\*.o").FullName
        if ($WinXP) { $objects+='winxp.c' }
        $libs=@("$work\storm-$arch.a","$work\codecs-$arch.a",'-lwininet','-lcabinet','-lmsi','-loleaut32','-lole32','-luuid','-lc++','-static')
        Invoke-Checked "$prefix-clang.exe" ($flags+$targetLink+$inc+@('-DHAVE_FCNTL_H=1','-shared','-s','-Wl,--kill-at','wcx.c','-o',"$stage\$file")+$objects+$libs)

        if ($WinXP) {
            & "$PSScriptRoot\ci\check-xp.ps1" -Reader "$bin\llvm-readobj.exe" -Plugin "$stage\$file"
        }
        Invoke-Checked "$prefix-clang.exe" ($flags+$targetLink+@('-municode','test.c','-lpsapi','-o',"$work\test.exe"))
        $out=New-Item -ItemType Directory "$work\$arch"
        & "$PSScriptRoot\synthetic.ps1" "$work\test.exe" "$stage\$file" $out.FullName
        $fixture=New-Item -ItemType Directory "$out\storm"
        Invoke-Checked "$prefix-clang.exe" @('-municode','-DUNICODE','-D_UNICODE','-isystem',"$storm\src",'tests\mpq.c',"$work\storm-$arch.a","$work\codecs-$arch.a",'-lc++','-static','-lwininet','-o',"$work\mpq-test.exe")
        Invoke-Checked "$work\mpq-test.exe" @("$fixture\test.mpq")
        Invoke-Checked "$work\test.exe" @("$stage\$file","$fixture\test.mpq",$fixture.FullName)
        if ([IO.File]::ReadAllText("$fixture\hello.txt") -cne 'hello') {throw 'StormLib read mismatch'}
        if ($AdvancedSample) {
            $dest=New-Item -ItemType Directory "$out\advanced"
            Invoke-Checked "$work\test.exe" @("$stage\$file",$AdvancedSample,'bench')
            Invoke-Checked "$work\test.exe" @("$stage\$file",$AdvancedSample,$dest.FullName)
            foreach($cab in Get-ChildItem $dest -Filter *.cab) {
                $list=& expand.exe -D $cab.FullName
                if ($LASTEXITCODE -or $list.Count -lt 5) { throw 'CAB listing failed' }
                Write-Output "CAB listing lines $($list.Count)"
            }
        }
        if ($Imapi) {
            # Isolate COM so all IMAPI scratch streams close before removing $work.
            Invoke-Checked "$PSHOME\pwsh.exe" @('-NoProfile','-File',"$PSScriptRoot\tests\imapi.ps1","$work\test.exe","$stage\$file",$out.FullName)
        }
        if ($Samples) {
            foreach ($type in 'deb','rpm','cpio','cpio.gz','snap','AppImage','flatpak','apk','iso','udf','cso','bin','img','dmg','ext4','pst','pdf','msix','isz','nrg','eml','tbb','mbox','exe','gea','cab','msi','mpq','vp','vpk','pak','wad','sga','big','xzp','bsp','gcf','pdb','vhd','vhdx','vmdk','vdi','qcow2','apfs','hfs','fat','ntfs') {
                if (!(Test-Path "$Samples\sample.$type")) { continue }
                $dest=New-Item -ItemType Directory "$out\$type"
                Invoke-Checked "$work\test.exe" @("$stage\$file","$Samples\sample.$type",$dest.FullName)
            }
            Invoke-Checked "$work\test.exe" @("$stage\$file","$work\date.h",'bad')
            if (Get-ChildItem $out -Recurse -Filter '*.tmp') { throw 'Extraction residue' }
        }
    }
    Copy-Item "$storm\LICENSE" "$stage\StormLib-LICENSE.txt"
    Copy-Item "$sdk\DOC\License.txt" "$stage\7zip-LICENSE.txt"
    Copy-Item "$sdk\DOC\copying.txt" "$stage\7zip-copying.txt"
    Copy-Item "$bz\LICENSE" "$stage\bzip2-LICENSE.txt"
    Copy-Item "$udf\COPYING" "$stage\libudfread-LICENSE.txt"
    Copy-Item "$z\LICENSE" "$stage\zlib-LICENSE.txt"
    $manual = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'README.txt'))
    if ($manual.Contains('\n') -or $manual.Contains('\r') -or !$manual.Contains([string][char]13+[char]10) -or $manual -match '(?<!\r)\n|\r(?!\n)') {
        throw 'README.txt must use real Windows CRLF line breaks'
    }
    Copy-Item NOTICE.txt "$stage\license.txt"
    Copy-Item pluginst.inf,README.txt,COPYING -Destination $stage
    if ($WinXP) {
        $inf=(Get-Content pluginst.inf -Raw).Replace(' (Observer)', ' (Windows XP SP3 x86)').Replace('defaultdir=WCX-Observer','defaultdir=WCX-Observer-XP')
        [IO.File]::WriteAllText("$stage\pluginst.inf",$inf,[Text.Encoding]::ASCII)
        $manual=$manual.Replace($standardName,$releaseName).Replace('Windows  |  x86 и x64','Windows XP SP3 x86, SSE2').Replace('Windows x86 и x64','Windows XP SP3 x86, SSE2')
        $manual=$manual.Replace('WCX-Observer.wcx и WCX-Observer.wcx64 в одну папку','WCX-Observer.wcx в отдельную папку')
        $manual=$manual -replace ' Версию для\r\n    своей разрядности Total Commander выберет автоматически\.',''
        $manual=$manual.Replace('наличие обеих версий плагина в одной папке','путь к файлу WCX-Observer.wcx')
        $manual=$manual.Replace('Проверки выпуска на каждой архитектуре','Проверки 32-битного модуля на современной Windows')
        $manual=$manual.Replace('Интерфейс Total Commander отдельно не тестировался.', 'Запуск в Windows XP и интерфейсе Total Commander не проверялся.')
        if ($manual.Contains($standardName) -or $manual -match 'wcx64|x64' -or !$manual.Contains($releaseName)) {
            throw 'Unexpected installation instructions for XP'
        }
        [IO.File]::WriteAllText("$stage\README.txt",$manual,[Text.UTF8Encoding]::new($true))
    }
    if ($VerifyOnly) { return }
    New-Item -ItemType Directory dist -Force | Out-Null
    $releasePath=Join-Path $PSScriptRoot (Join-Path 'dist' $releaseName)
    Remove-Item -LiteralPath (Join-Path $PSScriptRoot 'dist\WCX-Observer.zip') -Force -ErrorAction SilentlyContinue
    Compress-Archive "$stage\*" $releasePath -Force

} finally {
    $env:TEMP=$before
    $env:TMP=$previousTmp
    if ((Split-Path $work) -eq $tools.FullName -and (Split-Path $work -Leaf) -like '.build-*') {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}

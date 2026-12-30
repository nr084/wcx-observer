$storm="$obs\src\depends\StormLib"
$objs=New-Item -ItemType Directory -Force "$work\storm-$arch"
$files=[regex]::Matches([IO.File]::ReadAllText("$storm\stormlib.vcxproj"),'<ClCompile Include="([^"]+)"')|ForEach-Object {$_.Groups[1].Value}
$cc="$prefix-clang.exe"
$compileThrottle=if($WinXP){1}else{6}
$files|ForEach-Object -Parallel {
 $file=$_
 $obj=Join-Path $using:objs.FullName ($file.Replace('\','_')+'.o')
 if(!(Test-Path $obj)){
 & $using:cc $using:targetFlags -w -O2 -ffunction-sections -fdata-sections -DUNICODE -D_UNICODE -DNDEBUG -DWIN32 -D_LIB -D__SYS_ZLIB -D__SYS_BZLIB -I $using:z -I $using:bz -c (Join-Path $using:storm $file) -o $obj 2>&1 |ForEach-Object {"$_"}
 }
} -ThrottleLimit $compileThrottle
if((Get-ChildItem "$objs\*.o").Count -ne $files.Count){throw 'Storm compilation failed'}
Push-Location $objs
try {
    Invoke-Checked "$bin\llvm-ar.exe" (@('rcs',"$work\storm-$arch.a")+(Get-ChildItem *.o).Name)
} finally { Pop-Location }
$seven=New-Item -ItemType Directory -Force "$work\sdk-$arch"
$units=@{
 'CPP\Common'='CRC DynLimBuf IntToString MyMap MyString MyVector StringConvert StringToInt UTFConvert Wildcard MyXml'
 'CPP\Windows'='FileDir FileFind FileIO FileName PropVariant PropVariantConv PropVariantUtils System TimeUtils'
 'CPP\7zip\Common'='CreateCoder FileStreams InBuffer OutBuffer FilterCoder LimitedStreams MethodId MethodProps OffsetStream ProgressUtils PropId StreamObjects StreamUtils UniqBlocks CWrappers'
 'CPP\7zip\Archive\Common'='ItemNameUtils DummyOutStream FindSignature'
 'CPP\7zip\Archive'='HandlerCont VdiHandler VhdHandler VhdxHandler VmdkHandler QcowHandler FatHandler NtfsHandler HfsHandler ApfsHandler ExtHandler LzhHandler'
 'CPP\7zip\Archive\Udf'='UdfHandler UdfIn'
 'CPP\7zip\Archive\Nsis'='NsisDecode NsisHandler NsisIn NsisRegister'
 'CPP\7zip\Compress'='BcjCoder BZip2Decoder BZip2Crc CopyCoder DeflateDecoder Deflate64Register LzmaDecoder LzOutWindow BitlDecoder ZlibDecoder LzhDecoder LzfseDecoder LzmsDecoder LzxDecoder XpressDecoder'
 'C'='7zCrc 7zCrcOpt Alloc Bra Bra86 CpuArch Sha256 Sha256Opt HuffEnc Delta Sort Threads LzmaDec Lzma2Dec Xz XzCrc64 XzCrc64Opt XzDec'
}
$unitsList=foreach($dir in $units.Keys){
 foreach($name in $units[$dir].Split(' ')){
 $ext=if($dir -eq 'C'){'c'}else{'cpp'}
 $src="$sdk\$dir\$name.$ext"
 if(Test-Path $src){$src}else{throw "missing $name"}
 }}
$cc="$prefix-clang.exe"
$unitsList|ForEach-Object -Parallel {
 $file=$_
 $obj=Join-Path $using:seven.FullName ((Split-Path $file -Leaf)+'.o')
 if(!(Test-Path $obj)){
 & $using:cc $using:targetFlags -w -O2 -ffunction-sections -fdata-sections -DZ7_ST -DZ7_EXTRACT_ONLY -DUNICODE -D_UNICODE -c $file -o $obj 2>&1 |ForEach-Object {"$_"}
 }
} -ThrottleLimit $compileThrottle
if((Get-ChildItem "$seven\*.o").Count -ne $unitsList.Count){throw 'SDK compilation failed'}
$seven="$work\sdk-$arch"
& "$prefix-clang++.exe" @targetFlags -w -O2 -DZ7_ST -DZ7_EXTRACT_ONLY -DUNICODE -D_UNICODE -I "$sdk\CPP" -c sdk.cpp -o "$work\sdk-$arch.o"
if($LASTEXITCODE){throw 'adapter'}

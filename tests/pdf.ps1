# WCX tests for PDF file specifications. No PDF viewer or scripting engine.
function New-PdfStream($id,[byte[]]$data,$dict='') {
    $head=$ascii.GetBytes("$id 0 obj << /Length $($data.Length) $dict >> stream"+[char]10)
    return ,([byte[]]($head+$data+$ascii.GetBytes([char]10+"endstream endobj ")))
}
function Compress-Pdf([byte[]]$data) {
    $stream=[IO.MemoryStream]::new()
    $z=[IO.Compression.ZLibStream]::new($stream,[IO.Compression.CompressionLevel]::Optimal,$true)
    $z.Write($data,0,$data.Length)
    $z.Dispose()
    return ,$stream.ToArray()
}
$start=$ascii.GetBytes('%PDF-1.7'+[char]10)
$stop=$ascii.GetBytes('trailer << /Root 1 0 R >>'+[char]10+'%%EOF')
$ref=$ascii.GetBytes('1 0 obj <</Type/Filespec/F(dir/a\(1\).txt)/EF<</F 2 0 R>>>> endobj ')
$bytes=$ascii.GetBytes('data endstream string')
$plain=New-PdfStream 2 $bytes '/Type /EmbeddedFile'
Verify-Package ($start+$ref+$plain+$stop) @('a(1).txt') @{'a(1).txt'=$bytes} 'pdf'
$spec=$ascii.GetBytes('1 0 obj << /F (fallback) /UF <FEFF0442043504410442002E007400780074> /EF << /F 2 0 R >> >> endobj ')
$zip=New-PdfStream 2 (Compress-Pdf $bytes) '/Filter [/FlateDecode]'
Verify-Package ($start+$zip+$spec+$stop) @('тест.txt') @{'тест.txt'=$bytes} 'pdf'
$obj=New-PdfStream 5 (Compress-Pdf ($ascii.GetBytes('9 0 <</F(abc)/EF<</UF 2 0 R>>>>'))) '/Type/ObjStm/First 4/N 1/Filter/FlateDecode'
Verify-Package ($start+$zip+$obj+$stop) @('abc') @{'abc'=$bytes} 'pdf'
Verify-Package ($start+$ref+$ref+$plain+$stop) @('a(1).txt') @{'a(1).txt'=$bytes} 'pdf'
$extra=$ascii.GetBytes('3 0 obj <</F (abc.txt) /EF <</F 4 0 R>>>> endobj ')
Verify-Package ($start+$ref+$plain+$extra+(New-PdfStream 4 $bytes)+$stop) @('a(1).txt','abc.txt') @{'abc.txt'=$bytes} 'pdf'
Verify-Package ($start+$ref+$stop) @() @{} 'pdf'
Verify-Package ($start+$plain+$stop) @() @{} 'pdf'
Verify-Package ($start+$ref+$plain+$ascii.GetBytes('trailer <</Encrypt 4 0 R>>')) @() @{} 'pdf'
Verify-Package ($start+$ref+(New-PdfStream 2 $bytes '/Filter /Unknown')+$stop) @() @{} 'pdf'
Verify-Package ($start+$ref+(New-PdfStream 2 $bytes '/Filter /FlateDecode')+$stop) @() @{} 'pdf'
Verify-Package ($start+$ref+$ascii.GetBytes('2 0 obj <</Length 99999>>stream'+[char]10+'broken')) @() @{} 'pdf'

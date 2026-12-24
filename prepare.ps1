$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

function Get-File($url, $file) {
    curl.exe -fLsS --retry 2 --max-time 60 $url -o $file
    if ($LASTEXITCODE -ne 0) { throw "Download failed: $url" }
}

function Confirm-FileHash($file, $expected) {
    $sha = [Security.Cryptography.SHA256]::Create()
    $stream = [IO.File]::OpenRead((Resolve-Path -LiteralPath $file))
    try {
        $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '')
        if ($hash -ne $expected) { throw "SHA-256 mismatch: $file" }
    } finally {
        $stream.Dispose()
        $sha.Dispose()
    }
}

New-Item -ItemType Directory -Force deps\sample, deps\data, deps\rime | Out-Null
$sample = 'https://raw.githubusercontent.com/microsoft/Windows-classic-samples/434f6002bdf9cf9829406c3ff2b33387982d6168'
$files = 'afxres.h','context.cpp','dataobj.cpp','dataobj.h','funcprov.cpp','globals.h','mainicon.ico',
    'persist.cpp','propldr.cpp','propldr.h','resource.h','test.cpp','textstor.cpp','tsfapp.rc',
    'tsfedit.cpp','tsfedit.h','tsfwnd.cpp','tsfwnd.h','winres.h'
foreach ($file in $files) {
    if (!(Test-Path "deps\sample\$file")) {
        Get-File "$sample/Samples/Win7Samples/winui/tsf/tsfapp/$file" "deps\sample\$file"
    }
}
Get-File "$sample/LICENSE" 'deps\sample\LICENSE'
$editHeader = 'deps\sample\tsfedit.h'
$windowHeader = 'deps\sample\tsfwnd.h'
$edit = [IO.File]::ReadAllText((Resolve-Path $editHeader))
$window = [IO.File]::ReadAllText((Resolve-Path $windowHeader))
if (!$edit.Contains('ProbeDocument()')) {
    $edit = $edit.Replace('HWND _GetWindow();',
        "HWND _GetWindow();`r`n    ITfDocumentMgr* ProbeDocument() const { return m_pDocMgr; }")
    [IO.File]::WriteAllText((Resolve-Path $editHeader), $edit)
}
if (!$window.Contains('ProbeDocument()')) {
    $window = $window.Replace('BOOL Initialize(int nCmdShow);',
        "BOOL Initialize(int nCmdShow);`r`n    ITfDocumentMgr* ProbeDocument() const { return m_pTSFEditWnd->ProbeDocument(); }")
    [IO.File]::WriteAllText((Resolve-Path $windowHeader), $window)
}

$dictionary = 'https://raw.githubusercontent.com/rime/rime-luna-pinyin/f37b542c8cc41e79682e5e3040154ce6e3f17ff8'
Get-File "$dictionary/luna_pinyin.dict.yaml" 'deps\data\luna_pinyin.dict.yaml'
Confirm-FileHash 'deps\data\luna_pinyin.dict.yaml' 'C58691039241A9E361C829B44BCA28275E46BB27B75C0FDEAAD68DEFC4E10396'
Get-File "$dictionary/LICENSE" 'deps\data\LICENSE'
$essay = 'https://raw.githubusercontent.com/rime/rime-essay/231c194e114d0cdd33cb8efb436d31faac55b8bc'
Get-File "$essay/essay.txt" 'deps\data\essay.txt'
Confirm-FileHash 'deps\data\essay.txt' 'AC9888ED1C3F874B07B1F7E2DA1097CC31AD7BFC8B06A6FDF595A62DB1F8B72B'
Get-File "$essay/LICENSE" 'deps\data\essay-LICENSE'

# Use only OpenCC's t2s data and licence; the embedded converter is librime's.
$opencc = 'deps\opencc.whl'
if (!(Test-Path $opencc)) {
    Get-File 'https://files.pythonhosted.org/packages/47/08/f311ac5422ddc51c3294be76f2b03f701458e6929efc0ac30f5cc9b11f90/OpenCC-1.1.9-cp310-cp310-win_amd64.whl' $opencc
}
Confirm-FileHash $opencc '84E35E5ECFAD445A64C0DCD6567D9E9F3A6AED9A6FFD89CDBC071F36CB9E089E'
New-Item -ItemType Directory -Force 'deps\data\opencc' | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $opencc))
try {
    $dataDirectory = (Resolve-Path 'deps\data\opencc').Path
    foreach ($file in 't2s.json','TSCharacters.ocd2','TSPhrases.ocd2','LICENSE') {
        $entry = if ($file -eq 'LICENSE') { "OpenCC-1.1.9.dist-info/$file" } else { "opencc/clib/share/opencc/$file" }
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry($entry), (Join-Path $dataDirectory $file), $true)
    }
} finally {
    $zip.Dispose()
}

if (!(Test-Path 'deps\rime\dist\lib\rime.dll')) {
    $archive = 'deps\rime.7z'
    Get-File 'https://github.com/rime/librime/releases/download/1.19.0/rime-1.19.0-Windows-msvc-x64.7z' $archive
    Confirm-FileHash $archive 'BBE49F598D85F6877637DDC912EB2915CC9E0D3901CF0853D64296AE6606E124'
    $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe'
    & $sevenZip x $archive '-odeps\rime' -y
    if ($LASTEXITCODE -ne 0) { throw 'librime extraction failed' }
}
Confirm-FileHash 'deps\rime\dist\lib\rime.dll' '7AAB70F90D28F668A92C7F6F769787F6D02ED6A485B50DF49E66DCDEF9CB5A71'
Get-File 'https://raw.githubusercontent.com/rime/librime/1.19.0/LICENSE' 'deps\rime\LICENSE'

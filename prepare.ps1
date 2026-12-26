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

# THUOCL IT is a build input. Only the derived offline index is packaged.
New-Item -ItemType Directory -Force deps\thuocl | Out-Null
$it = 'deps\thuocl\THUOCL_IT.txt'
if (!(Test-Path $it)) {
    Get-File 'https://raw.githubusercontent.com/thunlp/THUOCL/a30ce79d895d01ab5132a5c74c29703ff7efb4cc/data/THUOCL_IT.txt' $it
}
Confirm-FileHash $it 'E8CD42C9F5559735FA3BFB91515CBE051F991EFD4A803038A1D5C0DA85AF3526'

# Wanxiang base dictionary v18.4.2 (CC-BY-4.0) and LTS grammar model (CC-BY-4.0).
New-Item -ItemType Directory -Force deps\wanxiang, deps\wanxiang\clean_dicts, deps\gram | Out-Null
$wxZip = 'deps\wanxiang\rime-wanxiang-base.zip'
if (!(Test-Path $wxZip) -or (Get-Item $wxZip).Length -ne 26349428) {
    Get-File 'https://github.com/amzxyz/rime-wanxiang/releases/download/v18.4.2/rime-wanxiang-base.zip' $wxZip
}
Confirm-FileHash $wxZip '34F4FCB80F1CB0A4381F360AB10F22492577B0021F7948A1465B5A5B6DE17B84'
if (!(Test-Path 'deps\wanxiang\extracted\dicts\jichu.dict.yaml')) {
    Expand-Archive -Path $wxZip -DestinationPath 'deps\wanxiang\extracted' -Force
}

$gramFile = 'deps\gram\wanxiang-lts-zh-hans.gram'
if (!(Test-Path $gramFile) -or (Get-Item $gramFile).Length -ne 383997996) {
    curl.exe -fLsS -C - --retry 5 --retry-delay 3 --max-time 900 'https://github.com/amzxyz/RIME-LMDG/releases/download/LTS/wanxiang-lts-zh-hans.gram' -o $gramFile
    if ($LASTEXITCODE -ne 0) { throw "Download failed: wanxiang-lts-zh-hans.gram" }
}
Confirm-FileHash $gramFile 'F524299E34277883F36068EC2CD036BAC91D16656C39F66279C91408AA0A742B'

# Strip tone marks to plain lowercase ASCII pinyin so readings and T9 algebra match cleanly.
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Text;
using System.Globalization;
public static class WanxiangStrip {
    static string MapTone(char c) {
        switch (c) {
            case '\u0101': case '\u00e1': case '\u01ce': case '\u00e0': return "a";
            case '\u014d': case '\u00f3': case '\u01d2': case '\u00f2': return "o";
            case '\u0113': case '\u00e9': case '\u011b': case '\u00e8': return "e";
            case '\u012b': case '\u00ed': case '\u01d0': case '\u00ec': return "i";
            case '\u016b': case '\u00fa': case '\u01d4': case '\u00f9': return "u";
            case '\u01d6': case '\u01d8': case '\u01da': case '\u01dc': case '\u00fc': return "v";
            case '\u0144': case '\u0148': case '\u01f9': return "n";
            case '\u1e3f': return "me";
            default: return null;
        }
    }
    public static int ConvertTable(string srcPath, string dstPath, string tableName) {
        var utf8 = new UTF8Encoding(false);
        int kept = 0;
        using (var reader = new StreamReader(srcPath, utf8))
        using (var writer = new StreamWriter(dstPath, false, utf8)) {
            writer.NewLine = "\n";
            writer.WriteLine("---");
            writer.WriteLine("name: " + tableName);
            writer.WriteLine("version: \"wanxiang-18.4.2-clean\"");
            writer.WriteLine("sort: by_weight");
            writer.WriteLine("...");
            bool inBody = false;
            var sb = new StringBuilder(64);
            string line;
            while ((line = reader.ReadLine()) != null) {
                if (!inBody) { if (line == "...") inBody = true; continue; }
                if (line.Length == 0 || line[0] == '#') continue;
                var parts = line.Split('\t');
                if (parts.Length < 2) continue;
                sb.Clear();
                string raw = parts[1].Replace("m\u0300", "me");
                foreach (char ch in raw) {
                    string m = MapTone(ch);
                    if (m != null) sb.Append(m);
                    else if (ch >= 'A' && ch <= 'Z') sb.Append((char)(ch - 'A' + 'a'));
                    else if (ch >= 'a' && ch <= 'z') sb.Append(ch);
                    else if (ch == ' ' || ch == '\t') sb.Append(' ');
                }
                string norm = sb.ToString().Normalize(NormalizationForm.FormD);
                sb.Clear();
                foreach (char ch in norm) {
                    if (CharUnicodeInfo.GetUnicodeCategory(ch) != UnicodeCategory.NonSpacingMark)
                        sb.Append(ch);
                }
                var syls = sb.ToString().Split(new char[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                if (syls.Length == 0) continue;
                bool valid = true;
                foreach (var sy in syls) {
                    foreach (char ch in sy) { if (ch < 'a' || ch > 'z') { valid = false; break; } }
                    if (!valid) break;
                }
                if (!valid) continue;
                writer.Write(parts[0]);
                writer.Write('\t');
                writer.Write(string.Join(" ", syls));
                if (parts.Length >= 3) {
                    string w = parts[2].Trim();
                    bool isDigits = w.Length > 0;
                    foreach (char ch in w) { if (ch < '0' || ch > '9') { isDigits = false; break; } }
                    if (isDigits) { writer.Write('\t'); writer.Write(w); }
                }
                writer.WriteLine();
                kept++;
            }
        }
        return kept;
    }
}
'@
foreach ($t in 'zi','jichu','duoyin','diming','mingren','yiren') {
    $src = "deps\wanxiang\extracted\dicts\$t.dict.yaml"
    $dst = "deps\wanxiang\clean_dicts\$t.dict.yaml"
    if (!(Test-Path $dst) -or (Get-Item $dst).Length -lt 1000) {
        $n = [WanxiangStrip]::ConvertTable((Resolve-Path $src).Path, (Join-Path (Resolve-Path 'deps\wanxiang\clean_dicts').Path "$t.dict.yaml"), $t)
        Write-Output "Converted $t -> $n entries"
    }
}

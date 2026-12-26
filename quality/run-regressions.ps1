[CmdletBinding()]
param([switch]$Measure)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$run = Join-Path $root 'run'
$work = Join-Path ([IO.Path]::GetTempPath()) ('NineKeyTsf-' + [guid]::NewGuid().ToString('N'))
foreach ($file in 'user\build\nine_key_probe.schema.yaml','shared\lua\nine_key.lua','shared\nine_key_terms.tsv') {
    if (!(Test-Path -LiteralPath "$run\$file" -PathType Leaf)) {
        throw "Missing $file. Run build.cmd and NineKeyTsf.exe --deploy before testing."
    }
}
New-Item -ItemType Directory -Path "$work\custom" | Out-Null
Write-Output "Test directory: $work"
Push-Location -LiteralPath $work
try {
    & cl.exe /nologo /EHsc /utf-8 /W3 /DUNICODE /D_UNICODE /DNOMINMAX "/I$root\deps\rime\dist\include" "/I$root\src" `
        "$PSScriptRoot\recovery.cpp" "$root\src\rime_engine.cpp" "$root\src\quality_probe.cpp" /link user32.lib psapi.lib
    if ($LASTEXITCODE) { throw "Compiler exited with $LASTEXITCODE" }
    [IO.File]::WriteAllText("$work\phrases.tsv", "固定短语`tnihao`n")
    & "$PSScriptRoot\New-NineKeyPhrases.ps1" -Source "$work\phrases.tsv" -Destination "$work\custom\nine_key_phrases.txt"
    & .\recovery.exe $run $work
    if ($LASTEXITCODE) { throw "Recovery test exited with $LASTEXITCODE" }

    if ($Measure) {
        # Give --quality a separate root. Only copy deployed resources, never a profile.
        New-Item -ItemType Directory -Path "$work\shared\lua","$work\user\build" | Out-Null
        Copy-Item -LiteralPath "$run\rime.dll" -Destination $work
        Copy-Item -LiteralPath "$run\shared\opencc" -Destination "$work\shared" -Recurse
        Copy-Item -LiteralPath "$run\shared\lua\nine_key.lua" -Destination "$work\shared\lua"
        Copy-Item -LiteralPath "$run\shared\nine_key_terms.tsv" -Destination "$work\shared"
        Copy-Item -LiteralPath "$run\shared\wanxiang-lts-zh-hans.gram" -Destination "$work\shared"
        foreach ($file in 'default.yaml','luna_pinyin.reverse.bin','luna_pinyin.table.bin',
                         'nine_key_probe.prism.bin','nine_key_probe.schema.yaml') {
            Copy-Item -LiteralPath "$run\user\build\$file" -Destination "$work\user\build"
        }
        Copy-Item -LiteralPath "$PSScriptRoot\holdout.tsv" -Destination "$work\quality.tsv"
        & .\recovery.exe --quality $work
        if ($LASTEXITCODE) { throw "Quality probe exited with $LASTEXITCODE" }
        $result = Get-Content -LiteralPath "$work\quality.log" -Encoding UTF8
        if (!($result -match '^summary n=126 ')) { throw 'Expected all 126 samples.' }
        $result -match '^(summary|keypad)'
    }
} finally {
    Pop-Location
}

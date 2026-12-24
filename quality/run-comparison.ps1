$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$pin = '1b6b7d8f02889df9a7fb17e6597bcb4b3835c8f9'
$ice = Join-Path $root 'deps\rime-ice'
$tables = [ordered]@{
    '8105.dict.yaml' = 115728
    'base.dict.yaml' = 16614269
    'ext.dict.yaml' = 11923332
}
New-Item -ItemType Directory -Force (Join-Path $ice 'cn_dicts') | Out-Null
foreach ($name in $tables.Keys) {
    $destination = Join-Path $ice "cn_dicts\$name"
    if (!(Test-Path -LiteralPath $destination) -or
        (Get-Item -LiteralPath $destination).Length -ne $tables[$name]) {
        curl.exe -fsSL --retry 2 --max-time 240 "https://raw.githubusercontent.com/iDvel/rime-ice/$pin/cn_dicts/$name" -o $destination
        if ($LASTEXITCODE -ne 0 -or (Get-Item -LiteralPath $destination).Length -ne $tables[$name]) {
            throw "Incomplete Rime Ice table: $name"
        }
    }
}

$work = Join-Path $root ('build\quality-' + [guid]::NewGuid().ToString())
Write-Output "Comparison directory: $work"
$datasets = 'default.yaml','luna_pinyin.reverse.bin','luna_pinyin.table.bin',
            'nine_key_probe.prism.bin','nine_key_probe.schema.yaml'
foreach ($group in 'A','B') {
    $stage = Join-Path $work $group
    New-Item -ItemType Directory -Force "$stage\user\build" | Out-Null
    Copy-Item .\run\NineKeyTsf.exe,.\run\rime.dll $stage
    Copy-Item .\run\shared "$stage\shared" -Recurse
    Copy-Item .\quality\corpus.tsv "$stage\quality.tsv"
    if ($group -eq 'A') {
        foreach ($file in $datasets) { Copy-Item ".\run\user\build\$file" "$stage\user\build" }
    } else {
        Copy-Item "$ice\cn_dicts" "$stage\shared\cn_dicts" -Recurse
        @'
---
name: luna_pinyin
version: "ice-1b6b7d8"
sort: by_weight
import_tables:
  - cn_dicts/8105
  - cn_dicts/base
  - cn_dicts/ext
...
'@ | Set-Content -Encoding Ascii "$stage\shared\luna_pinyin.dict.yaml"
        $deploy = Start-Process "$stage\NineKeyTsf.exe" -ArgumentList '--deploy' -Wait -PassThru
        if ($deploy.ExitCode -ne 0) { throw "Rime Ice deployment failed: $($deploy.ExitCode)" }
    }
    if (!(Test-Path "$stage\user\build\luna_pinyin.table.bin")) { throw "Missing compiled tables: $stage" }
    $probe = Start-Process "$stage\NineKeyTsf.exe" -ArgumentList '--quality' -Wait -PassThru
    if ($probe.ExitCode -ne 0) { throw "Quality probe $group failed: $($probe.ExitCode)" }
    "Group $group compiled bytes: $(($datasets | ForEach-Object { (Get-Item "$stage\user\build\$_").Length } | Measure-Object -Sum).Sum)"
    Select-String -Path "$stage\quality.log" -Pattern '^summary' | ForEach-Object { $_.Line }
}

$stage = Join-Path $work 'C'
New-Item -ItemType Directory -Force "$stage\user\build" | Out-Null
Copy-Item "$work\B\NineKeyTsf.exe","$work\B\rime.dll","$work\B\quality.tsv" $stage
Copy-Item "$work\B\shared" "$stage\shared" -Recurse
foreach ($file in $datasets) { Copy-Item "$work\B\user\build\$file" "$stage\user\build" }
$status = 0
foreach ($mode in 'learning-baseline','learning-reject','learning-train','learning-verify','quality') {
    $probe = Start-Process "$stage\NineKeyTsf.exe" -ArgumentList "--$mode" -Wait -PassThru
    $status = $status -bor $probe.ExitCode
    Get-Content "$stage\$mode.log" -Tail 3
}
if ($status) { throw "One or more learning or quality checks failed: $status" }

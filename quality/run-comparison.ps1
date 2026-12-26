$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root

$datasets = 'default.yaml','luna_pinyin.reverse.bin','luna_pinyin.table.bin',
            'nine_key_probe.prism.bin','nine_key_probe.schema.yaml'

$work = Join-Path $root ('build\quality-' + [guid]::NewGuid().ToString())
Write-Output "Comparison directory: $work"

# Group A: current Beta with the Wanxiang model, Lua and offline term index.
$stageA = Join-Path $work 'beta-wanxiang-lts'
New-Item -ItemType Directory -Force "$stageA\user\build" | Out-Null
Copy-Item .\run\NineKeyTsf.exe,.\run\rime.dll $stageA
Copy-Item .\run\shared "$stageA\shared" -Recurse
foreach ($file in 'lua\nine_key.lua','nine_key_terms.tsv') {
    if (!(Test-Path -LiteralPath "$stageA\shared\$file" -PathType Leaf)) {
        throw "Missing $file. Run build.cmd and NineKeyTsf.exe --deploy before testing."
    }
}
foreach ($file in $datasets) { Copy-Item ".\run\user\build\$file" "$stageA\user\build" }
Copy-Item .\quality\corpus.tsv "$stageA\quality.tsv"

$probe = Start-Process "$stageA\NineKeyTsf.exe" -ArgumentList '--quality' -Wait -PassThru
if ($probe.ExitCode -ne 0) { throw "Quality probe Beta failed: $($probe.ExitCode)" }
"Group Beta compiled bytes: $(($datasets | ForEach-Object { (Get-Item "$stageA\user\build\$_").Length } | Measure-Object -Sum).Sum)"
Select-String -Path "$stageA\quality.log" -Pattern '^(group|summary|memory|timing)' | ForEach-Object { $_.Line }

# Group B: Optional Luna baseline comparison (requires deps\data\luna_pinyin.dict.yaml and essay.txt)
if ((Test-Path '.\deps\data\luna_pinyin.dict.yaml') -and (Test-Path '.\deps\data\essay.txt')) {
    $stageB = Join-Path $work 'luna-baseline'
    New-Item -ItemType Directory -Force "$stageB\shared\opencc","$stageB\user\build" | Out-Null
    Copy-Item .\run\NineKeyTsf.exe,.\run\rime.dll $stageB
    Copy-Item .\data\default.yaml "$stageB\shared\"
    Copy-Item .\deps\data\luna_pinyin.dict.yaml,.\deps\data\essay.txt "$stageB\shared\"
    Copy-Item .\run\shared\opencc\* "$stageB\shared\opencc\"
    Copy-Item .\quality\corpus.tsv "$stageB\quality.tsv"
    @'
schema:
  schema_id: nine_key_probe
  name: Nine-key TSF probe
  version: "2.0.5"
switches:
  - name: simplification
    reset: 1
engine:
  processors: [speller, selector, navigator, express_editor]
  segmentors: [abc_segmentor, fallback_segmentor]
  translators: [script_translator]
  filters: [simplifier, uniquifier]
speller:
  alphabet: "23456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!@#$%^&*"
  initials: "23456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!@#$%^&*"
  delimiter: " '"
  algebra:
    - derive/^([a-z]+)$/\U$1/
    - derive/^([a-z])([a-z]+)$/\U$1\E$2/
    - xlit/abcdefghijklmnopqrstuvwxyz/22233344455566677778889999/
    - abbrev/^([A-Z])[A-Z]*$/\L$1/
    - derive/^[abc]$/!/
    - derive/^[def]$/@/
    - derive/^[ghi]$/#/
    - derive/^[jkl]$/\$/
    - derive/^[mno]$/%/
    - derive/^[pqrs]$/^/
    - derive/^[tuv]$/&/
    - derive/^[wxyz]$/*/
translator:
  dictionary: luna_pinyin
  prism: nine_key_probe
  enable_user_dict: true
  enable_sentence: true
  enable_completion: false
  spelling_hints: 120
  always_show_comments: true
simplifier:
  option_name: simplification
  opencc_config: t2s.json
  tips: none
  inherit_comment: true
'@ | Set-Content -Encoding Ascii "$stageB\shared\nine_key_probe.schema.yaml"
    $deploy = Start-Process "$stageB\NineKeyTsf.exe" -ArgumentList '--deploy' -Wait -PassThru
    if ($deploy.ExitCode -ne 0) { throw "Luna baseline deploy failed: $($deploy.ExitCode)" }
    $probe = Start-Process "$stageB\NineKeyTsf.exe" -ArgumentList '--quality' -Wait -PassThru
    if ($probe.ExitCode -ne 0) { throw "Quality probe luna failed: $($probe.ExitCode)" }
    Select-String -Path "$stageB\quality.log" -Pattern '^(group|summary|memory|timing)' | ForEach-Object { $_.Line }
}

# Group C: isolated learning checks on the same Beta resources.
$stageC = Join-Path $work 'beta-learning'
New-Item -ItemType Directory -Force "$stageC\user\build" | Out-Null
Copy-Item "$stageA\NineKeyTsf.exe","$stageA\rime.dll","$stageA\quality.tsv" $stageC
Copy-Item "$stageA\shared" "$stageC\shared" -Recurse
foreach ($file in $datasets) { Copy-Item "$stageA\user\build\$file" "$stageC\user\build" }
$status = 0
foreach ($mode in 'learning-baseline','learning-reject','learning-train','learning-verify') {
    $probe = Start-Process "$stageC\NineKeyTsf.exe" -ArgumentList "--$mode" -Wait -PassThru
    $status = $status -bor $probe.ExitCode
    Get-Content "$stageC\$mode.log" -Tail 3
}
if ($status) { throw "One or more learning checks failed: $status" }

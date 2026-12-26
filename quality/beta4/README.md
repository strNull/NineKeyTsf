# Beta.4 的可复现实验

先读[验证报告](../../docs/BETA4.md)、[冻结时的约定](protocol.md)和[制样说明](cohort.md)。本目录的表格只含合成样本和汇总。工作目录中的查询、用户库、日志和计时明细请留在本机。所有测试都只对独立源码副本的运行资源执行，禁止指向安装目录或实际个人档案。

## 操作

准备 A、B 两份独立目录，分别检出 `v2.2.0-beta.3` 与 `v2.2.0-beta.4`。按各版本说明生成 `run`，运行项目测试宿主的 `--deploy`，检查 `run/user/build/nine_key_probe.schema.yaml`。在 Beta.4 根目录使用 x64 MSVC 开发者 PowerShell 和 Python 3.12。修改下例中 Beta.3 检出路径后运行。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta3).Path
$b = (Resolve-Path .).Path
$q = "$b\quality"
$c = "$q\beta4\holdout.tsv"
$work = Join-Path $b ('build\beta4-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
python -X utf8 "$q\beta4\check_cohort.py" $b
if ($LASTEXITCODE) { throw 'Cohort mismatch' }
python -X utf8 "$q\beta4\wide.py" "$b\run" "$work\wide"
if ($LASTEXITCODE) { throw 'Control setup failed' }
foreach ($tag in 'A','B','C') {
    $root = if ($tag -eq 'A') { $a } else { $b }
    $run = if ($tag -eq 'C') { "$work\wide" } else { "$root\run" }
    $dir = New-Item -ItemType Directory -Path "$work\$tag"
    Push-Location $dir.FullName
    try {
        foreach ($name in 'paired','practice','reading-cost','perf3','alias-test') {
            & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
                "/I$root\src" "/I$b\deps\rime\dist\include" "$q\$name.cpp" `
                "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
            if ($LASTEXITCODE) { throw "Build failed for $name" }
        }
        $legacy = @()
        $aliasOptions = @()
        $rounds = @(1,3)
        if ($tag -eq 'A') { $legacy = @('--legacy'); $aliasOptions = @('--beta3') }
        if ($tag -eq 'C') { $rounds = @(1) }
        python -X utf8 "$q\run-paired.py" .\paired.exe $run $c paired --passes @rounds
        if ($LASTEXITCODE) { throw 'Comparison failed' }
        python -X utf8 "$q\reading-cost.py" .\reading-cost.exe $run $c reading @legacy
        if ($LASTEXITCODE) { throw 'Reading replay failed' }
        python -X utf8 "$q\long-practice.py" .\paired.exe .\practice.exe $run long
        if ($LASTEXITCODE) { throw 'Sentence replay failed' }
        if ($tag -ne 'C') {
            python -X utf8 "$q\long-practice.py" .\paired.exe .\practice.exe $run history --history
            if ($LASTEXITCODE) { throw 'Historical replay failed' }
            python -X utf8 "$q\practice.py" .\practice.exe $run paired press $c
            if ($LASTEXITCODE) { throw 'Shortcut replay failed' }
            python -X utf8 "$q\check-alias.py" .\alias-test.exe $run alias @aliasOptions
            if ($LASTEXITCODE) { throw 'Correction regression failed' }
        }
    } finally { Pop-Location }
}
~~~

- [blind.tsv](blind.tsv) 对应 `paired/summary.tsv` 去掉并行耗时，加版本列。首选需模拟写入恰好一次，结果与目标完全一致且组合已清空。全拼训练取前 64 项，未找到仍计入分母。长句在这一组从不学习。C 先单独冷测，看到首屏差异后追加学习一轮，复测冷档案 492 条排名与第一次完全一致。
- [press.tsv](press.tsv) 对应 `press/summary.tsv`。全拼三轮后依次选择首屏缩写，重启后只读。已完成项的导航和键数由 [practice.cpp](../practice.cpp) 逐键回放，首屏外不猜选。
- [long.tsv](long.tsv) 与 [history.tsv](history.tsv) 对应 `long` 和 `history` 的汇总。两种拼法分别计数，`short` 为两者之和。`inferred` 为一次全拼后的禁学测量，`practice` 为实际主动选择，`restart` 为再次启动，`full-check` 为已练后的全拼。`writes` 只计成功的写入回调。`NA` 表示此轮未测该列。新集保留 13 字以上句子作为边界对照。历史集使用脚本列出的 7 份旧语料，按汉字目标去重。
- [reading.tsv](reading.tsv) 对应 `reading/summary.tsv`。只在首屏找不到时进入拼音，按标准答案选择菜单内正确的最长音节前缀并逐项预览，回到中文区再确认。已知目标只用于模拟选择。`visits` 含无合适选项的进入次数，`locks` 为固定读音次数。`keys_pg`、`keys_pad` 分别估算整项切换和沿拼音逐字移动的两条路径，包括进入、锁音、中文区导航与确认。未完成只计已尝试的操作，不含人工寻找、纠错、放弃或重输。不是物理键盘测速。各表 `p50_us`、`p95_us` 只测每个目标首次展开拼音的调用，受并行任务影响。
- [perf.tsv](perf.tsv) 对每个版本执行 `python -X utf8 "$q\perf3.py" .\perf3.exe $run perf1 --rounds 3 --runtime-only`，再换成 `perf2` 重测。顺序为 ABCCBA，合并两轮 `details.tsv` 的同类时间原始值，采用向上取整分位点。[length.tsv](length.tsv) 用 [run-paired.py](../run-paired.py) 的 `run_worker` 对 `sentence` 分组按 ABCCBA、BCAACB、CABBAC 顺序测量，每次使用独立空档案。取每条整串的首屏解码微秒值，不含翻页、上屏或 TSF 界面渲染。
- 默认版本的拒写、预览与回调恢复单独执行 `quality/run-regressions.ps1`。`--replay` 必须让测试宿主具备可用光标，隐藏窗口可能无法验证位置变化。

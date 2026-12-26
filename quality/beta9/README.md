# Beta.9 复测

[验证报告](../../docs/BETA9.md) · [测前约定](protocol.md) · [自然搭配](natural.md) · [转场](switch.md)

各自检出 `v2.2.0-beta.8` 和 `v2.2.0-beta.9`，按构建说明准备依赖，在各自根目录用 `build.cmd` 编译，在各自 `run` 目录用测试宿主 `--deploy` 部署公开数据。只用独立构建和临时档案，无需注册或安装。不要指向用户目录或已安装的版本。

在 B 根目录打开 x64 MSVC 开发者 PowerShell，用 Python 3.12。先修改 A 的检出路径。脚本使用 B 的测试源文件和各自的引擎，运行时不读取私人词库。保持机器负载稳定，测速时不要并行执行其他测试。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta8).Path
$b = (Resolve-Path .).Path
$q = "$b\quality"
$work = New-Item -ItemType Directory -Path "$b\build\test-$([guid]::NewGuid())"
function Invoke-NineKeyTest([string]$script, [string[]]$parameters) {
    & python -X utf8 "$q\$script" @parameters
    if ($LASTEXITCODE) { throw "Failed $script" }
}
Push-Location $work.FullName
try {
    foreach ($tag in 'A','B') {
        $root = if ($tag -eq 'A') { $a } else { $b }
        New-Item -ItemType Directory -Path $tag | Out-Null
        Push-Location $tag
        try {
            $tests = @('beta7\context','beta9\correction','paired','practice')
            if ($tag -eq 'B') { $tests += 'alias-test' }
            foreach ($test in $tests) {
                & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
                    "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$test.cpp" `
                    "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
                if ($LASTEXITCODE) { throw "Build failed for $test" }
            }
        } finally { Pop-Location }
        Invoke-NineKeyTest 'beta9\correction.py' @(".\$tag\correction.exe","$root\run","correction-$tag")
    }
    $pair = @('.\A\context.exe','.\B\context.exe',"$a\run","$b\run")
    foreach ($mode in 'quality','chains','legacy','learned') {
        Invoke-NineKeyTest 'beta8\compare.py' (@($mode) + $pair + @($mode,'--beta9'))
    }
    foreach ($mode in 'quality','chains') {
        Invoke-NineKeyTest 'beta8\compare.py' (@($mode) + $pair + @("prior-$mode",'--beta9','--prior'))
    }
    Invoke-NineKeyTest 'beta8\compare.py' (@('joined') + $pair + @('joined','--beta9','--split','chains'))
    Invoke-NineKeyTest 'beta8\compare.py' (@('joined') + $pair + @('prior-joined','--beta9','--prior','--split','prior-chains'))
    Invoke-NineKeyTest 'check-alias.py' @('.\B\alias-test.exe',"$b\run",'alias','--confidence')
    foreach ($mode in 'timing','sentences') {
        Invoke-NineKeyTest 'beta8\compare.py' (@($mode) + $pair + @($mode,'--beta9'))
    }
    Invoke-NineKeyTest 'beta9\stages.py' @('.\B\paired.exe',"$b\run",'stages')
    Invoke-NineKeyTest 'beta8\compare.py' (@('timing') + $pair + @('repeat','--beta9'))
    Invoke-NineKeyTest 'beta8\compare.py' (@('sentences') + $pair + @('reverse','--beta9','--reverse'))
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

## 文件与口径

- [compare.py](../beta8/compare.py) 默认仍测 Beta.7 和 Beta.8。加 `--beta9` 比较 Beta.8 与 Beta.9。复用 [Beta.7 回放器](../beta7/context.cpp)，跑前按原始字节检查 SHA-256。数据列沿用 [Beta.8 的说明](../beta8/README.md)。每版的 `run` 提供预编译公开资源，测试可写档案在各自的工作目录。
- [quality.tsv](quality.tsv) 和 [chains.tsv](chains.tsv) 分别测直接给定上文与自己打出前后两段。前者每组禁学，后者每行新进程、新档案，前段在前 64 找到时会确认并学习，后段禁学。首屏成功须写入完全相同的文本且只写一次，首屏外只计名次。以无上文首选为基准统计改对和误改，另与 Beta.8 同条件逐行比较。错配只轮换前文，重复目标不增加独立样本数。
- [旧集首选](prior-quality.tsv)、[旧集两段](prior-chains.tsv) 使用 `--prior`。[更早两组](legacy.tsv) 使用 `legacy`。保留普通、刻意误导和错配三种不同输入分布，不能简单平均。
- [连打](joined.tsv) 和 [旧集连打](prior-joined.tsv) 是查看两段结果后追加的探索。`--split` 必须指向对应的完整 `chains` 目录，按行校验输入。连打将两段全拼直接拼接，无上文、禁学。比较相同目标的整段成功率和仅某种方式成功的数量。在两种方式都首屏成功的交集中，用编码长度加上每次确认 1 键、每次导航 `(名次−1) // 4 + (名次−1) % 4` 键估算。不能外推翻页成本。
- [学习](learned.tsv) 先全拼练一次，再以相同档案测三种上文。[纠错测试](correction.py)用[独立进程](correction.cpp)从 Beta.7 同音挑战集筛选。B 前文恰好把 B 从非首选提到第一，A 在首屏且不在第一时入组。先在 B 前文下选择 A，再改选 B，分别记录即时和重启后的三个条件。禁学对照使用另一个档案。`both_natural` 要求 A 和 B 在各自自然前文后均居首。`suppress_gain_A` 和 `suppress_loss_A` 用同档案无前文名次估算放弃 B 提示的影响。见 [Beta.8](correction-beta8.tsv) 和 [Beta.9](correction-beta9.tsv)。
- [无上文回归](regression.tsv) 沿用 [Beta.6 方法](../beta6/README.md)，取两版各自的 `paired.exe` 与 `practice.exe`，第一组全拼学习轮数 0、1、3，第二组仅测冷启动。用 `details.tsv` 按顺序核对除耗时外的各列。`short` 合并简拼和混拼，`full` 含长句，`press` 只看首屏。
- [模拟停顿](pause.tsv) 为隔离对照。仅在 B 的额外运行副本中，将 `confident` 的函数体替换为 `return gain >= 3.5 and margin >= 2 and boundaryHits(left, text) > 0`，其余不变。按 `quality --beta9 --prior` 的方式比较原始 B 和这个副本。表里只保留给定及错开前文的试验组，以原始 B 为参照。没有采集或拟合真实停顿。
- [第一轮计时](timing.tsv)、[复测](repeat.tsv)、[长句](sentences.tsv) 沿用 Beta.8 的分块反转顺序。长句的前文取新集前 24 行，只用于触发计算。时间单位为微秒，内存单位为字节。[分段计时](stages.tsv) 单独用 [stages.py](stages.py) 和 [paired.cpp](../paired.cpp) 的 `stages` 模式，把 24 句回放三次，逐键分段测量。`rest_579` 是首位以后的内部编码 5、7、9。每个分组的 `n` 为键数，各阶段属于同一组键。
- [长句反序复测](reverse.tsv) 取 `reverse\sentences.tsv`。每组六句交换四个条件的执行顺序，其他设置相同。首轮和反序轮分别统计，保留异常慢的测量。

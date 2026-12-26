# Beta.8 复测

[验证报告](../../docs/BETA8.md) · [先验约定](protocol.md) · [连续搭配](natural.md) · [换话题](switch.md)

准备两个独立检出，分别为 A `v2.2.0-beta.7` 和 B `v2.2.0-beta.8`。按各版本的构建说明准备资源，执行 `build.cmd`，在各自 `run` 下用测试宿主 `--deploy` 部署公开数据。无需安装或注册。不要用安装目录、实际输入记录或个人词库。

从 B 根目录打开 x64 MSVC 开发者 PowerShell，使用 Python 3.12。修改 A 的检出路径。脚本对照两版真实的引擎和 Rime 运行资源。每次测试使用新目录，测时不要并行构建或跑其他回放。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta7).Path
$b = (Resolve-Path .).Path
$q = "$b\quality"
$work = New-Item -ItemType Directory -Path "$b\build\test-$([guid]::NewGuid())"
function Invoke-NineKeyTest([string]$script, [string[]]$arguments) {
    & python -X utf8 "$q\$script" @arguments
    if ($LASTEXITCODE) { throw "Failed $script" }
}
Push-Location $work.FullName
try {
    foreach ($tag in 'A','B') {
        $root = if ($tag -eq 'A') { $a } else { $b }
        New-Item -ItemType Directory -Path $tag | Out-Null
        Push-Location $tag
        try {
            $tests = @('beta7\context','paired','practice')
            if ($tag -eq 'B') { $tests += 'alias-test','perf3' }
            foreach ($test in $tests) {
                & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
                    "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$test.cpp" `
                    "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
                if ($LASTEXITCODE) { throw "Build failed for $test" }
            }
        } finally { Pop-Location }
    }
    foreach ($mode in 'quality','legacy','chains','learned','timing','sentences') {
        Invoke-NineKeyTest 'beta8\compare.py' @($mode,'.\A\context.exe','.\B\context.exe',
            "$a\run","$b\run",$mode)
    }
    Invoke-NineKeyTest 'check-alias.py' @('.\B\alias-test.exe',"$b\run",'alias','--context')
    Invoke-NineKeyTest 'beta5\bench.py' @('.\B\paired.exe','.\B\perf3.exe',"$a\run","$b\run",'long')
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

## 数据与计分

[compare.py](compare.py) 复用 [Beta.7 回放器](../beta7/context.cpp)和[输入校验](../beta7/compare.py)。运行前按文件原始字节校验样本 SHA-256。首选以完整目标相等为准，首屏需实际确认并写对一次，前 64 项只检查是否存在。回放直接高亮目标。首屏成功项按右手向下、向右估算的导航键数为 `(名次−1) // 4 + (名次−1) % 4`。`success_keys` 加上这些成功项的编码键和各一次确认，不含上段、翻页与失败项。

- [quality.tsv](quality.tsv) 与 [legacy.tsv](legacy.tsv) 分别为新集与开发用旧集。`empty` 不给上文，`given` 使用每行拟写的前文，`shiftN` 将整份文件的前文循环错开 N 行，`swap` 互换旧同音对的前文。只打下段全拼，禁学。`gains_vs_empty` 与 `losses_vs_empty` 分别为相对无上文从错变对、从对变错的次数。`gains_vs_beta7` 与 `losses_vs_beta7` 比较相同条件下两个版本。脚本核对首屏集合、首屏外目标名次，以及无上文首屏顺序和目标名次。`all` 包含其下各子组。
- [chains.tsv](chains.tsv) 每一行每一版新开进程，先逐键打前文。前 64 项内找到就确认并允许学习，后段禁学。若找不到前文，按无上文测后段，整对计失败。`both1`、`both8`、`both64` 要求两段都进入相应范围。未通过 TSF 注入真实按键。
- [learned.tsv](learned.tsv) 只测个人保护。每份样本、每个版本各用一个新档案，依次全拼确认可找到的全部后段目标一次。训练时用同一目标作回放器的第一段，随后的第二段禁学。整组完成后在同进程新组合中依次测无上文、原前文和错开 17 行。`trained` 是训练成功数，`lost` 列是相对训练后的无上文丢失的首选。独立的 `--context` 测试还会换进程检查纠错。
- [regression.tsv](regression.tsv) 复用 [Beta.6 复测中的旧集方法](../beta6/README.md)，每版使用对应 `paired.exe` 与 `practice.exe`。核对旧 426 行、两组合成回放及缩写练习除计时外的逐行输出。`full` 含 `sentence`，`short` 合并 `initial` 和 `mixed`，`press` 不查首屏之外。`stage` 数字表示已尝试的全拼学习轮数。
- [timing.tsv](timing.tsv) 按 A 无上文、B 无上文、A 有上文、B 有上文，再反向回放。每区块新进程，依次打两份样本共 240 次，前文直接给定。`peak_ws_bytes` 为进程峰值工作集，`max_private_bytes` 为逐条采样的私有提交量最大值。[long.tsv](long.tsv) 为 [Beta.5 压力测试](../beta5/bench.py)输出的 `timing.tsv`，两份运行资源共用 B 的调用程序，不带上文，按 ABBA 交错。单位为微秒和字节。
- [sentences.tsv](sentences.tsv) 是初次观察到长句波动后加做的复测。每个版本改用自己的引擎程序。Beta.4 旧集 24 个长句，各回放三遍，每六句一组，四种条件的执行顺序在相邻组间反转。带前文时按序使用连续搭配集最前面的 24 个前段，只用于测量前缀计算成本。两次长测的分组、时钟位置和处理读音的条件不同，结果应分别看。
- 仅在隔离的临时副本中另行统计辅助译器查询次数。每次进入 `env.translator:query` 前计一次，不记录文字。两版分别依次重放 240 个有前文的后段，包括输入前缀、首屏确认时的重建。计数与测速分开。不要将诊断改动或工作目录复制到已安装的输入法。

宿主 `--replay` 额外在开始下一段之前、输入首位数字之后分别等待约 4.1 秒。两次等待只出现在测试宿主内。测试日志和临时词库不应提交。

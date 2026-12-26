# Beta.5 复测

[验证报告](../../docs/BETA5.md) · [预先约定](protocol.md) · [制样与校验](cohort.md)

使用两份隔离检出。A 在 `v2.2.0-beta.4`，B 在 `v2.2.0-beta.5`。按对应版本说明构建并在独立的 `run` 内执行测试宿主的 `--deploy`。不要使用安装目录、个人词库或真实记录。两版本的 `src/rime_engine.cpp` 和头文件相同，可共用一个控制台程序。安装包、系统注册和管理员权限均非前提。

从 B 根目录用 x64 MSVC 开发者 PowerShell、Python 3.12 运行。修改 A 的检出目录。脚本不覆盖之前的试验。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta4\run).Path
$b = (Resolve-Path .\run).Path
$root = (Resolve-Path .).Path
$q = "$root\quality"
$c = "$q\beta5\holdout.tsv"
$work = New-Item -ItemType Directory -Path "$root\build\test-$([guid]::NewGuid())"
function Invoke-NineKeyTest([string]$script, [string[]]$arguments) {
    & python -X utf8 "$q\$script" @arguments
    if ($LASTEXITCODE) { throw "Failed $script" }
}
Invoke-NineKeyTest 'beta4\check_cohort.py' @($root,'--cohort','beta5')
Push-Location $work.FullName
try {
    foreach ($name in 'paired','practice','reading-cost','perf3','alias-test') {
        & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
            "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$name.cpp" `
            "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
        if ($LASTEXITCODE) { throw "Build failed for $name" }
    }
    foreach ($tag in 'A','B') {
        $run = if ($tag -eq 'A') { $a } else { $b }
        New-Item -ItemType Directory -Path $tag | Out-Null
        Invoke-NineKeyTest 'run-paired.py' @('.\paired.exe',$run,$c,"$tag\paired",'--passes','1','3')
        Invoke-NineKeyTest 'practice.py' @('.\practice.exe',$run,"$tag\paired","$tag\press",$c)
        Invoke-NineKeyTest 'long-practice.py' @('.\paired.exe','.\practice.exe',$run,"$tag\long",'--cohort','beta5')
        Invoke-NineKeyTest 'reading-cost.py' @('.\reading-cost.exe',$run,$c,"$tag\reading")
    }
    Invoke-NineKeyTest 'check-alias.py' @('.\alias-test.exe',$b,'alias','--supplement')
    Invoke-NineKeyTest 'beta5\bench.py' @('.\paired.exe','.\perf3.exe',$a,$b,'timing')
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

## 表格口径

- [paired.tsv](paired.tsv)、[long.tsv](long.tsv)、[press.tsv](press.tsv) 和 [reading.tsv](reading.tsv) 分别取各目录的 `summary.tsv`，添加版本列、去掉并行测得的时间列。测试程序只在独立目录生成可写的合成档案。各轮新进程读库，跨轮仅沿用指定的学习结果。
- `paired` 的 `passes` 表示已经尝试全拼多少轮。`measure` 禁学且仅确认首选。每轮 `train` 可从前 64 项准确选词。此组长句始终不训练。`long` 另开空档案，依次测冷缩写、尝试一次全拼、禁学看缩写、主动练首屏缩写、重启看缩写、全拼复测。`NA` 代表没有测这一列。
- `press` 复用三轮全拼后的档案，顺序练首屏简拼、混拼，再重启测量。`no_nav` 的分母是所有尝试。`success_keys` 只计成功项，`observed_keys` 加上未成功项已经按过的键。`reading` 估算按标准答案逐段锁音后再选词的成本，计算方法见 [Beta.4](../beta4/README.md)。
- [changes.tsv](changes.tsv) 对齐每个版本 `details.tsv` 的目标、编码、拼法与轮次，将 `0 < rank <= limit` 记为命中，逐项数新增、丢失。`regression` 另用 `corpus.tsv` 与 `holdout.tsv` 的 426 行，各行取第四列指定的拼法或第二列全拼，移除空格、按 `run-paired.py` 的 T9 映射编码，空白档案运行 `paired.exe` 的 `measure`。此处只计目标名次，不等同完整菜单逐字相同。
- [timing.tsv](timing.tsv) 来自 `timing\timing.tsv`。ABBA 串行，每个区块跑三轮 `perf3`，另跑三轮旧集 24 条长句。`paired.exe timing` 每按一位都刷新候选与普通读音，输出微秒序列。长句 `decode_us` 是每次整串各键耗时之和，`next_key_menu_us` 为去掉第一键后合并统计。短串 `key1_us` 仅含引擎按键调用，`init_us` 为进程内重复记录的启动时间，只有六次独立进程样本。计时不含显示、确认写入或用户思考。

# Beta.7 复测

[验证报告](../../docs/BETA7.md) · [预先约定](protocol.md) · [日常与技术](cohort.md) · [同音对](challenge.md)

在两个隔离目录准备 `v2.2.0-beta.6` 和 `v2.2.0-beta.7`，分别构建并在各自的 `run` 中执行测试宿主的 `--deploy`。以下命令从 Beta.7 根目录开始，使用 x64 MSVC 开发者 PowerShell 和 Python 3.12。修改 A 的路径。无需安装或注册。不要使用安装目录、真实用户档案或私人输入。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta6\run).Path
$b = (Resolve-Path .\run).Path
$root = (Resolve-Path .).Path
$q = "$root\quality"
$work = New-Item -ItemType Directory -Path "$root\build\test-$([guid]::NewGuid())"
function Invoke-NineKeyTest([string]$script, [string[]]$arguments) {
    & python -X utf8 "$q\$script" @arguments
    if ($LASTEXITCODE) { throw "Failed $script" }
}
Push-Location $work.FullName
try {
    foreach ($name in 'beta7\context','alias-test','paired','perf3','practice') {
        & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
            "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$name.cpp" `
            "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
        if ($LASTEXITCODE) { throw "Build failed for $name" }
    }
    Invoke-NineKeyTest 'check-alias.py' @('.\alias-test.exe',$b,'alias','--context')
    foreach ($mode in 'scores','chains','timing') {
        Invoke-NineKeyTest 'beta7\compare.py' @($mode,'.\context.exe',$a,$b,$mode)
    }
    Invoke-NineKeyTest 'beta5\bench.py' @('.\paired.exe','.\perf3.exe',$a,$b,'long')
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

## 对照和读表

`context.exe` 在 A、B 上使用同一份 Beta.7 引擎调用代码，控制 Rime 方案和 Lua 的差异。A 的方案不识别新属性。每次运行创建新工作目录和空白档案，拒绝覆盖旧结果。脚本先验证两份封存 TSV 的 SHA-256。以下各表都不含私人数据。

- [scores.tsv](scores.tsv) 的 `beta6` 和 `empty` 都不提供上文，`correct` 直接给出合成前文，`shiftN` 将同组前文循环移位 N 行，`swap` 交换每对同音词的前文。这里的组指整份文件。各行逐位输入目标全拼，后段禁学。`top8` 要求首屏找到后正确写入一次，`top64` 只要求找到。`gains` 和 `losses` 相对 A。`changed` 也包括两个版本首选都不对但文本变了的行。`both` 只在挑战集总计中统计两边都对的对数。
- `nav` 按首屏从左至右、每行四格，累加 `(名次−1) // 4 + (名次−1) % 4`。`success_keys` 再加这些成功项的编码长度及每项一次确认。程序直接高亮目标并确认，导航为估算值，未包含翻页、首屏失败和上段按键。
- [chains.tsv](chains.tsv) 对每版每行单独启动进程。从空白档案逐键输入前文，在前 64 项内找到才确认并允许常规学习，成功后由引擎传递上文。后段禁学。`prev1`、`prev64` 只看上段，`both1`、`both8`、`both64` 要求两段同时达到对应名次。第二段在首屏外只查名次。此测试不经 TSF 和窗口。
- [regression.tsv](regression.tsv) 使用 [Beta.6 步骤](../beta6/README.md)中的 `run-paired.py`、`practice.py` 和旧 426 条测法。为两版分别用对应的 `src` 编译 `paired.exe`、`practice.exe`。按输入顺序核对 `details.tsv` 中除耗时外的每个字段。`paired` 取旧第一组、`replica` 取旧第二组。`full` 包含另列的 `sentence`。`short` 是 `initial` 与 `mixed` 的并集。`press` 仅走首屏，最后两列召回空缺。不要跨重叠行求和。
- [timing.tsv](timing.tsv) 串行执行 A、B 无上文、B 正确上文，再倒序。每段用同一组 200 条短输入，每次进程重启，单位为微秒和字节。`peak_bytes` 为进程峰值工作集，`max_private_bytes` 为逐条采样的最大私有提交量。[long.tsv](long.tsv) 复用 [ABBA 计时](../beta5/bench.py)测无上文短串及旧集长句。A、B 共用 B 的调用程序。避免在测速时并行构建或跑其他回放。
- `check-alias.py --context` 覆盖拼音预览和锁定、个人缩写的数字位置、主动纠正、禁学、重入、连续 25 次拒写、跨进程重启、跨页重复和四字截断。宿主的 `--replay` 另测键盘、窗口和移动光标。测试宿主会生成本地日志，请勿提交运行目录。

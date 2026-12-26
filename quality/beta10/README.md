# Beta.10 复测

[验证报告](../../docs/BETA10.md) · [测前约定](protocol.md) · [短语](phrases.md) · [长句](sentences.md)

用 `v2.2.0-beta.9` 和 `v2.2.0-beta.10` 两个独立检出作为 A、B。在两边按构建说明准备公开资源，运行 `build.cmd`，再从各自的 `run` 目录运行 `.\NineKeyTsf.exe --deploy` 并等待进程结束。部署会重写拼音索引，不要同时读取同一个构建目录。不要使用个人目录、已安装的程序或输入记录。无需注册输入法。

## 新样本与计时

在 B 的根目录打开 x64 MSVC 开发者 PowerShell。下例用 Python 3.12。调整 A 路径。两版引擎源码、头文件和主指标回放器相同，可以共用测试程序。功能回归取 B 的最新用例。词库、模型、编译后的方案、Lua 和 DLL 各自来自对应版本。计时期间避免并行构建或跑其他测试。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta9\run).Path
$b = (Resolve-Path .\run).Path
$root = (Resolve-Path .).Path
$q = "$root\quality"
$work = New-Item -ItemType Directory -Path "$root\build\test-$([guid]::NewGuid())"
Push-Location $work.FullName
try {
    foreach ($name in 'paired','practice','beta7\context','alias-test','beta9\correction') {
        & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
            "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$name.cpp" `
            "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
        if ($LASTEXITCODE) { throw "Build failed for $name" }
    }
    & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DNOMINMAX `
        "/I$root\deps\rime\dist\include" "$q\sentence-probe.cpp"
    if ($LASTEXITCODE) { throw 'Build failed for sentence-probe' }
    foreach ($mode in 'quality','timing','diagnosis') {
        python -X utf8 "$q\beta10\compare.py" $mode . $a $b $mode
        if ($LASTEXITCODE) { throw "Failed $mode" }
    }
    python -X utf8 "$q\beta10\compare.py" timing . $a $b repeat
    if ($LASTEXITCODE) { throw 'Failed repeated timings' }
    python -X utf8 "$q\check-alias.py" .\alias-test.exe $b alias --continuous
    if ($LASTEXITCODE) { throw 'Failed alias checks' }
    python -X utf8 "$q\beta9\correction.py" .\correction.exe $b correction
    if ($LASTEXITCODE) { throw 'Failed correction checks' }
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

[compare.py](compare.py) 先验证三份文件的 SHA-256，再给每次进程分配新档案。每次复测使用新目录。`quality` 还在本地输出 `ranks.tsv`，可按行核对拼法和变化。用 `a` 表示 Beta.9，`b` 表示 Beta.10。

- [quality.tsv](quality.tsv) 的 `full` 为 daily、tech 各 80 加 sentence 48。简拼、混拼只测 160 条短语。混拼为前两个音节全拼、其余只打首字母。`prior` 是 Beta.9 自然集两段拼接，单列。每个目标在前 64 项中精确匹配，名次 0 表示未找到。首选还必须默认高亮、一次写出正确内容并清空组合。gain、loss 分别是新进入和掉出相应范围的条数。
- 另用 [practice.cpp](../practice.cpp) 逐位刷新并实际调用引擎的移动、高亮和确认，核对新全拼的首屏名次。`nav` 计 `+` 和 `*`，`success_keys` 包括成功项的数字、导航和 `0`。`all_keys` 加上失败项已打的数字。失败项停在首屏，不猜测翻页或分段纠错的成本。空缺用 `-` 表示。
- [timing.tsv](timing.tsv) 中短语每 40 条、长句每 6 条交替先跑 A 或 B，第二轮交换每组次序。`total` 由 [context.cpp](../beta7/context.cpp) 测量，含逐键刷新及读音，不含找名次、确认、窗口绘制和人手停顿。两轮检查同版首屏一致。内存是测试进程峰值工作集和采样私有字节最大值。
- 另用 [paired.cpp](../paired.cpp) 分段计时。`stages_total` 为各键的引擎、候选、读音耗时之和。`first` 含开启组合，`rest` 是之后各键，`rest_579` 按内部编码 5、7、9 分组，`engine` 仅计后续各键的 Key 调用。`legacy` 是 Beta.4 的 24 个旧长句。时间单位为微秒，中位数取下中位，P95 取向上取整的顺序统计量，保留最大值。

- [独立复测](repeat.tsv) 取第二次执行的 `repeat\timing.tsv`，与首次计时分开。首次计时有部分时间和一次目录扫描重叠。
- [长句诊断](diagnosis.tsv) 在验收之后追加。复用 [sentence-probe.py](../sentence-probe.py) 和它的独立数据副本，需要约 500 MiB 空间。只测 B，用 Rime 直接查询。direct 输入整串数字，boundary 提供音节分隔，exact 给定准确字母和分隔。split4、split6 从开头按固定字数拆分，各段独立查询，取最差名次。只有每段都正确才算整句成功。分隔和读音来自标注，分段还需额外确认，这几组均不用于计算产品免导航率。

## 历史回归

- [regression.tsv](regression.tsv) 参照 [Beta.6](../beta6/README.md) 方法。用 [run-paired.py](../run-paired.py) 对 `beta6/holdout.tsv` 传 `--passes 1 3`，再用 [practice.py](../practice.py) 跑首屏练习。对 `beta6/replica.tsv` 只传空的 `--passes`。`original` 依次读取 `corpus.tsv` 和 `holdout.tsv`，去掉空行和注释，有第四列时以它为拼法，其他取第二列。转成内部数字后用 `paired.exe measure` 逐条核对。`short` 是简拼与混拼之和，`sentence` 已包含在 `full`。`rank_changes` 计目标名次变化。
- [上文](context.tsv)及[学习](learned.tsv)沿用 [Beta.9 的方法](../beta9/README.md) 跑 `quality`、`learned`，参数 `--beta9` 指定语料。原脚本固定输出 beta8、beta9，归档时按实际输入顺序改为 beta9、beta10。另见[纠错](correction.tsv)。固定短语、拒写恢复、混拼翻页、补全、删除、读音和重启在 `--continuous` 单独验证。

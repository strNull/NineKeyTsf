# 九键输入回归与质量评测

## RC.1 功能冻结与验收

[验收记录](../docs/RC1.md)和[复测步骤](rc1/README.md)覆盖独立控件、真实应用、安装器故障注入、升级与回退、合成词库恢复、持续回放和偶发慢键。安装和系统发键仅在临时虚拟机中执行。

## v2.2.0-beta.12 收尾验证

见[验证报告](../docs/BETA12.md)和[复测命令](beta12/README.md)。本轮使用两套独立编译的引擎，分别核对首次输入、个人纠错、按键和确认耗时。统计功能默认关闭，只能在隔离目录运行管理脚本测试。

## v2.2.0-beta.8 上文可信度

[验证报告](../docs/BETA8.md)和[复测步骤](beta8/README.md)区分连续搭配、普通转场、刻意误导和循环错配，逐项核对原本正确却被上文改错的候选。两份 120 条的合成样本均已使用，后续仅作回归。

## v2.2.0-beta.7 连续输入消歧

[验证报告](../docs/BETA7.md)和[复测步骤](beta7/README.md)区分无上文、指定上文、错误上文和真实分两次确认的引擎回放。120 条日常与技术搭配、40 对同音目标已使用，后续仅作回归。个人学习、无上文旧集和性能分开统计。

## v2.2.0-beta.6 陌生全拼首选

见[两组逐键结果](../docs/BETA6.md)和[复测步骤](beta6/README.md)。新增全拼首屏按键回放、公开词条覆盖分组、三字索引核对和同码纠错。两组均已使用，今后仅作回归。

## v2.2.0-beta.5 整句召回与免导航

见[验证记录](../docs/BETA5.md)和[复测步骤](beta5/README.md)。测试分开报告首次、全拼练习、缩写主动选择和重启后的结果。新增逐键耗时及拒写回放。已使用的独立集以后仅作回归。

## v2.2.0-beta.4 首选、纠错与长表达学习

见[结果与限制](../docs/BETA4.md)和[复测步骤](beta4/README.md)。默认研发版保留原生单句搜索。新增加的多句对照只生成隔离测试资源。新语料已用于验证，今后仅作回归。

## v2.2.0-beta.3 同词对照

先读 [Beta.3 报告](../docs/BETA3.md)和[留出集协议](beta3-holdout.md)。两份源码都按下方引擎回归说明构建并部署，只在隔离环境中运行。将旧版路径指向 `v2.2.0-beta.2`，在 Beta.3 的 x64 MSVC 开发者 PowerShell 中执行。Python 3.12 只用标准库。每个工作目录只用一次，禁止用已安装的运行时、私人词库或真实输入记录。

~~~powershell
$old = (Resolve-Path ..\NineKey-beta2).Path
$new = (Resolve-Path .).Path
$q = "$new\quality"
$wx = "$new\deps\wanxiang\clean_dicts"
$corpus = "$q\beta3-holdout.tsv"
$work = Join-Path $new ('build\bench-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work -Force | Out-Null
Push-Location $work
try {
    foreach ($v in 'A','B') {
        $root = if ($v -eq 'A') { $old } else { $new }
        $run = "$root\run"
        foreach ($name in 'paired','practice','perf3','alias-test') {
            if ($name -eq 'alias-test' -and $v -eq 'A') { continue }
            & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
                "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$name.cpp" `
                "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
            if ($LASTEXITCODE) { throw "Build failed for $name" }
        }
        python -X utf8 "$q\run-paired.py" .\paired.exe $run $corpus "paired-$v" --passes 1 3
        if ($LASTEXITCODE) { throw 'Paired run failed' }
        python -X utf8 "$q\practice.py" .\practice.exe $run "paired-$v" "cold-$v" $corpus --cold
        if ($LASTEXITCODE) { throw 'Cold replay failed' }
        python -X utf8 "$q\practice.py" .\practice.exe $run "paired-$v" "practice-$v" $corpus
        if ($LASTEXITCODE) { throw 'Practice failed' }
        python -X utf8 "$q\collisions.py" .\paired.exe $run "paired-$v" "practice-$v" $wx "conflicts-$v"
        if ($LASTEXITCODE) { throw 'Collision checks failed' }
        python -X utf8 "$q\perf3.py" .\perf3.exe $run "perf-$v" --rounds 3 --runtime-only
        if ($LASTEXITCODE) { throw 'Performance checks failed' }
        python -X utf8 "$q\run-paired.py" .\paired.exe $run "$q\lexicon-holdout.tsv" "extra-$v" --passes
        if ($LASTEXITCODE) { throw 'Extra corpus failed' }
    }
    python -X utf8 "$q\check-alias.py" .\alias-test.exe "$new\run" alias
    if ($LASTEXITCODE) { throw 'Alias checks failed' }
    python -X utf8 "$q\lexicon-probe.py" "$q\lexicon-holdout.tsv" `
        "$wx\jichu.dict.yaml" "$new\run\shared\nine_key_terms.tsv"
    if ($LASTEXITCODE) { throw 'Lexicon diagnostic failed' }
} finally { Pop-Location }
~~~

- 只保留汇总结果。原始记录、词库和工作目录不提交。[配对](beta3-results.tsv)、[追加验证](beta3-extra.tsv)、[按键](beta3-practice.tsv)、[冲突](beta3-conflicts.tsv)、[性能](beta3-perf.tsv)分别对应上述各次运行的 `summary.tsv`，汇总时补版本列，按键表另加 `profile` 区分首次和练习。时间单位为微秒。
- [按键回放](practice.py)在首屏内逐步移动高亮。练习后另起进程关闭学习再测。`train` 是顺序选词，不能当作静态免导航表现。[冲突探针](collisions.py)使用同码的最高频万象全拼词，复制档案再纠正。`correct` 的 `confirmed` 是成功改选次数，`restart` 才是改选后首选次数。
- [性能探针](perf3.py)每键刷新菜单。仅在复现 Beta.2 额外用户库成本时省略 `--runtime-only`，会另复制两套测试资源。长句实验的命令和适用范围见[独立说明](../docs/BETA3-SENTENCES.md)。
- [第二批 96 个目标](lexicon-holdout.tsv)按字数和领域配额独立拟写，未读取词表整词或候选结果。与历史目标去重并核验单字。3、4、5、6 字各有 16 个日常和 8 个技术目标。UTF-8 LF 的 SHA-256 为 `84b958a1d1712ea3afc977bbbc094353104534dd53608d60562b986dff520585`。[词表探针](lexicon-probe.py)只评估数字索引的覆盖，未改运行词库。

## v2.2.0-beta.2 同词对照

以下命令应在 [Beta.2 标签](https://github.com/strNull/NineKeyTsf/tree/v2.2.0-beta.2)中运行。新版简码回归包含不同的重码预期。

[实验记录](../docs/BETA2.md)和[分组数据](beta2-results.tsv)使用[独立留出集](beta2-holdout.md)。先在两个独立源码目录分别构建并运行下文的 `--deploy`。对照版可使用 `v2.2.0-beta.1`，本次使用的 `fba2bcf` 只有文档差异。两个版本都用本分支的 [paired.cpp](paired.cpp)，各自链接对应源码中的引擎，各自加载对应版本的资源。避免把新版引擎和旧版方案混搭。

在本分支根目录的 x64 MSVC 开发者 PowerShell 里执行。将第一行换成实际对照源码目录，Python 3.12 只用标准库。

```powershell
$old = (Resolve-Path ..\NineKey-beta1).Path
$new = (Resolve-Path .).Path
$work = Join-Path $new ('build\paired-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work -Force | Out-Null
Push-Location $work
try {
    foreach ($version in 'old','new') {
        $root = if ($version -eq 'old') { $old } else { $new }
        & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
            "/I$root\src" "/I$root\deps\rime\dist\include" "$new\quality\paired.cpp" `
            "$root\src\rime_engine.cpp" /link user32.lib
        if ($LASTEXITCODE) { throw 'Worker build failed' }
        python -X utf8 "$new\quality\run-paired.py" .\paired.exe "$root\run" `
            "$new\quality\beta2-holdout.tsv" $version --passes 1 3
        if ($LASTEXITCODE) { throw 'Paired evaluation failed' }
    }
    & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
        "/I$new\src" "/I$new\deps\rime\dist\include" "$new\quality\alias-test.cpp" `
        "$new\src\rime_engine.cpp" /link user32.lib
    if ($LASTEXITCODE) { throw 'Alias build failed' }
    python -X utf8 "$new\quality\check-alias.py" .\alias-test.exe "$new\run" alias
    if ($LASTEXITCODE) { throw 'Alias checks failed' }
} finally { Pop-Location }
```

每个版本新建两个词库。首次使用一组，累计训练和训练后的测量共用另一组。每个阶段启动独立进程。训练按全拼在前 64 项中选择目标，测量只尝试首选确认，关闭学习。详情见 `details.tsv`，分组见 `summary.tsv`。训练行的 `confirmed` 是显式选词成功数，不能当首选数。测量行的 `confirmed` 才对应免导航确认。下文的额外按键只计首屏内命中。请勿提交工作目录、日志或词库。

[简码回归](check-alias.py)用独立合成短语检查拒写、禁学、回调重入、重启持久化、候选去重、固定短语和指定拼音优先级。对照版可用旧源码编译同一个 [alias-test.cpp](alias-test.cpp)，运行时加 `--baseline`。

## 引擎回归和 Beta.1 历史成绩

按项目 README 准备依赖，在 x64 MSVC 开发者命令行中打开 PowerShell，进入仓库根目录。先构建并部署仓库内的测试资源，无需注册 TSF 或安装输入法。

```powershell
.\build.cmd
if ($LASTEXITCODE) { throw 'Build failed' }
& .\run\NineKeyTsf.exe --deploy | Out-Null
if ($LASTEXITCODE) { throw 'Deploy failed' }
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\quality\run-regressions.ps1 -Measure
```

[引擎回归](recovery.cpp)使用单独的会话词库、共享学习词库和一条合成短语。检查拒绝写入后的页码与高亮、分段确认、拼音约束和预览、写入回调期间的新输入、拒写与成功写入对词频的影响，以及短语的精确匹配。源码中 `64426` 等数字是 Rime 内部电话编码。该测试通过回调模拟宿主写入，无法代替真实应用的兼容性测试。

脚本每次在 `%TEMP%` 下新建随机目录，输出目录名，结束后可删除该目录。省略 `-Measure` 可只跑引擎回归。加上此参数会额外复制模型和预编译资源，在独立进程中用项目的 `VerifyInputQuality` 评测 [126 条合成语料](holdout.tsv)，明细见该目录的 `quality.log`。两项测试都不读取已安装输入法的个人词库。

| 组别 | 样本 | 首选确认 | 首行 | 首屏 |
| --- | ---: | ---: | ---: | ---: |
| 聊天短语 | 18 | 14 | 16 | 17 |
| 日常句子 | 18 | 13 | 13 | 13 |
| 技术讨论 | 18 | 9 | 9 | 9 |
| 长句 | 18 | 7 | 7 | 7 |
| 编程术语 | 18 | 16 | 18 | 18 |
| 技术简拼 | 18 | 0 | 2 | 4 |
| 技术混拼 | 18 | 3 | 4 | 7 |
| 合计 | 126 | 62 | 69 | 75 |

上表为 v2.2.0-beta.1 使用全新词库的结果，前五组采用全拼。各组使用不同目标，不能据此直接比较同一词的不同拼法。语料在首次评测前独立编写，每组等权，不能推算个人日常免导航比例。后续若据此调参，应保留本集做回归，另取新样本评估泛化。

可选运行 `python -X utf8 .\quality\validate_holdout.py`，用项目中的万象单字读音表检查拼音、简拼、混拼规则，同时检查分组和与另外两份测试集的目标去重。多音字在具体语境中的读音仍需人工核对。

## 词库对照与学习测试

完成上面的构建与部署后，可使用 300 条 9 类固定测试语料（[corpus.tsv](corpus.tsv)）和独立学习样本（[personal.tsv](personal.tsv)）。两者互不重叠。

- `高频`（60）、`长词`（40）、`短句`（35）、`长句`（30）、`开发`（40）、`简拼`（30）、`混拼`（20）、`歧义`（25）、`低频`（20）。

以下命令运行基线与对照实验。脚本沿用历史目录名 `v210`，实际运行当前构建的程序和词库。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\quality\run-comparison.ps1
```

脚本在 `build\quality-<随机值>` 中创建隔离测试目录，不访问已安装输入法的个人词库（`%LOCALAPPDATA%\NineKeyTsf\profile`）。编译和推理均在本地离线完成。每组 TSV 明细写入 `quality.log`，按组及总体输出 `top1`、`top8`、`top64`、`input-keys-mean`、`select-keys-mean`、`keys-mean`、`disambiguation`、`empty`、`mean-ms`、`p95-ms` 和 `peak-working-set-MiB`。

## 指标口径

v2.2.0-beta.1 新增 `keypad` 汇总行。保留原来 `case` 的十列，方便与旧报告逐项对照。

- `confirmed` 要求目标排第一、默认高亮在首项、解码器仅写入一次且内容完全一致、提交后无剩余编码或候选。此项使用模拟写入回调，不会训练个人词库。
- `top4` 是第一行，`second-row` 是第 5 至 8 项，`first-screen` 是两行合计，`outside` 为首屏未找到的样本数。
- `nav-keys-on-first-screen` 是首屏命中样本用右手从第 1 项出发、按需用一次加号再按乘号移动到目标列的额外按键总数，未计最后的确认。除以 `first-screen` 得条件平均值。首屏外的样本单列，不能按零次计入平均。

- 排名从 1 开始，`0` 表示直接候选前 64 项未命中；平均排名只统计命中样本。
- 估算按键为编码、翻页和数字确认之和；未直接命中时尝试一次可见拼音约束并计入移动/确认开销。
- 长句准确率为整句完全一致的 Top-1。
- 延迟从新建组合到取得首屏中文和拼音候选，包含打开用户库开销，不含 TSF 调度与界面绘制。
- 个人学习验证用独立目录测试：`--learning-baseline`、`--learning-reject`（确认拒绝写入不污染词库）、`--learning-train`、`--learning-verify`（跨进程读回）。

## v2.1.0 选型结论

- **采用方案**：`rime-wanxiang-base v18.4.2`（简体 6 表去声调）+ `wanxiang-lts-zh-hans.gram`（`383,997,996 B`）+ `abbrev/^([a-z]).+$/$1/` + 万象官方九键惩罚参数。两份数据均为 **CC-BY-4.0**，完整评估数据见 [验收记录](../docs/VALIDATION.md)。
- **未采用方案**：
  - `zh-hans-t-essay-bgw.gram`（40.9 MB，LGPL-3.0）：与繁体 `luna_pinyin` 词表繁简错配导致退化；配万象简体词库虽有改善，但仍低于 `wanxiang-lts-zh-hans.gram`。
  - [雾凇拼音](https://github.com/iDvel/rime-ice)（`1b6b7d8`，**GPL-3.0-only**）：仅用于本地参考基准，因协议限制且短句/高频/Top-64 指标未全面优于万象，不随项目分发。

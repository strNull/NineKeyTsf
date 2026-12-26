# RC.2 延迟与完整性复测

[阶段结果](../../docs/RC2.md) · [新增边界语料](boundary/README.md) · [本地引擎对照](engine/README.md) · [恢复检查](dbcheck/README.md) · [多进程长测](multi/README.md)

这些测试使用独立构建、公开语料和新建的临时档案。不会自动读取安装目录中的个人词库。请勿把安装路径或个人档案传给测试程序。只保留汇总数字用于发表，原始候选、临时档案及日志不得提交。

## 先测一致性，再计时

准备 Python 3.12、VS 2022 x64 开发者 PowerShell。按[引擎构建说明](engine/README.md)准备运行目录。A 使用官方 DLL 的 RC.1 公开构建，B 使用查表、空日志限制及退出修复都已启用的 `candidate`。两边使用相同的公开部署数据。下例中的 `run` 来自独立开发检出。

~~~powershell
$src = (Resolve-Path .).Path
$q = "$src\quality"
$a = "$src\run"
$b = "D:\rc2-build\candidate"
$work = New-Item -ItemType Directory "D:\rc2-qa-$([guid]::NewGuid())"
Push-Location $work.FullName
try {
    foreach ($side in 'a','b') {
        New-Item -ItemType Directory "qa\$side" | Out-Null
        Push-Location "qa\$side"
        try {
            foreach ($probe in 'paired','rc1\soak','rc2\repeat') {
                $name = if ($probe -eq 'paired') {'audit'} else {Split-Path $probe -Leaf}
                cl.exe /nologo /W4 /WX /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
                    "/I$src\src" "/I$src\deps\rime\dist\include" "$q\$probe.cpp" `
                    "$src\src\rime_engine.cpp" /link "/out:$name.exe" user32.lib psapi.lib
                if ($LASTEXITCODE) { throw "Failed $probe" }
            }
        } finally { Pop-Location }
    }
    python -B -X utf8 "$q\rc2\boundary\generate.py"
    if ($LASTEXITCODE) { throw 'Corpus verification failed' }
    foreach ($set in 'all','boundary') {
        python -B -X utf8 "$q\rc2\audit.py" check $set qa $a $b "check-$set"
        if ($LASTEXITCODE) { throw "Changed output on $set" }
    }
    python -B -X utf8 "$q\rc2\audit.py" time full qa $a $b time
    if ($LASTEXITCODE) { throw 'Timing failed' }
    foreach ($round in 'a1','b1','b2','a2') {
        $side = $round[0]
        $run = if ($side -eq 'a') {$a} else {$b}
        python -B -X utf8 "$q\rc1\soak.py" $round --exe "qa\$side\soak.exe" --run $run --seconds 300
        if ($LASTEXITCODE) { throw "Soak failed on $round" }
    }
    python -B -X utf8 "$q\rc2\steady.py" a1 b1 a2 b2
    if ($LASTEXITCODE) { throw 'Matched timing failed' }
} finally { Pop-Location }
~~~

- `check all` 验证此前的 664 条查询，`check boundary` 验证 120 个新目标展开的 240 条。每键比较预编辑、高亮、页号、尾页标记、字母、首屏完整顺序、普通读音及编码偏移。末键额外比较展开读音和后续最多七页。通过单独的回放核对目标在前 64 项内的名次与首选确认。任何差异均返回非零，查看 `diff.tsv`、`hits.tsv` 和仅含序号的 `changes.tsv`。`top1` 比较首选文本，`state` 比较预编辑及页面状态。菜单输出以十六进制编码，仅供本地逐项比较，仍可还原内容。
- `time full` 取 224 条全拼，每块 28 条。八块内分别交替 A、B 顺序，每个子进程使用新档案。计时包括解码、首屏和正常读音。`44` 指内部编码连续两个 4，`narrow` 为总长至少 10、以 `[34568]44` 结束的子集。计时不包含翻页、深度检查、TSF 和绘制。
- [持续输入](steady.py)复用 [RC.1 压力回放](../rc1/soak.py)。先验证每份完整记录，再按每一对较短的轮数逐项配对，核对两边结束动作、拒写和回删步骤。`after_learn` 是允许学习且完成确认之后的下一次起笔，`after_private` 是不学习确认之后的下一次起笔，`after_reenter` 是回调重入之后的下一次起笔。`total_keys` 为一组编码的逐键耗时和，不计确认及编辑步骤。时间为微秒，分位数取最近秩。
- 复现首屏选中就学习的负载时，在新的测试目录下为上面的 `soak.py` 命令追加 `--learn-visible`。先跑 `a1,b1,b2,a2`，再换另一目录跑 `b1,a1,a2,b2`。两次聚合都按 `steady.py a1 b1 a2 b2` 配对。此模式只做 `learn` 和 `cancel`。同一组合的实际选择可能在首屏第 2–8 项，不能据此计算免导航比例。
- [慢首键表](results/slow-first.tsv)统计完整运行，包括配对时舍弃的尾部。各阈值单位是毫秒，使用大于等于。`slow100_engine_us` 为至少 100 ms 的首键在 `Key` 内的时间总和，`slow100_elapsed_us` 还包括取首屏和读音。第二轮新增输入线程 CPU 采样，`rime.log` 中 `soak_slow_first` 按序号输出实耗和线程 CPU 微秒数，首轮未测。分项截断后相加与整体耗时最多相差 2 微秒。不要上传逐键记录。
- [极端连续编码](repeat.cpp)从全新空目录运行 `完整路径\repeat.exe 公开运行目录`，连续输入 80 个内部编码 4，再逐个退回到零。返回非零代表长度、首屏或普通读音等未按预期恢复。输出中每行以操作后的长度标识，输入长度 0 和回删长度 80 没有对应动作，零占位不参与计时。峰值为该进程至采样时的 Windows 峰值，含保存的历史首屏。
- 上下文、启用学习和反向纠错测试沿用 [Beta.12 脚本](../beta12/README.md)。冻结冷测与主动学习后的结果分列。仅在一次性 GitHub 托管 Windows 验收机由专用分支执行 [准备步骤](prepare-guest.ps1)。这一步为该次虚拟机的安装器选择实验 DLL、设置临时版本号，并复用 [RC.1 安装与应用脚本](../rc1/README.md)。正常开发构建和已发布版本没有自动切换到实验引擎。

## 单独定位开库延迟

1. 仅对 `candidate` 的独立诊断副本，在 `guard` 源码目录执行 `git apply --no-index` 加 [open-time.patch](dbcheck/open-time.patch) 的完整路径。使用与实验引擎相同的 MSVC /MT 配置重编该 LevelDB 静态库并重新链接诊断 DLL。不要覆盖性能对照或正常构建。该补丁仅用于计时，未接入构建脚本或安装包。
2. 在另一份 `soak.cpp` 副本中，紧贴 `CHECK(engine.Key(item.digits[i]));` 的前后各插入一行，分别为 `if (!i) fprintf(stderr, "opening %zu\n", iteration);` 和 `if (!i) fprintf(stderr, "opened %zu\n", iteration);`。编译诊断探针并执行两次 `--learn-visible --seconds 300`，各用一个新目录。保留本地输出。
3. 对齐每组首键的两个标记和 `trace.tsv` 序号，中间须恰有一条 `dbprobe`。五列依次为开库到释放内部锁的微秒数、`Recover`、`LogAndApply`、本线程成功调用 `FlushFileBuffers` 的次数及其总微秒数。每轮去掉启动首组后按前一组 `learn` 或 `cancel` 汇总。`other` 是开库耗时减去恢复和应用清单两个阶段，文件同步与这些阶段有重叠。`slow100` 为首键至少 100 ms 的子集。仅提交[匿名汇总](results/open.tsv)。

# Beta.11 复测

[报告](../../docs/BETA11.md) · [主集约定](protocol.md) · [短语](phrases.md) · [长句](sentences.md) · [定向诊断](edges.md) · [追加验证](replica.md)

A 为 `v2.2.0-beta.10`，B 为 `v2.2.0-beta.11`。按[上一轮的构建步骤](../beta10/README.md)分别准备两个独立检出与各自的公开运行资源。用 x64 MSVC、Python 3.12，在 B 的根目录打开开发者 PowerShell。部署需先完成，不要同时写运行目录。不要使用安装目录或个人档案，无需注册输入法。

## 本轮命令

下例将 A 放在相邻目录 `NineKey-beta10`。两版 `src/rime_engine.cpp` 与头文件相同，测试程序共用 B 的版本。只共享只读的相同资源，每个进程使用独立的临时档案。诊断另需约 500 MiB 空间。计时时避免同时构建和执行其他测试。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta10\run).Path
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
    foreach ($mode in 'quality','edges','replica','diagnosis','timing') {
        python -X utf8 "$q\beta10\compare.py" $mode . $a $b $mode --beta11
        if ($LASTEXITCODE) { throw "Failed $mode" }
    }
    python -X utf8 "$q\beta10\compare.py" timing . $a $b repeat --beta11
    if ($LASTEXITCODE) { throw 'Failed repeat timing' }
    python -X utf8 "$q\check-alias.py" .\alias-test.exe $b alias --paths
    if ($LASTEXITCODE) { throw 'Failed alias checks' }
    python -X utf8 "$q\beta9\correction.py" .\correction.exe $b correction
    if ($LASTEXITCODE) { throw 'Failed correction checks' }
    foreach ($mode in 'quality','learned') {
        python -X utf8 "$q\beta8\compare.py" $mode .\context.exe .\context.exe `
            $a $b "context-$mode" --beta9
        if ($LASTEXITCODE) { throw "Failed context $mode" }
    }
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

## 核对方法

- [比较脚本](../beta10/compare.py)按模式验证输入文件 SHA-256。`quality` 生成[主表](quality.tsv)、[读音统计](readings.tsv)及本地逐项 `ranks.tsv`。`full` 包含 160 条短语及 64 条长句。`initial` 和 `mixed` 各取相同的 160 条短语，混拼只把前两个音节打全。`prior` 另取 Beta.9 的 120 条双段拼接。共 664 项。`replica` 单独跑 48 条追加全拼及其 48 条短码，结果存为 [replica-test.tsv](replica-test.tsv)。`edges` 用无上文的 [context.cpp](../beta7/context.cpp) 扫描两组同码句尾，结果存为 [edges-test.tsv](edges-test.tsv)。`changed_first` 包含从一个错误首选换成另一个的情况。
- 名次为目标在前 64 项中的首次精确匹配，0 表示未找到。首选还需一次正确确认，清空组合。`gain` 和 `loss` 分别计新进入和掉出相应范围的条数。两组全拼再用 [practice.cpp](../practice.cpp) 的 `readings` 模式逐键刷新，对首屏项目实际执行移动和确认。`full_a/b` 累加各行能覆盖整串编码的读音数，`prefix_a/b` 计有较短读音的行数。仅记录数量，不能判断某个指定的前缀是否保留。
- `nav` 统计小键盘 `+` 和 `*`，`success_keys` 加上成功项编码及 `0`。`all_keys` 再计首屏失败即停的编码。比较相同成功项时，只取两版名次均为 1–8 的行。第 `r` 名的导航次数为 `(r-1)//4 + (r-1)%4`。未计失败后的翻页、重输与纠错。
- [计时](timing.tsv)单位为微秒。每组 40 个短语或 8 个新长句，旧长句每组 6 个。奇偶组交换先后，两轮反转次序，核对同版首屏稳定。`total` 取逐键输入、刷新候选和读音的累积耗时，不含查目标、确认、窗口绘制与人的停顿。内存是测试进程峰值工作集和采样私有字节的最大值。另一次 [paired.cpp](../paired.cpp) 回放拆出 `first` 首键与 `rest` 后续键。`engine` 只计后续键调用，`stages_total` 包含候选和读音。下中位数，P95 向上取整，保留异常值。
- [复测](repeat.tsv)取第二次运行的 `repeat\timing.tsv`。按每组同名目录内的 `results.tsv` 核对目标排名、确认和首屏内容，忽略计时及内存字段。
- [诊断](diagnosis.tsv)只用 B，复用 [sentence-probe.py](../sentence-probe.py) 直接查 Rime。`direct` 输入原始数字，`boundary` 提供音节分隔，`exact` 给定准确字母与分隔。`split4/6` 固定每 4 或 6 字拆分，所有片段都成功才计入。
- [历史回归](regression.tsv)沿用 [Beta.10 方法](../beta10/README.md#历史回归)，复用上轮最终 B 的原始结果作为 A。`sentence` 是 `full` 的子集。上文脚本的旧版列名 beta8、beta9 按实测顺序改为 beta10、beta11，分别归档为[上文](context.tsv)、[学习](learned.tsv)。[纠错](correction.tsv)另测。`--paths` 包含旧有功能用例及新增的读音竞争、词尾、固定词、学习和改选测试。

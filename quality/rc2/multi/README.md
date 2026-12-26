# 三进程交替输入与异常退出回放

[测试驱动](run.py)同时启动三个独立的 [C++ 探针](multi.cpp)，各自保留一个启用共享学习的 `RimeEngine`，只共用一个新建的合成词库。测试限定在独立构建中，不安装、不注册、不向系统发键。它验证引擎的跨进程行为，实际窗口、焦点和 TSF 的验证另见 [RC.1 验收](../../rc1/README.md)。

## 如何运行

在独立目录中按 [构建说明](../../../README.md#实测与开发)准备公开依赖和已部署的 `run`。在 x64 MSVC 开发者 PowerShell 中从仓库根目录执行下列命令。请使用有足够空间的本地盘，禁止指向安装目录或个人词库。两份构建做对照时各自编译探针、加载对应的运行资源，避免同时计时。

~~~powershell
$src = (Resolve-Path .).Path
$q = "$src\quality\rc2\multi"
$lab = New-Item -ItemType Directory -Path "D:\NineKey-multi-$([guid]::NewGuid())"
Push-Location $lab.FullName
try {
    cl /nologo /W4 /WX /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
        "/I$src\src" "/I$src\deps\rime\dist\include" "$q\multi.cpp" "$src\src\rime_engine.cpp" `
        /link user32.lib psapi.lib
    if ($LASTEXITCODE) { throw 'Failed to build test probe' }
    python -B -X utf8 "$q\run.py" multi.exe "$src\run" smoke --seconds 15 --interrupt 6
    if ($LASTEXITCODE) { throw 'Short test failed' }
    python -B -X utf8 "$q\run.py" multi.exe "$src\run" long --seconds 7200 --interrupt 900 --pause-ms 80
    if ($LASTEXITCODE) { throw 'Long test failed' }
} finally { Pop-Location }
~~~

每次运行必须提供不存在的输出路径。每个工作进程单次响应上限 30 秒。只有正常结束、日志未见错误且输出 `PASS` 后才能使用结果。

## 验证顺序

1. 三个进程分别查询引擎编码 `64`，确认“拟”在首屏且非首选。A 主动选择学习 12 次，B 和 C 无需重启就应读到新首选。
2. C 持有未完成的组合，A 的输入必须被拒绝并保留空候选。C 经 `_Exit(42)` 跳过析构，A、B 及新启动的 C 都应能再次获得学习锁、确认“拟”。计时循环开始前执行一次，此后每隔约 `--interrupt` 秒重复。只模拟持锁进程退出，不模拟数据库写入中断或断电。
3. 复用 [RC.1](../../rc1/soak.py) 读取的 224 条冻结全拼，每次前进 89 条，A、B、C 轮流输入。每次组合持锁期间，下个进程必须被拒绝。目标不在首屏或轮次除以 7 余 1 时取消。其余按奇偶轮次分别执行不学习和学习确认。对其中轮次为 7 的倍数者先拒写一次，检查组合和高亮完整恢复，且此时仍排斥其他进程。下一轮必须能直接换进程。最后再次验证三个进程的学习偏好。
4. `--pause-ms` 在每次组合结束后额外等待，默认 0。总时长包括循环内的等待、采样、争用和重启，不包括初始学习、首轮异常退出和末尾复核。按组合计时，达到目标时完成当前轮再结束。

## 持码退出专项

[快速复现程序](exit-check.py)按固定顺序在第三个进程反复写入、重开、持有组合，再退出并复核另外两个进程。每次运行目录必须全新。示例命令在已编译 `multi.exe` 的空工作目录中执行，使用上文的 `$q`，将 `$run` 指向独立运行目录。

~~~powershell
python -B -X utf8 "$q\exit-check.py" multi.exe $run held --mode crash --rounds 200
python -B -X utf8 "$q\exit-check.py" multi.exe $run normal --mode clean --rounds 50
python -B -X utf8 "$q\exit-check.py" multi.exe $run forced --mode force --rounds 50
~~~

`crash` 调用 `_Exit(42)`，不展开 C++ 栈，但仍触发 Windows 的进程终止 DLL 通知。`clean` 先取消组合再正常退出。`force` 只由父进程终止它自己启动的测试子进程，跳过 DLL 退出通知。`run.py` 默认使用 `crash`，加 `--force-exit` 可单独检查强制终止。两者不能相互替代。超过 30 秒未退出即为失败。按轮次保留退出耗时，不记录输入内容。读回检查只验证已有首选和锁的可用性。

## 读取结果

- `summary.tsv` 给出实际计时、完成组合数、冻结样本的编码键数、异常退出及“拟”首选复核次数。计数不包含未被接受的争用码或学习探针的按键。
- `timing.tsv` 为微秒最近秩分位数。`first` 覆盖引擎从首键到中文与读音查询，排除进程通信和 UI。`blocked` 包含争用失败和空状态检查。`learn`、`private`、`cancel` 之和应等于完成轮数。`reject` 是同一轮确认前的模拟拒写，不另算一次组合。`blocked` 次数等于轮数、拒写次数、异常退出次数之和。
- `resources.tsv` 记录开始、每约 30 秒及结束时各进程的工作集、私有提交量、峰值工作集及句柄数。A、B 持续存活，C 每次重启后 `generation` 递增，峰值按单个进程生命周期比较。映射文件可能共享，三个进程的工作集不能直接相加作为物理内存。
- 仅汇总表可用于报告。`multi-profile` 和所有日志保留在本地。重复学习、进程间抢锁和手动停顿会影响耗时，不能由此推断真实应用的日常免导航率。

# RC.1 验收复测

[验收结果和未完成项](../../docs/RC1.md) · [编辑控件和 TSF 回放](apps/README.md) · [安装器故障注入和词库恢复](installer/README.md)

以 `v2.2.0-beta.12` 为对照组。按 [Beta.12 构建步骤](../beta12/README.md)分别构建归档版和当前源码，在各自新建的 `run` 下部署，不做系统注册。用同一份 `quality/paired.cpp`、`quality/practice.cpp` 分别链接两边的引擎，执行该文档的 `quality ... --beta12` 命令。核对 `quality.tsv`、`readings.tsv` 和 `ranks.tsv` 最后两列。只保留汇总。此前已经使用过的语料仅用于回归。

## 离线连续回放

使用 x64 MSVC 开发者 PowerShell 和 Python 3.12，从仓库根目录运行。每次选新的本地工作目录。`run` 必须是独立部署的公开构建，禁止传入个人词库或安装目录。测试会产生逐键计时、诊断日志和合成档案，均留在临时目录。

~~~powershell
$src = (Resolve-Path .).Path
$work = New-Item -ItemType Directory -Path "$src\build\qa-$([guid]::NewGuid())"
$qa = "$src\quality\rc1"
Push-Location $work.FullName
try {
    foreach ($tool in "$qa\soak.cpp","$src\quality\paired.cpp") {
        cl /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
            "/I$src\src" "/I$src\deps\rime\dist\include" $tool "$src\src\rime_engine.cpp" `
            /link user32.lib psapi.lib
        if ($LASTEXITCODE) { throw 'Failed to build probe' }
    }
    python -X utf8 "$qa\soak.py" duration --exe soak.exe --run "$src\run" --seconds 1800
    if ($LASTEXITCODE) { throw 'Failed soak or restart assertions' }
    python -X utf8 "$qa\soak-compare.py" sessions --build "$src"
    if ($LASTEXITCODE) { throw 'Failed session comparison' }
    python -X utf8 "$qa\diagnose.py" paired.exe "$src\run" controls
    if ($LASTEXITCODE) { throw 'Failed timing controls' }
} finally { Pop-Location }
~~~

- `soak.py` 先测试合成用户词库的进程互斥。第一个子进程学习“拟”12 次，保留一个未结束的组合，第二个进程不得占用同一词库。第一个进程跳过正常析构退出，第三个进程必须能拿到锁并读回首选。这一项不模拟断电、系统重启或写入中断。
- 单线程无人工间隔运行 224 个冻结全拼，步长 89 循环换序。按组合序号对 13 取余，交叉覆盖编辑、取消、首屏选词、拒写再确认、确认回调重入、学习和不学习。拒写后逐项核对候选、预编辑和光标，确认后检查清空。每 64 组取一次进程资源快照。
- `python "$qa\soak.py" "$($work.FullName)\duration"` 可以重算耗时表、资源快照和重复慢键。三个表分别对应 `timing`、`resources`、`hotspots`。微秒取最近秩分位数。首键包含本次组合建会话的成本，后续键按引擎、中文列表和读音查询计时，编辑重输单列。`rest_44` 指标准化引擎编码末两位为 `44`，`rest_9th_579` 是其余第九位为 `5/7/9` 的子集。热点表列出重复至少三次且每次都超过 20 ms 的位置。样本编号从 0 开始，键位从 1 开始。
- `soak-compare.py` 在同一引擎上比较每次获取共享学习权与保留专用会话。`diagnose.py` 仅在测试副本中改编译后的方案，分别去掉补充过滤器、语法或主用户词典。历史表中的 `no_sentence` 未关闭主翻译器造句，复测已移除。两者每轮都把 224 个样本分 8 块，交替正反顺序，临时档案不学习。对照会改变启动时间、候选集合或学习行为，不适合作为用户配置。
- `results` 仅存匿名汇总。不能把引擎调用时间当作从物理按键到屏幕刷新的耗时，也不能用临时目录自动化结果推断用户整天使用的稳定性。

## 已安装输入法与实际应用

[专用工作流](../../.github/workflows/rc1.yml)仅接受上游仓库验收分支的推送，在新建的 GitHub 托管 Windows Server 2022 x64 虚拟机中运行。不要在本机模拟环境变量、手动运行 `guest*.ps1` 或向个人桌面发键。安装、卸载和桌面操作均限定于一次性来宾。工作流没有写仓库权限，不发布二进制文件。

1. [安装驱动](guest.ps1)检查本机无旧安装，验证 Beta.1 下载文件的 SHA-256，在正式版与测试版目录写入合成标记。从检出的代码构建，验证覆盖拦截、卸旧装新、同版重试和临时缺失模型。检查 COM、卸载记录、公开资源、标记和统计默认关闭。
2. [应用驱动](guest-apps.ps1)编译[按键探针](guest-ui.cpp)，新建空白记事本、写字板和仅打开本地输入框的独立 Chrome。每次发键前确认前台窗口、所属进程和焦点。验证小键盘 `644860` 得到“你好”，编码后取消接英文 `a`，打开 NumLock 输入 `60`，关灯后退格、补码并用小键盘 Enter 确认，最后应为“你好a60你好”。禁止使用真实文稿或聊天窗口。
3. 清理时检查注册信息和合成数据。遇到占用需区分即时删除与系统安排重启清理。即使卸载程序返回 0，也要单列待重启状态，不能据此断言系统重启后已经清理干净。

`upgrade` 虚拟机按 Beta.1 → 验收版的顺序运行上述步骤。`rollback` 虚拟机只走首次安装验收版、卸载、装回 Beta.1 再卸载的流程。两者分开，避免回退时恰好复用尚待重启清理的 Beta.1 卸载路径。所有已注册文件都必须避开待删除路径。

在 `qa/rc2-acceptance` 上，额外使用[实验引擎](../rc2/engine/README.md)和独立的 `focus` 测试。记事本和写字板各自保留一个空白文档。六次轮换中依次打英文、确认“你好”、输入 `64`，确认该进程拥有的候选窗可见且正文未变，再用 [SetForegroundWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow) 请求切到另一窗口。每次切走检查旧候选窗已隐藏，回来后再打英文并核对完整正文。最后两次返回分别复核两个文档。前台切换被拒绝或未获得指定编辑框焦点时停止发键，报告 `BLOCKED`。

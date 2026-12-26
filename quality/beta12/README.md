# Beta.12 独立对照与复测

[测试约定](protocol.md) · [样本与校验值](samples.md) · [验证报告](../../docs/BETA12.md)

A 为 `v2.2.0-beta.11`，B 为 `v2.2.0-beta.12`。使用两个独立检出，按[构建说明](../../README.md#实测与开发)准备公共依赖。分别执行 `.\build.cmd NineKeyTip-ui.dll`，从各自 `run` 目录运行 `Start-Process .\NineKeyTsf.exe -ArgumentList '--deploy' -Wait -WindowStyle Hidden`。确认部署日志显示 `exit=0` 再测试。全程不需要注册或安装。不要使用个人档案、安装目录或真实按键记录。

## 编译和回放

在 B 根目录使用 x64 MSVC 开发者 PowerShell、Python 3.12。将 A 的路径改为对应的独立检出。以下使用 B 的测试源文件分别编译两个引擎，运行时加载各自部署的 Lua、方案和数据。选择有足够空间的全新本地工作目录，计时时避免并行负载。

~~~powershell
$a = (Resolve-Path ..\NineKey-beta11).Path
$b = (Resolve-Path .).Path
$q = "$b\quality"
$work = New-Item -ItemType Directory -Path "$b\build\qa-$([guid]::NewGuid())"
function Invoke-NineKeyCheck([string]$script, [string[]]$parameters) {
    & python -X utf8 "$q\$script" @parameters
    if ($LASTEXITCODE) { throw "Failed $script" }
}
Push-Location $work.FullName
try {
    foreach ($v in 'a','b') {
        $root = if ($v -eq 'a') { $a } else { $b }
        New-Item -ItemType Directory -Path "qa\$v" | Out-Null
        Push-Location "qa\$v"
        try {
            foreach ($tool in 'paired','practice','beta7\context','beta9\correction','alias-test') {
                & cl.exe /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
                    "/I$root\src" "/I$root\deps\rime\dist\include" "$q\$tool.cpp" `
                    "$root\src\rime_engine.cpp" /link user32.lib psapi.lib
                if ($LASTEXITCODE) { throw "Failed $tool" }
            }
        } finally { Pop-Location }
    }
    $runs = @("$a\run","$b\run")
    Invoke-NineKeyCheck 'beta10\compare.py' (@('quality','qa') + $runs + @('blind','--beta12'))
    Invoke-NineKeyCheck 'beta10\compare.py' (@('quality','qa') + $runs + @('prior11','--beta11','--separate-workers'))
    Invoke-NineKeyCheck 'check-alias.py' @('qa\b\alias-test.exe',"$b\run",'learn12','--learning')
    Invoke-NineKeyCheck 'beta9\correction.py' @('qa\b\correction.exe',"$b\run",'correction')
    foreach ($mode in 'quality','learned') {
        Invoke-NineKeyCheck 'beta8\compare.py' (@($mode,'qa\a\context.exe','qa\b\context.exe') + `
            $runs + @("ctx-$mode",'--beta9'))
    }
    foreach ($i in 1,2) {
        Invoke-NineKeyCheck 'beta10\compare.py' (@('timing','qa') + $runs + @("time$i",'--beta12'))
        Invoke-NineKeyCheck 'confirm-cost.py' (@('qa\a\paired.exe','qa\b\paired.exe') + $runs + @("confirm-time$i"))
    }
    & cl.exe /nologo /W4 /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX `
        "/I$b\src" "$q\beta12\stats-test.cpp" "$b\src\input_stats.cpp"
    if ($LASTEXITCODE) { throw 'Statistics test build failed' }
    & .\stats-test.exe scratch
    if ($LASTEXITCODE) { throw 'Statistics test failed' }
    & "$q\beta12\test-manager.ps1" -WorkDirectory manager
} finally { Pop-Location }
& "$q\run-regressions.ps1"
~~~

## 结果文件

- [新集](quality.tsv)和[上轮回归](prior.tsv)分别取 `blind` 和 `prior11` 下的 `quality.tsv`。新集为日常及技术各 80 条，长句 64 条，另测 160 条简拼、160 条混拼及 Beta.9 拼接 120 条，共 664 行。`ranks.tsv` 的最后两列用于逐条核对，0 表示前 64 项未找到。[读音](readings.tsv)和首屏实际移动、确认、失败即停的按键口径沿用 [Beta.11](../beta11/README.md#核对方法)。
- [历史回放](regression.tsv)沿用 [Beta.10](../beta10/README.md#历史回归) 的 426 + 1,944 + 492 + 624 条记录，每版从空白档案重新跑。`sentence` 已含于 `full`。`short` 为简拼与混拼之和。训练与测量分列，同一表达可能重复。[上下文](context.tsv)与[学习](learned.tsv)的旧脚本列名 beta8、beta9 按实际构建标为 beta11、beta12。[纠错](correction.tsv)包含禁学、重启及反向选择。
- [首次计时](timing1.tsv)和[重复计时](timing2.tsv)分别来自两个 `timing.tsv`。每次分组交替先跑 A、B，再交换顺序。短语 40 条一组，新长句 8 条，旧长句 6 条。`total` 是刷新候选与读音的整段累计耗时，另用 `stages` 拆分首键和后续键。内存为进程工作集峰值和采样的私有字节最大值。
- [确认首测](confirm1.tsv)和[确认复测](confirm2.tsv)取两个 `confirm.tsv`。[确认脚本](../confirm-cost.py)使用上轮短语每四条取一条，长句每两条取一条，均从第一条开始。每组最多八条，独立档案，交替次序跑两遍。只有默认高亮完全命中的样本才调用 `Confirm`，每版确认顺序必须一致。`offer` 到模拟写入回调，`total` 还包括返回、核验、允许时学习和结束会话。两者都不含前面的编码。计时单位微秒，中位数取下中位，P95 向上取整，保留最大值。
- [原生统计测试](stats-test.cpp)只在指定的新目录中创建测试文件。含格式、链接、重置、独占锁、禁用和重复计数检查，需要支持硬链接的本地卷。500 次模拟每次含 12 个计时动作及一次确认，计入首次打开、计数和写入，不含解码、焦点切换和关闭句柄。[管理脚本测试](test-manager.ps1)使用专门的副本和临时目录，原版管理脚本会操作当前账户，勿用它做回归。
- 另建一份隔离的宿主构建，给宿主编译命令加 `/DNINEKEY_STATS_REPLAY`，与默认构建各跑一次 `--replay`。测试版宿主只在工作目录寻找已由测试副本创建的 `efficiency-v1.bin`。不要给生产 DLL 启用测试宏，勿向真实应用注入按键。日志和运行目录仅供本地检查。

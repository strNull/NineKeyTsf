# NineKeyTsf · 九键拼音

**右手用数字小键盘打中文，主键盘照常写英文和代码。**

NineKeyTsf 是一款 Windows x64 输入法。它把熟悉的九宫格拼音放到标准键盘右侧，使用 Windows TSF 和 librime，在本机完成中文解码、候选排序和词频学习。无需联网、登录或额外的宏键。

[下载稳定版](https://github.com/strNull/NineKeyTsf/releases/tag/v2.1.1) · [试用 Beta](https://github.com/strNull/NineKeyTsf/releases/tag/v2.2.0-beta.1) · [查看键位图](docs/images/numpad.svg) · [反馈问题](https://github.com/strNull/NineKeyTsf/issues)

> **[RC.2 性能与稳定性实验](docs/RC2.md)**　已冻结 Beta 功能。首屏选中就学习时，实验引擎的首键中位耗时从约 48 降至 46 毫秒，连续 `44` 的 P95 从约 80 降至 34 毫秒。仍有偶发长停顿。普通构建仍使用官方引擎，暂无 RC 安装包。
>
> 复测 [Beta.12](docs/BETA12.md) 的 224 条全拼，两个构建均有 137 条直接命中，184 条可在首屏找到。[更新日志](CHANGELOG.md)中 Beta.2 至 Beta.12 的改进仅提供源码。下方预览包和截图均对应 Beta.1。

**试打「你好」**　选中九键拼音，关掉 NumLock。右手依次按小键盘 `6 4 4 8 6`，看到「你好」高亮时按 `0`。下一句可以继续打拼音，也可以把手移回主键盘输入英文。

![全拼输入今天晚上回家吃饭吗，中文首选已高亮](docs/images/beta-dinner.png)

*图中为「今天晚上回家吃饭吗」的实际候选。本文截图均来自 Beta.1 的 Windows 测试宿主、实际候选窗口和编辑控件，使用合成示例。词频和历史选择会影响顺序。*

## 下载与安装

适用于 **Windows 10 / 11 x64**。安装需要管理员权限。当前安装包未签名，建议对照各发布页的 `SHA256SUMS.txt` 校验下载文件。

| 你的情况 | 下载安装 |
| --- | --- |
| 首次安装稳定版，或从 v2.0.5 及更早版本升级 | 先装 [v2.1.0 完整包](https://github.com/strNull/NineKeyTsf/releases/download/v2.1.0/NineKeyTsf-2.1.0-Setup-x64.exe)，再装 [v2.1.1 增量包](https://github.com/strNull/NineKeyTsf/releases/download/v2.1.1/NineKeyTsf-2.1.1-Upgrade-from-2.1.0-x64.exe) |
| 已装 v2.1.0 | 只需 [v2.1.1 增量包](https://github.com/strNull/NineKeyTsf/releases/download/v2.1.1/NineKeyTsf-2.1.1-Upgrade-from-2.1.0-x64.exe)。已装 v2.1.1 可继续使用 |
| 想试用开发版 | [v2.2.0-beta.1 独立完整包](https://github.com/strNull/NineKeyTsf/releases/download/v2.2.0-beta.1/NineKeyTsf-2.2.0-beta.1-Setup-x64.exe)（约 409 MiB），无需先装稳定版 |

安装前先备份个人词库。安装后彻底退出并重新打开目标程序，按 `Win + Space` 选择 **九键拼音** 或 **九键拼音 Beta**。关闭 NumLock 进入中文模式，打开则恢复小键盘原生数字和运算符。切换时会取消未上屏组合。

### 下载版与开发分支有什么区别

- **稳定版 v2.1.1** 已有单手选词、拼音与中文候选联动、全拼、单字母简拼、混拼、离线语法模型和个人词频学习。
- **测试版 v2.2.0-beta.1** 新增 `zh / ch / sh` 双字母声母简写、可选固定短语和拼音区空格确认。应用拒绝写入时尝试恢复候选，分段输入时提示重按英文键。原生输入法不再写按键和拼音轨迹日志。独立注册、安装目录和词库，默认不迁移正式版的数据。
- **[研发检查点 v2.2.0-beta.12](https://github.com/strNull/NineKeyTsf/tree/v2.2.0-beta.12)** 包含专业词、跨拼法学习、长表达缩写、[连续输入消歧](docs/BETA9.md)、[长句查词优化](docs/BETA10.md)和[同码读音竞争](docs/BETA11.md)。修正锁定部分读音后的纠错学习，减少确认时的重复解码，增加可选本地效率统计。
- **[RC.1 验收源码](docs/RC1.md)** 沿用 Beta.12 键位、解码器、词库和语法模型。修复经典输入框限长时可能只写入半个词的问题，并隔离不同版本的卸载程序。
- **[RC.2 实验源码](quality/rc2/README.md)** 在独立构建中减少连续重码的重复查词、优化未写入词库时的下次起笔，修复宿主带着未完成的输入退出时可能卡住的问题。与 RC.1 对照，904 条查询逐键比较首选、菜单和读音未见差异。Windows 10 / 11 客户端及重启后清理仍待核实。

> 各版测试范围不同。请分别参阅 [RC.1 验收记录](docs/RC1.md)、[Beta.1 测试记录](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.1/docs/BETA.md) 和 [稳定版验收记录](docs/VALIDATION.md)。

## 一只手选词，两只手也能配合

![标准实体小键盘 17 键布局，NumLock 灭灯，0 确认，加号下移，点号上移](docs/images/numpad.svg)

**先看中文，按需再选拼音。** 默认高亮第一个中文候选，同一串编码对应的不同拼音一起参与排序。每页最多 8 项，两行四列。首选正确时，直接按 `0` 即可。

| 想选的位置 | 右手小键盘 | 左手配合 |
| --- | --- | --- |
| 第 1 项 | `0` | 空格或主键盘 `1` |
| 第 2–4 项 | 从首项按 `*` 向右，再按 `0` | 主键盘 `2`–`4` |
| 第 5–8 项 | 从首项按 `+` 到第 5 项，再按 0–3 次 `*`，最后按 `0` | 主键盘 `5`–`8` |

![小键盘 6 4 后通过加号和乘号选中第六项泥](docs/images/beta-row.png)

例如按 `6 4` 后，图中的「泥」排第 6。右手按 `+`、`*`、`0` 就能选中它。把常用的下移放在双高的 `+` 上，换到第二行时手指不必去够底部的小数点。

### 同一串按键，换一个读音

按实体小键盘 `3 2 3 4`。默认列表同时有「足以」「五一」「无疑」。从首页第一行按 `.` 进入拼音区，再按 `PgDn` 切到 `wu yi`，下方候选会随之刷新。按 `+` 回到中文区，即可选择「五一」或「无疑」。

| 默认综合排序 | 切换到 `wu yi` 后 |
| --- | --- |
| ![首选足以，五一和无疑也在首屏](docs/images/beta-all.png) | ![wu yi 高亮，首选变为五一，第二项无疑](docs/images/beta-reading.png) |

也可以点击拼音定位。仅进入拼音区再按 `+` 返回，会保留综合排序。切换过读音再返回，会保留筛选。纯右手操作时，`/` 和 `*` 逐字移动，越过边界可切换读音。

### 键位速查

下表均指 **NumLock 灭灯** 时的实体键。`8 9 4 5 6 1 2 3` 分别对应 `ABC DEF GHI JKL MNO PQRS TUV WXYZ`，数字位置与手机屏幕不同。

| 小键盘 | 有组合时 | 空闲时 |
| --- | --- | --- |
| 八个字母组键 | 追加编码，或在拼音光标处插入 | 开始拼音组合 |
| `7` | 打开符号候选，再按返回 | 打开符号候选 |
| `/`、`*` | 左移、右移选词或移动拼音光标 | 左、右方向键 |
| `+` | 下移，到底后翻页，或从拼音区返回 | 下方向键 |
| `.` | 上移，到顶后向前翻页，首页第一行进入拼音区 | 输入中文句号 `。` |
| `-` | 退格删码，支持长按 | 文档退格，支持长按 |
| `0` | 确认高亮的中文、读音或符号 | 输入空格 |
| `Enter` | 确认当前选择，按住不会连续确认 | 交给应用，可换行或发送 |

| 主键盘 | 用法 |
| --- | --- |
| `1`–`8` | 有中文候选时按本页编号直选，空位不选。空闲时照常输入数字 |
| 空格、`Enter` | 中文区确认高亮项。拼音区两版都可用 `Enter` 确认读音，Beta 还可用空格。空闲时交给应用 |
| `Esc`、`Backspace`、`Delete` | 取消组合、删除编码。拼音区可分别删除光标左侧或右侧的编码 |
| 方向键、`PgUp`、`PgDn` | 移动候选、翻页。在拼音区可整项切换读音 |
| `Home`、`End` | 进入拼音区并定位当前拼音的开头或末尾 |
| 字母、`9`、`0`、普通标点 | 中文区有可完整提交的高亮项时先提交中文，再交给应用。空闲时按原习惯输入 |
| `Ctrl+C`、`Ctrl+V` 等快捷键 | 交给应用。切换焦点前请先确认需要保留的文字 |

在聊天窗口里，建议用 `0` 确认中文。**组合结束后另按一次 Enter，应用可能立即发送消息。**

## 给小键盘换一套键帽

先用手边的键盘打几天。**如果你喜欢这套布局，可以照着下图定制 17 颗键帽。** 保留原来的数字，把拼音字母刻在下方。用松绿色标出四个导航键，把橙色留给确认上屏的 `0` 和 `Enter`。

<p align="center">
  <img src="docs/images/ninekey-graphite.png" width="680" alt="NineKeyTsf 石墨灰键帽正俯视效果图，数字下方标有拼音字母，松绿色导航键，橙色 0 和 Enter 确认键">
</p>

*图为 AI 生成的键帽设计效果图，供定制参考。* 下单前核对轴体接口、键帽高度，以及横向双宽 `0`、纵向双高 `+` 和 `Enter` 的尺寸和卫星轴位置。建议保留 `5` 键的定位凸条，方便右手盲打。

## 写代码时插入中文

在主键盘输入变量名、引号和括号，需要写中文注释或字符串时改用小键盘。下面的注释使用混拼，第一项用简拼，第二项使用 Beta 固定短语。

![实际 Windows EDIT 控件中的测试用例注释和包含数据库、系统托盘的英文代码](docs/images/beta-code.png)

| 输入方式 | 拼法与实体按键 | 当次候选 |
| --- | --- | --- |
| 简拼 | `sjk`<br>`1 5 5` | ![简拼数据库](docs/images/beta-short.png) |
| 混拼 | `ce sh y l`<br>`8 9 1 4 3 5` | ![混拼测试用例](docs/images/beta-mixed.png) |
| 固定短语<br>（Beta） | `xttp`<br>`3 2 2 1` | ![添加固定短语后系统托盘排在第一位](docs/images/beta-phrase.png) |

若高亮词只覆盖了前半段，请先选完中文再打英文。Beta 在这种情况下会提示“请选完中文后重按原键”，首次按下的英文键不会自动补发。

## 离线词库与个人短语

输入和排序均在本地完成。安装包包含万象简体六张词表、约 384 MB 的 `wanxiang-lts-zh-hans.gram` 语法模型和 OpenCC 简体转换数据。支持学习的输入环境中，明确选词并成功写入后，个人词频可影响后续排序。

**直接确认或分段选词**　在实体小键盘上连打 `3 8 6 3 4 8 3 4 9 6 6 9 4`。在 Beta.11 的空白测试档案里，“晚霞真美”排第一，按 `0` 就能确认。如果想打的长句没有出现在首屏，可以先选前面几个字，再继续选剩下的部分。个人词频、上文和版本都可能改变顺序。

**分段确认后的上下文**　“气质”和“日志”打的是同一串数字。在允许学习的输入框内，原位置继续输入时，可参考上次成功确认的末尾至多四个汉字。超过 4 秒才开始下一段就放弃上文，打出第一位后再停顿不会因此换词。只调整首屏已有的普通全拼词，涉及单字时还需词库支持。手选拼音、固定短语、已识别的个人首选依然优先。转去写英文、打标点或切换焦点都会中断这次联系。不会为消歧读取文档前文，也不建立额外的上下文词库或弹出联想窗口。

**个人纠错**　“电力负载”和“电机负载”全拼数字相同。空白测试档案里，“电力负载”从第二位升到第一位。主动改选“电机负载”后，重启测试进程仍能直接确认“电机负载”。实际顺序会随个人选择变化，请先看候选再按 `0`。

“线程隔离”在空白测试档案里用全拼能在首屏找到。选对一次并重启后，打 `xcgl`，即实体小键盘 `3 8 4 5`，也能直接按 `0` 上屏。

对于 Rime 完整学入的 7–12 字表达，可以试试每个音节只打首字母，或打前两个音节的全拼再接首字母。例如“手机充好电再拿过来”可以试 `sjchdzngl` 或 `shou ji c h d z n g l`。

本开发分支从 Beta.3 起将主动简码偏好和普通学习记录保存在同一份 `luna_pinyin.userdb`。Beta.4 的纠正记录也在这份库里。从 Beta.2 迁入的旧 `nine_key_alias.userdb` 也可能参与排序。词库、日志和备份请留在本机。

- 稳定版个人目录为 `%LOCALAPPDATA%\NineKeyTsf\profile`。
- Beta 个人目录为 `%LOCALAPPDATA%\NineKeyTsfBeta\profile`。

备份前退出使用该输入法的应用，再复制整个 `profile` 目录。卸载时先切换到其他输入法，关闭相关应用，从 Windows 设置中选择对应版本卸载。个人目录单独保留。

不同 Beta 版本之间请先卸旧再装新。**卸载后建议重启 Windows，再安装或回退。** 即使已经关掉编辑器，Windows 仍可能占用输入法文件。重启前重装同版可能导致文件随后被系统删除。RC.1 在检测到同版卸载程序残留时会拦截重装。

<details>
<summary><strong>Beta 专用 · 把常用的「系统托盘」绑定到 xttp</strong></summary>

在空目录中打开 PowerShell，运行下列示例。输入文件采用 UTF-8，每行写一条汉字短语、一个制表符和 4–64 个拼音字母。脚本会拒绝表内九键重码和覆盖现有输出文件。

```powershell
$dir = Join-Path $env:LOCALAPPDATA 'NineKeyTsfBeta\profile'
New-Item -ItemType Directory -Path $dir -Force | Out-Null
"系统托盘`txttp" | Set-Content .\terms.private.tsv -Encoding UTF8
& "$env:ProgramFiles\NineKeyTsfBeta\v2.2.0-beta.1\New-NineKeyPhrases.ps1" `
  -Source .\terms.private.tsv -Destination "$dir\nine_key_phrases.txt"
```

重新打开使用输入法的应用。按小键盘 `3 2 2 1`，确认「系统托盘」高亮后按 `0`。自定义词会影响相同编码的排序，建议只为常用术语配置。更新时先备份并移走旧的 `nine_key_phrases.txt`，再从完整清单生成。

</details>

## 可选的本地效率统计

适用于 Beta.12 和 RC 开发构建。默认关闭。想了解自己有多少次能直接确认，可以在对应版本的源码根目录打开 PowerShell，按需选择一行执行。

```powershell
.\installer\InputStats.ps1 -Action Status    # 查看状态和汇总
.\installer\InputStats.ps1 -Action Enable    # 开启，重新打开目标应用后生效
.\installer\InputStats.ps1 -Action Reset     # 清零并继续统计
.\installer\InputStats.ps1 -Action Disable   # 关闭并清除汇总
```

统计只在允许学习的输入框中工作。直接确认指没有翻页、导航、改码、选拼音、分段或借助标点，直接确认首项。首屏确认允许移动高亮或用主键盘数字直选。选错后再删除也会算一次确认，因此两项比例都不能替代对已知目标的命中率测试。

仅在本机保存一份 128 字节的汇总文件 `%LOCALAPPDATA%\NineKeyTsfBeta\efficiency-v1.bin`，与个人词库分开。统计不保存文字、拼音、原始键值、应用名、逐次时间或输入顺序。文件忙时可能漏计。关闭统计不会清空个人词库。卸载前如需移除统计，请先执行 `Disable`。详见[计数范围与限制](docs/BETA12.md#统计口径与隐私)。

## 实测与开发

Beta.1 在 [126 条独立合成语料](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.1/quality/README.md) 中，首选确认 **62/126**，第一行命中 **69/126**，首屏命中 **75/126**。其中编程术语全拼首选 16/18，另一组技术简拼首选 0/18。两组目标词不同。测试使用全新词库和模拟写入回调，实际使用中的免导航比例仍需单独测量。

<details>
<summary><strong>从源码构建和复测</strong></summary>

[稳定主线](https://github.com/strNull/NineKeyTsf/tree/main) 和 [开发分支](https://github.com/strNull/NineKeyTsf/tree/opt/offline-first) 分开维护。准备 x64 MSVC、Windows SDK、PowerShell、`curl.exe` 和 7-Zip。在 VS x64 开发者环境的 PowerShell 中进入仓库根目录。准备依赖需要联网。

```powershell
.\prepare.ps1
.\installer\prepare-tools.ps1
cmd.exe /d /c build-installer.cmd
Start-Process .\run\NineKeyTsf.exe -ArgumentList '--prepared' -Wait -PassThru
Start-Process .\run\NineKeyTsf.exe -ArgumentList '--replay' -Wait -PassThru
```

构建产物位于 `run\`。回放需要可见的交互桌面。测试宿主会记录按键，请使用非私人文本。Beta 仅构建独立完整包，当前分支的引擎回归和语料验证命令见 [测试说明](quality/README.md)。

</details>

目前仅提供 x64 组件。自绘编辑器、受限控件、远程会话等环境可能与标准编辑控件表现不同。如遇到吞键、误上屏、候选不同步或焦点问题，请在 [GitHub Issues](https://github.com/strNull/NineKeyTsf/issues/new) 附上版本、Windows 与应用版本、NumLock 状态、**实体按键顺序**和预期结果。请用虚构文本复现，避免上传个人词库、真实聊天内容和原始日志。

原创代码与文档采用 [MIT 许可证](LICENSE)。第三方组件和数据各自保留原许可证，详见 [第三方声明](THIRD_PARTY_NOTICES.md) 和 [许可文件](LICENSES/)。

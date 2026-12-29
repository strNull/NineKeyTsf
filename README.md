# NineKeyTsf · 九键拼音

**右手在数字小键盘上打中文，主键盘照常写英文和代码。** 输入拼音后，首选正确就按 `0` 上屏。想选第二行，用右侧的大 `+` 键下移，也可以用左手按主键盘数字直选。

适用于 **Windows 10 / 11 x64** 和带独立数字小键盘的标准键盘。无需额外宏键、账号或网络连接。中文解码、候选排序和词频学习都在本机完成。

[选择版本](#版本与下载) · [键位速查](#键位速查) · [定制键帽](#给小键盘换一套键帽) · [中英文混输](#中英文混输) · [研发进展与实测](#研发进展与实测) · [反馈问题](https://github.com/strNull/NineKeyTsf/issues)

![小键盘全拼输入「今天晚上回家吃饭吗」，完整句子排在第一位](docs/images/beta-dinner.png)

*本文截图来自 v2.2.0-beta.1 的 Windows 测试宿主，展示真实候选窗口和编辑控件。示例使用独立测试词库，个人词频会影响候选顺序。*

## 版本与下载

| 版本 | 适合谁 | 获取方式 |
| --- | --- | --- |
| **正式版** [v2.1.1](https://github.com/strNull/NineKeyTsf/releases/tag/v2.1.1) | 日常使用。支持全拼、首字母简拼、混拼、读音筛选和本地学习 | 首次安装需两步，见下方说明 |
| **预发布版** [v2.2.0-beta.1](https://github.com/strNull/NineKeyTsf/releases/tag/v2.2.0-beta.1) | 想试用 `zh / ch / sh` 声母简写、自定义固定短语和拼音区空格确认 | [下载独立完整包](https://github.com/strNull/NineKeyTsf/releases/download/v2.2.0-beta.1/NineKeyTsf-2.2.0-beta.1-Setup-x64.exe)（约 409 MiB） |
| **最新研发进度** RC.1 验收中 | 已在 [Beta.12](https://github.com/strNull/NineKeyTsf/tree/v2.2.0-beta.12) 冻结功能，正在检查实际应用输入、升级回退和连续使用稳定性 | [开发分支](https://github.com/strNull/NineKeyTsf/tree/opt/offline-first) · [验收记录](https://github.com/strNull/NineKeyTsf/blob/opt/offline-first/docs/RC1.md)，仅提供源码 |

**正式版怎么装**

- **首次安装或从 v2.0.5 及更早版本升级**，先装 [v2.1.0 完整包](https://github.com/strNull/NineKeyTsf/releases/download/v2.1.0/NineKeyTsf-2.1.0-Setup-x64.exe)，再装 [v2.1.1 增量包](https://github.com/strNull/NineKeyTsf/releases/download/v2.1.1/NineKeyTsf-2.1.1-Upgrade-from-2.1.0-x64.exe)（约 2.19 MiB）。下文键位以完成升级后为准。
- **已经安装 v2.1.0**，只需安装 [v2.1.1 增量包](https://github.com/strNull/NineKeyTsf/releases/download/v2.1.1/NineKeyTsf-2.1.1-Upgrade-from-2.1.0-x64.exe)。已装 v2.1.1 可继续使用。

Beta.1 独立注册，使用单独的安装目录和个人词库。无需先装正式版，默认不迁移正式版词库。Beta.2 至 Beta.12 的改进只在研发源码中，下载 Beta.1 不会获得这些功能。**卸载 Beta 后建议先重启 Windows 再安装或回退**，避免重用系统仍在等待清理的文件。

安装需要管理员权限。现有安装包未签名，安装前请备份[个人词库](#离线词库与隐私)，并对照 [v2.1.0](https://github.com/strNull/NineKeyTsf/releases/tag/v2.1.0)、[v2.1.1](https://github.com/strNull/NineKeyTsf/releases/tag/v2.1.1) 或 [Beta.1](https://github.com/strNull/NineKeyTsf/releases/tag/v2.2.0-beta.1) 发布页的 `SHA256SUMS.txt` 核对下载文件。

## 第一次输入

1. 安装后退出并重新打开目标程序。按 `Win + Space` 选择 **九键拼音** 或 **九键拼音 Beta**。
2. **关掉 NumLock**，按实体小键盘 `6 4 4 8 6`，对应 `ni hao`。看到「你好」高亮，按 `0` 上屏。
3. 需要用小键盘输入数字和运算符时，打开 NumLock。切换会取消尚未上屏的组合，先确认要保留的文字。

> 在聊天窗口里，建议用 `0` 确认中文。组合结束后再按一次 `Enter`，应用可能直接发送消息。

### 先选中文，需要时再换读音

默认高亮第一个中文候选。同一串编码可以对应多个读音，候选综合排序，每页最多两行、每行四项。

| 想选的位置 | 右手从首项出发 | 左手配合 |
| --- | --- | --- |
| 第 1 项 | 按 `0` | 空格或主键盘 `1` |
| 第 2–4 项 | 按 1–3 次 `*` 向右，再按 `0` | 主键盘 `2`–`4` |
| 第 5–8 项 | 按 `+` 到第 5 项，再按 0–3 次 `*`，最后按 `0` | 主键盘 `5`–`8` |

![输入 6 4 后用加号和乘号移到第六项「泥」](docs/images/beta-row.png)

例如输入 `6 4` 后，图里的「泥」排第 6。右手依次按 `+`、`*`、`0` 就能选中。把下移放在双高的 `+` 上，换到第二行时手指不用去够底部的小数点。

再试试 `3 2 3 4`。图中「足以」「五一」「无疑」都在首屏。只想看 `wu yi` 时，从第一页第一行按 `.` 进入拼音区，再按 `PgDn` 选到 `wu yi`，下方中文候选会立即刷新。

| 默认综合排序 | 选到 `wu yi` 后 |
| --- | --- |
| ![默认高亮足以，五一和无疑也在首屏](docs/images/beta-all.png) | ![高亮 wu yi，中文首选变为五一，第二项是无疑](docs/images/beta-reading.png) |

按 `+` 回到中文区。没切换过读音就保留综合排序，切换过则保留筛选。也可以点击读音，或单手用 `/`、`*` 移动拼音光标，越过边界切换读音。

## 键位速查

![实体小键盘的十七个键，NumLock 灭灯，0 确认，加号下移，点号上移，减号退格](docs/images/numpad.svg)

以下均为 **NumLock 灭灯** 时的实体键。九宫格按位置排列，顶行的 `8` 对应 ABC，底行的 `1` 对应 PQRS。下文按键示例都按键帽数字书写。

| 小键盘 | 输入过程中 | 空闲时 |
| --- | --- | --- |
| `8 9 4 5 6 1 2 3` | 追加编码，或在拼音光标处插入 | 开始拼音组合 |
| `7` | 打开符号候选，再按返回 | 打开符号候选 |
| `/`、`*` | 左右选词，或移动拼音光标 | 左、右方向键 |
| `+` | 下移、向后翻页，或从拼音区返回 | 下方向键 |
| `.` | 上移、向前翻页，首页第一行进入拼音区 | 输入中文句号 `。` |
| `-` | 退格删码，支持长按 | 文档退格，支持长按 |
| `0` | 确认高亮的中文、读音或符号 | 输入空格 |
| `Enter` | 确认选择，按住不连续确认 | 交给应用，可换行或发送 |

<details>
<summary><strong>主键盘配合、拼音编辑和快捷键</strong></summary>

| 主键盘 | 用法 |
| --- | --- |
| `1`–`8` | 中文候选按本页编号直选，空位不选。空闲时照常输入数字 |
| 空格、`Enter` | 中文区确认高亮项。拼音区两版都能用 `Enter` 确认读音，Beta.1 起也能用空格。符号区用 `Enter` 或小键盘 `0` 确认 |
| `Esc` | 取消当前组合 |
| `Backspace`、`Delete` | 中文区删除末尾编码。拼音区分别删除光标左侧、右侧的编码 |
| 方向键、`PgUp`、`PgDn` | 移动候选、翻页。拼音区用翻页键整项切换读音 |
| `Home`、`End` | 进入拼音区并定位当前拼音的开头或末尾 |
| 字母、`9`、`0`、普通标点 | 中文区有可完整提交的高亮项时，先提交中文，再把按键交给应用 |
| `Ctrl+C`、`Ctrl+V` 等 | 快捷键交给应用。执行快捷键或切换焦点可能清空未上屏组合，请先确认要保留的文字 |

</details>

## 给小键盘换一套键帽

先用手边的键盘打几天。**如果你喜欢这套布局，可以照着下图定制 17 颗键帽。** 保留原来的数字，把拼音字母刻在下方。用松绿色标出四个导航键，把橙色留给确认上屏的 `0` 和 `Enter`。

<p align="center">
  <img src="docs/images/ninekey-graphite.png" width="680" alt="NineKeyTsf 石墨灰键帽正俯视效果图，数字下方标有拼音字母，松绿色导航键，橙色 0 和 Enter 确认键">
</p>

*图为 AI 生成的键帽设计效果图，供定制参考。* 下单前核对轴体接口、键帽高度，以及横向双宽 `0`、纵向双高 `+` 和 `Enter` 的尺寸和卫星轴位置。建议保留 `5` 键的定位凸条，方便右手盲打。

## 中英文混输

用主键盘输入变量名、引号和括号，用小键盘写中文注释或字符串。比如下面这段代码里的三个词，分别用了混拼、简拼和手工固定短语。

![Windows 编辑控件中用中文写测试用例注释，并在英文代码里输入数据库和系统托盘](docs/images/beta-code.png)

| 示例 | 拼法与实体按键 | Beta.1 实际候选 |
| --- | --- | --- |
| 测试用例<br>混拼，含 Beta.1 的 `sh` 简写 | `ce sh y l`<br>`8 9 1 4 3 5` | ![测试用例排在首位](docs/images/beta-mixed.png) |
| 数据库<br>首字母简拼 | `sjk`<br>`1 5 5` | ![数据库排在首位](docs/images/beta-short.png) |
| 系统托盘<br>Beta.1 手工固定短语 | `xttp`<br>`3 2 2 1` | ![手工配置后系统托盘排在首位](docs/images/beta-phrase.png) |

如果高亮词只覆盖前半段，先选完剩余中文，再继续写英文。Beta.1 起会提示「请选完中文后重按原键」，首次按下的英文键不会自动补发。应用拒绝写入时，Beta.1 会尝试恢复候选位置。

## 离线词库与隐私

Windows TSF 把按键交给输入法，librime 在本机解码和排序。正式版和 Beta.1 都包含万象简体六张词表、约 384 MB 的离线语法模型和 OpenCC 简体转换数据。输入时无需联网。在允许学习的编辑环境中，主动选词并成功上屏后，个人词频可影响后续排序。接英文键触发的自动提交不参与学习。

| 版本 | 个人词库目录 |
| --- | --- |
| 正式版 | `%LOCALAPPDATA%\NineKeyTsf\profile` |
| Beta | `%LOCALAPPDATA%\NineKeyTsfBeta\profile` |

**备份与卸载**　退出所有使用输入法的应用，再复制整个 `profile` 目录。卸载前切换到其他输入法，关闭相关应用，从 Windows 设置中卸载对应版本。个人目录会单独保留。

**本地日志**　正式版 v2.1.1 可能在 `%LOCALAPPDATA%\NineKeyTsf\native` 写入含部分按键、候选操作和拼音预览的诊断日志。Beta.1 起原生输入法移除了这些轨迹，开发用测试宿主仍记录测试输入。请勿公开个人词库、备份或原始日志。

<details>
<summary><strong>Beta.1 示例 · 把常用的「系统托盘」绑定到 xttp</strong></summary>

先退出使用输入法的应用，在空目录中打开 PowerShell。输入文件采用 UTF-8，每行写一条汉字短语、一个制表符和连续的 4–64 个拼音字母。脚本会拒绝表内九键重码和覆盖现有输出文件。

```powershell
$dir = Join-Path $env:LOCALAPPDATA 'NineKeyTsfBeta\profile'
New-Item -ItemType Directory -Path $dir -Force | Out-Null
"系统托盘`txttp" | Set-Content .\terms.private.tsv -Encoding UTF8
& "$env:ProgramFiles\NineKeyTsfBeta\v2.2.0-beta.1\New-NineKeyPhrases.ps1" `
  -Source .\terms.private.tsv -Destination "$dir\nine_key_phrases.txt"
```

重新打开使用输入法的应用。按小键盘 `3 2 2 1`，确认「系统托盘」高亮后按 `0`。自定义词会影响相同编码的排序，建议只为常用术语配置。更新时先备份并移走旧的 `nine_key_phrases.txt`，再从完整清单生成。

</details>

## 研发进展与实测

**RC.1 正在验收，尚未发布安装包。** [Beta.12](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.12/docs/BETA12.md) 的跨拼法学习、连续输入消歧和可选本地效率统计已冻结。RC.1 修复了经典输入框长度不足时可能丢字的问题，并把卸载程序放进版本目录。两版在 664 条回归查询中的目标排名一致。224 条全拼里，137 条可以直接按 `0`，184 条能在首屏找到。样本没有预先学习，不能代表每位用户的日常免导航率。

在[两台独立 Windows Server 虚拟机](https://github.com/strNull/NineKeyTsf/actions/runs/51984537070)上验证了升级、卸载和回退。记事本、写字板与 Chrome 本地输入框通过了中文、英文、数字切换和退格确认测试。Windows 10 / 11 客户端、真实重启清理和全天使用仍待验证。详见[验收报告](https://github.com/strNull/NineKeyTsf/blob/opt/offline-first/docs/RC1.md)。

<details>
<summary><strong>历史实验 · Beta.2 与 Beta.3 的专业词和学习对照</strong></summary>

[Beta.2](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.2/docs/BETA2.md) 开始用全拼选词记录帮助简拼和混拼。**Beta.3** 在万象词库基础上加入清华 THUOCL IT 词表，构建离线专业词索引，并区分「全拼时用过」和「主动用这个简码选过」。两个版本都沿用上面的实体键位。

### 陌生词能否直接选到

下表用同一批未在个人词库中训练过的合成目标对照。首选要求高亮第一项能一次准确写入目标全文，首屏看前 8 项，召回看前 64 项。每格按 **Beta.2 → Beta.3** 排列。

| 首次输入 | 首选 | 首屏 | 前 64 项 |
| --- | ---: | ---: | ---: |
| 技术全拼，90 词 | 79 → 80 | 82 → 83 | 82 → 83 |
| 技术简拼，90 词 | 6 → 17 | 12 → 38 | 16 → 56 |
| 技术混拼，90 词 | 21 → 41 | 38 → 63 | 46 → 67 |
| 日常全拼，45 词 | 44 → 44 | 44 → 44 | 44 → 44 |
| 日常简拼，45 词 | 0 → 0 | 2 → 2 | 3 → 3 |
| 日常混拼，45 词 | 6 → 6 | 15 → 16 | 17 → 18 |
| 长句全拼，30 句 | 17 → 17 | 17 → 17 | 17 → 17 |

技术词的简拼和混拼合计 180 次，首选从 27 次增至 58 次，首屏从 50 次增至 101 次。[另一批 96 个独立目标](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/quality/beta3-extra.tsv)中，32 个技术词的两种缩写首选从 14/64 增至 17/64，增幅较小。两批日常简拼的首次首选都为零。

### 练过的词还要按几次方向键

90 个技术词和 45 个日常短语各测一次简拼、一次混拼，共 270 次。免导航表示输完编码直接确认就能完整上屏，目标未进首屏也计入分母。

| 测量前的操作 | Beta.2 免导航 | Beta.3 免导航 |
| --- | ---: | ---: |
| 空白个人词库 | 33/270（12.2%） | 64/270（23.7%） |
| 全拼选词一轮 | 215/270（79.6%） | 217/270（80.4%） |
| 全拼选词三轮 | 246/270（91.1%） | 217/270（80.4%） |
| 三轮后再主动选一次首屏内的简码，重启复测 | 246/270（91.1%） | 252/270（93.3%） |

**93.3% 只适用于上表最后一组重复输入。** Beta.3 在这轮复测中有 252 次直接确认，2 次需要向右移动一次，16 次目标未进首屏。只练全拼时，Beta.3 更倾向于保留同码全拼，部分缩写会退到第二位。实际日常免导航率仍需验证。

<details>
<summary><strong>同码纠正、响应速度与验证范围</strong></summary>

- **同码纠正**　在专门构造的 16 组冲突里，三轮全拼训练后，仍排第一的同码全拼词从 Beta.2 的 2 个增至 Beta.3 的 16 个。再主动选择缩写后，Beta.3 只剩 1 个全拼词排第一。逐一改选全拼并重启，16 个均恢复首选。
- **响应速度**　学习后的短词逐键刷新测试共 90 次，整条输入解码中位耗时从 60.5 降至 43.3 毫秒。首次长句仍偏慢，反序复测的 30 个长句中位耗时从 210.2 升至 292.1 毫秒。两项测试都不含 TSF 调度和窗口绘制。
- **适用范围**　使用 Windows x64、独立合成词库和引擎写入回调。Beta.1 另有可见 Windows 测试宿主回放。Beta.2 和 Beta.3 尚未完成系统安装、升级或第三方应用兼容性验收。

[按键回放](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/quality/beta3-practice.tsv) · [同码冲突](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/quality/beta3-conflicts.tsv) · [性能数据](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/quality/beta3-perf.tsv)

</details>

</details>

[正式版验收记录](docs/VALIDATION.md) · [Beta.1 测试记录](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.1/docs/BETA.md) · [Beta.2 学习实验](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.2/docs/BETA2.md) · [Beta.3 完整报告](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/docs/BETA3.md) · [长句解码研究](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/docs/BETA3-SENTENCES.md)

## 构建与反馈

<details>
<summary><strong>从源码构建和复测</strong></summary>

[main](https://github.com/strNull/NineKeyTsf/tree/main) 保留正式版代码。要复现当前验收，请使用 [Beta.12 标签](https://github.com/strNull/NineKeyTsf/tree/v2.2.0-beta.12) 与 [RC.1 受测提交](https://github.com/strNull/NineKeyTsf/tree/a2b0309a640bbd9835ab8fae6f7f61481bad3b49)，按[验收步骤](https://github.com/strNull/NineKeyTsf/blob/opt/offline-first/quality/rc1/README.md)分目录构建。历史实验请检出对应的 [Beta.2 标签](https://github.com/strNull/NineKeyTsf/tree/v2.2.0-beta.2) 或 [Beta.3 标签](https://github.com/strNull/NineKeyTsf/tree/v2.2.0-beta.3)。

准备 x64 MSVC、Windows SDK、PowerShell、`curl.exe` 和 7-Zip。在 VS x64 开发者环境的 PowerShell 中进入仓库根目录。准备依赖需要联网。

```powershell
.\prepare.ps1
.\installer\prepare-tools.ps1
cmd.exe /d /c build-installer.cmd
Start-Process .\run\NineKeyTsf.exe -ArgumentList '--prepared' -Wait -PassThru
Start-Process .\run\NineKeyTsf.exe -ArgumentList '--replay' -Wait -PassThru
```

产物位于 `run\`。`--replay` 需要可见的交互桌面，请使用虚构文本。构建和测试无需安装输入法。对比不同版本时，分别使用各自的引擎和运行资源，测试词库与个人目录分开。

[正式版评测方法](quality/README.md) · [Beta.3 语料、回归与复现命令](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/quality/README.md) · [开发版更新日志](https://github.com/strNull/NineKeyTsf/blob/opt/offline-first/CHANGELOG.md)

</details>

目前仅提供 x64 组件。自绘编辑器、受限控件和远程会话的表现可能不同。遇到吞键、误上屏、候选不同步或焦点问题，请在 [GitHub Issues](https://github.com/strNull/NineKeyTsf/issues/new) 提供输入法版本、Windows 和应用版本、NumLock 状态、**实体按键顺序**、预期与实际结果。请用虚构文本复现。

作者为 [大司农](https://github.com/strNull)（GitHub 账号 `strNull`）。原创代码与文档采用 [MIT 许可证](LICENSE)。第三方组件与词库各自保留原许可证，详见[正式版第三方声明](THIRD_PARTY_NOTICES.md)、[许可文件](LICENSES/)和 [Beta.3 词库与组件来源](https://github.com/strNull/NineKeyTsf/blob/v2.2.0-beta.3/THIRD_PARTY_NOTICES.md)。

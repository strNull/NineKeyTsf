# 九键拼音（NineKeyTsf）

面向 Windows 实体数字小键盘的离线中文输入法。单手可用小键盘完成拼音、
选词和标点；双手输入时，主键盘可继续输入英文、数字和应用快捷键。

顶部是拼音候选，下方是两行四列的中文候选。一个方向键状态机在两个区域之间切换：
可以直接选词，也可以先选读音、移动拼音光标，编辑中间的编码。
灭灯时首按任一九键拼音键，顶部显示该键的全部字母，例如小键盘 `8` 显示 `a b c`，
小键盘 `5` 显示 `j k l`。下方按词库排序列出这些字母开头的汉字，可以直接选字。
也可以按 `↑` 或点击字母进入选音，用 `PgUp` / `PgDn` 逐项切换，再确认字母筛选候选；
第一次确认只筛选字音，不写入正文。直接输入第二码则继续普通拼音输入。

![两行四列中文候选](docs/images/chinese-candidates.png)
![拼音候选和编辑光标](docs/images/pinyin-candidates.png)
![首按小键盘 8：a b c 与对应的高频汉字](docs/images/first-key-letters.png)

## 安装与开始输入

1. 在 Windows 10 或 11 x64 上运行 `NineKeyTsf-2.0.5-Setup-x64.exe`。
   机器级安装和注册需要管理员权限；是否显示确认框取决于 Windows 的 UAC 策略。
2. 完全重新打开目标程序。用 `Win+Space` 选择 **九键拼音**。
3. 关闭 NumLock，依次按小键盘 `6 4 4 8 6` 试输「你好」，按 Enter 或小键盘 `0` 确认。
   亮起 NumLock 后，小键盘恢复 Windows 原生按键。

升级可直接覆盖安装。输入法的注册身份和个人词库路径不变，旧版可能显示为
`Nine-key Pinyin (TSF test)`。仍在运行的程序可能继续加载旧 DLL；
若彻底退出再打开仍未刷新，保存工作后注销 Windows 并重新登录。
安装会清理未被使用的已知旧组件，不强制结束应用。

卸载时先切回其他输入法，关闭测试程序，再在 Windows 设置的应用列表中卸载「九键拼音」。
个人词库位于安装目录之外，安装器不计划删除它。当前安装包未签名；覆盖升级及卸载的验证状态、
包括运行目录清理限制，见[验收记录](docs/VALIDATION.md)。

## 键位

以下规则适用于 NumLock 灭灯。表中的数字均指**实体小键盘**。

| 小键盘 | 行为 |
| --- | --- |
| `8 → 2 ABC`、`9 → 3 DEF`、`4 → 4 GHI`、`5 → 5 JKL` | 九键拼音 |
| `6 → 6 MNO`、`1 → 7 PQRS`、`2 → 8 TUV`、`3 → 9 WXYZ` | 九键拼音 |
| `7` | 打开符号候选；再按返回原来的中文组合 |
| `0` / `Enter` | 确认高亮；空闲时分别输入空格与执行原生回车 |
| `-` | 组合期间退格删码；空闲时执行正文退格 |
| `+` / `.` | 输入 `，` / `。`；在符号区按 `.` 输入 `！` |
| `*` | 取消未上屏组合 |
| `/` | 保持原生行为 |

| 主键盘与鼠标 | 行为 |
| --- | --- |
| `1`–`8` | 有中文候选时选择本页相应编号；空位不误选，无中文候选时输入数字 |
| 字母、`9`、`0`、普通标点 | 交给应用；有中文候选时可先确认高亮中文再输入原字符 |
| 空格 | 有中文候选时只确认，不附带空格；空闲时输入空格 |
| `Enter` | 有组合时只确认；无候选但有编码时保留组合。按住不会发送或换行；松开后在空闲状态重新按才执行应用的原义 |
| `Esc` | 取消，未组合时交给应用 |
| `Backspace` / `Delete` | 中文区删码；拼音区删除光标左侧／右侧编码；空闲时交给应用 |
| 中文区 `←` / `→`、`↑` / `↓` | 移动中文高亮，按现有规则跨行、翻页；第一页首行 `↑` 进入拼音区 |
| 拼音区 `←` / `→` | 逐码移动；移到一端后进入相邻拼音，不在首尾循环 |
| `PgUp` / `PgDn` | 中文区翻页；拼音区按整项切换并把光标放在新项末尾 |
| `Home` / `End` | 有组合时进入拼音区，或在该区定位当前项的开头／末尾 |
| 点击拼音 | 激活对应项并定位光标，不锁定拼音或写入正文 |
| 拼音区 `↓` | 返回中文候选并保留实际编辑，不确认拼音 |

拼音区可以直接插入、删除编码；显示用的音节空格不占码位。确认拼音后，只刷新并
高亮中文候选；再确认一次才上屏。要在中文候选存在时输入实际的主键盘 `1`–`8`，
先用 Enter、空格或小键盘确认，把组合结束后再输入数字。

## 离线与个人词库

输入、候选生成和词频学习均在本地完成，无账号、云同步或在线候选服务。
个人词库在 `%LOCALAPPDATA%\NineKeyTsf\profile\luna_pinyin.userdb`。
备份前请退出使用九键拼音的程序，再复制整个 `profile` 目录；不要在词库写入期间复制。
需要重置时，安装目录 `v2-5\ResetUserDictionary.ps1` 可将已有词库移到本地备份，
不会删除备份。密码及明确受保护的输入框不接管。OpenCode 可访问性兼容路径不会学习
词频。

## 从源码构建和测试

需要 Windows x64、x64 MSVC 开发者命令提示符、Windows SDK、PowerShell、`curl.exe` 与
7-Zip；7-Zip 默认路径为 `%ProgramFiles%\7-Zip\7z.exe`。本地也支持 VS 2015 x64
工具链的现有路径回退。依赖准备首次需要联网，输入法运行不需要联网。

在源码目录执行：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\prepare.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\installer\prepare-tools.ps1
cmd.exe /d /c build-installer.cmd
```

构建输出位于 `run\NineKeyTsf-2.0.5-Setup-x64.exe`。不注册输入法也可用测试宿主运行：

```powershell
Start-Process .\run\NineKeyTsf.exe -ArgumentList '--replay' -Wait -PassThru
Start-Process .\run\NineKeyTsf.exe -ArgumentList '--prepared' -Wait -PassThru
```

`--replay` 是自动回放，`--prepared` 检查预编译词表。`--ui-preview`、`--pinyin-preview`
和 `--first-key-preview`
显示合成样例。普通应用、安装升级卸载和实体键的当前记录请见
[验收记录](docs/VALIDATION.md)。词库实验是可选项，见 [质量评估](quality/README.md)。

## 兼容性与许可

目前只提供 x64 输入法，没有 32 位和 ARM64 原生组件。部分自绘、受限或不公开文本
上下文的控件可能无法输入。OpenCode 的已知适配、回车防误触的测试范围和其他未验场景
见 [验收记录](docs/VALIDATION.md)。

本项目原创代码与文档采用 [MIT 许可证](LICENSE) 发布。[第三方声明](THIRD_PARTY_NOTICES.md)及
`LICENSES/` 记录第三方条款和预发布审核事项。

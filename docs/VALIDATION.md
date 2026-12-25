# 2.1.1 发布验收记录

本文记录 `NineKeyTsf v2.1.1` 键位微调与增量升级包的构建、自动化回归、安全回滚及用户词库延续校验结果，并保留 `v2.1.0` 完整选型记录，明确区分**已自动验证**与**待真机验收**项目。

语言 ID、TIP CLSID、语言配置 GUID 与个人词库路径（`%LOCALAPPDATA%\NineKeyTsf\profile\luna_pinyin.userdb`）均保持不变。安装包未签名。

## v2.1.1 增量升级与键位回归

| 项目 | 实际结果 |
| --- | --- |
| 改动范围 | 仅修改 NumLock 灭灯下三个按键：`0` 恢复为确认上屏（空闲输入空格）、`-` 恢复为退格（支持长按连删）、`.` 组合内改为向上导航（空闲输入 `。`）；词库、`.gram`、解码、UI、联动逻辑未改动 |
| 增量升级包 | `NineKeyTsf-2.1.1-Upgrade-from-2.1.0-x64.exe`（`2,296,310 B` / `2.19 MiB`，CRC `0x9194FC01`） |
| SHA-256 | `04b34e3df0767adb48430fdcd898bade7f4d0f94f741a4ca949cd96a50547c48` |
| 构建目录 `--replay` | `exit=0`，`REPLAY PASS`，1908 次回调，UI 更新 P95 `122.4 us`；`numpad-nav=1 zero-confirm=1 zero-idle-space=1 minus-code=1 held-minus=1 minus-document=1 minus-native=1 minus-selection=1 minus-unicode=1 kp-enter-confirm=1 kp-enter-idle=1 pinyin-sync-9894=1 fu-he-sync=1 click-sync=1 edit-after-preview=1 keypad-symbols-punctuation=1 partial-punctuation-kept=1` |
| 构建目录 `--prepared` | `exit=0`，首屏拼音额外耗时 P95 `20.5 us` |
| **Test A：缺失基础版本** | `/CHECKUPGRADE` 返回 `2`，未残留 `v2-7` |
| **Test B：单字节损坏拦截** | 翻转 `v2-6\shared\wx_dicts\duoyin.dict.yaml` 1 字节后，`/CHECKUPGRADE` 返回 `24` 并完整回滚移除 `v2-7` |
| **Test C：正常增量升级 + 硬链接独立 + 词库延续** | 先在 `v2-6` 训练 `luna_pinyin.userdb`；`/CHECKUPGRADE` 返回 `0`（`dllVer=2.1.1`、`notices211=True`、8 个复用文件大小与 SHA-256 全部一致）；**彻底删除 `v2-6`** 后，`v2-7` 运行 `--prepared` 返回 `0`（P95 `23.0 us`），导入 `v2.1.0` 训练的用户词库运行 `--learning-verify` 返回 `0`（`rank=0, compound-rank=0`） |
| 待真机验收（`v2.1.1`） | 真实桌面应用（记事本、浏览器、聊天软件、OpenCode）中的物理键手感与长按连删/防误发送、系统级 UAC 增量覆盖升级（含 `v2-6` 清理与真实 `profile` 保留）仍为 **待真机验收** |

---

# 2.1.0 发布验收记录（历史基线与选型）

本文记录 `NineKeyTsf v2.1.0` 本地构建、自动化回归、候选质量对比与安装包载荷校验的实际结果，并明确区分**已自动验证**与**待真机验收**项目。

语言 ID、TIP CLSID、语言配置 GUID 与个人词库路径（`%LOCALAPPDATA%\NineKeyTsf\profile\luna_pinyin.userdb`）沿用 `v2.0.5`。安装包未签名。

## 一、构建与安装包校验

| 项目 | 实际结果 |
| --- | --- |
| 工具链 | VS 2015 x64（`chcp 936` + `subst N:`），`NSIS 3.11`（`zlib` 非 solid，`.gram` 原样存储） |
| 安装包 | `NineKeyTsf-2.1.0-Setup-x64.exe`（`429,208,335 B`，CRC `0xEA3EBF34`） |
| SHA-256 | `d3550d88664157c6b62cdfe622d4e21f16d63e7af9dbd2d616e908520a114415` |
| `/CHECKPAYLOAD` | 隔离临时目录执行，返回 `0` |
| 载荷内容 | `v2-6\NineKeyTip-ui.dll` 版本 `2.1.0`；`shared\wanxiang-lts-zh-hans.gram` `383,997,996 B`；`shared\wx_dicts\*.dict.yaml` 共 6 个；`LICENSES\` 共 21 个文件（含 `cc-by-4.0.txt` 与 2.1.0 版 `THIRD_PARTY_NOTICES.md`）；`user\build\` 共 5 个编译产物 |
| 载荷 `--prepared` | `exit=0`，`pinyin=1 single=1 multi=1 ordered=1 distinct=1 partial=1 incomplete=1 continuous=1`，首屏拼音额外耗时 P95 `21.8 us` |
| 构建目录 `--replay` | `exit=0`，`REPLAY PASS`，1832 次回调，UI 更新 P95 `184.9 us` |
| 构建目录 `--prepared` | `exit=0`，`abbrev-999-items=8`，`abbrev-2946-ok=1 items=8 readings=4`，首屏拼音额外耗时 P95 `21.1 us` |

## 二、核心功能回归结果

### 1. 物理小键盘单手布局（`1–9` 保持不变）

- 已通过 `--replay`：`numpad-nav=1`、`kp-enter-confirm=1`、`kp-enter-idle=1`、`zero-code=1`、`held-zero=1`、`zero-document=1`、`zero-native=1`、`zero-selection=1`、`zero-unicode=1`、`legacy-edit=1`、`main-enter-confirm-no-forward-on-hold=1`、`next-enter-native-newline=1`、`abbrev-999-had-candidates=1 isolated-enter=1`。
- 涵盖：`/` `*` `-` `+` 分别映射 `←` `→` `↑` `↓`；空闲时经 `SendInput`/`PostMessageW` 转发原生方向键；`0` 组合内删码、组合外原生退格且支持长按连续删除；小键盘 `Enter` 与主键盘 `Enter` 同样严格状态隔离；`.`、`7`、`Esc` 与 `1–9` 手机布局维持原行为。

### 2. 拼音与中文候选实时联动修复

- **根因**：`RimeEngine` 此前仅在用户按确认键后调用 `ConstrainReading()` 修改底层输入；`NineKeyTip::NavigateReading()` 与 `SetCodeCaret()` 切换拼音候选时仅更新了 `readingIndex_` / `codeCaret_`，未同步向解码器提交当前高亮读音的预览约束，导致下方中文候选仍停留在全组合结果。
- **修复**：在 `RimeEngine` 新增 `readingBaseInput_` 及 `PreviewReading` / `CommitReadingPreview` / `CancelReadingPreview` / `HasReadingPreview`；在 `NavigateReading()` 与 `SetCodeCaret()` 切换拼音项时即时按原始数字编码预览筛选中文候选并重置分页；编辑编码或退格前自动恢复 `readingBaseInput_`；未切换拼音直接按 `↓` 保留默认全组合综合排序。
- **自动化验证**：`pinyin-sync-9894=1`、`fu-he-sync=1`、`click-sync=1`、`edit-after-preview=1`、`pinyin-character-page-boundaries-and-unlocked-return=1`。

## 三、300 样本候选质量对比与选型

测试条件：固定 300 条 9 类语料（`高频`:60、`长词`:40、`短句`:35、`长句`:30、`开发`:40、`简拼`:30、`混拼`:20、`歧义`:25、`低频`:20），离线冷启动查询（包含打开用户库耗时），统一使用 `NineKeyTsf.exe --quality`。

| 方案 | 数据许可 | Top-1 | Top-8 | Top-64 | 长句 | 短句 | 开发 | 长词 | 高频 | 简拼 | 混拼 | mean-ms | p95-ms | 峰值内存 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| A：`v2.0.5` Luna 基线 | LGPL-3.0 | 184 (61.3%) | 201 (67.0%) | 217 | 15/30 | 27/35 | 37/40 | 36/40 | 56/60 | 0/30 | 0/20 | 39.8 ms | 46.1 ms | 17.95 MiB |
| B2：Luna + `abbrev` | LGPL-3.0 | 196 (65.3%) | 222 (74.0%) | 249 | 15/30 | 27/35 | 37/40 | 36/40 | 56/60 | 3/30 | 9/20 | 55.1 ms | 123.7 ms | 26.60 MiB |
| E1：万象 + `abbrev`（无模型） | CC-BY-4.0 | 193 (64.3%) | 222 (74.0%) | 247 | 16/30 | 28/35 | 36/40 | 35/40 | 54/60 | 3/30 | 8/20 | 57.9 ms | 184.5 ms | 43.13 MiB |
| E2b：万象 + `abbrev` + `essay-bgw.gram` | CC-BY-4.0 + LGPL-3.0 | 192 (64.0%) | 221 (73.7%) | 246 | 18/30 | 28/35 | 35/40 | 33/40 | 54/60 | 3/30 | 8/20 | 60.1 ms | 193.6 ms | 79.54 MiB |
| E4：万象 + `wanxiang-lts.gram`（无简拼） | CC-BY-4.0 | 188 (62.7%) | 210 (70.0%) | 226 | 18/30 | 30/35 | 37/40 | 36/40 | 54/60 | 0/30 | 0/20 | 42.9 ms | 54.6 ms | 137.66 MiB |
| **E3：万象 + `abbrev` + `wanxiang-lts.gram`（采用）** | **CC-BY-4.0** | **199 (66.3%)** | **228 (76.0%)** | **253** | **18/30** | **30/35** | **37/40** | **36/40** | **54/60** | **3/30** | **8/20** | **80.2 ms** | **312.4 ms** | **252.82 MiB** |
| *D：雾凇 + `abbrev`（对照）* | *GPL-3.0-only* | *196 (65.3%)* | *224 (74.7%)* | *247* | *16/30* | *26/35* | *38/40* | *37/40* | *53/60* | *5/30* | *8/20* | *53.8 ms* | *140.2 ms* | *33.02 MiB* |
| *D3：雾凇 + `abbrev` + `wanxiang-lts.gram`（对照）* | *GPL-3.0-only + CC-BY-4.0* | *201 (67.0%)* | *229 (76.3%)* | *252* | *18/30* | *28/35* | *39/40* | *37/40* | *53/60* | *5/30* | *8/20* | *59.6 ms* | *167.1 ms* | *233.68 MiB* |

**选型结论**：
- **采用 E3**（`rime-wanxiang-base v18.4.2` 简体 6 表去声调 + `wanxiang-lts-zh-hans.gram` + `abbrev/^([a-z]).+$/$1/` + 万象官方九键惩罚参数）。相比 `v2.0.5` 基线，Top-1 `+5.0 pp`、Top-8 `+9.0 pp`、Top-64 `+36` 条、长句 `+3` 条、短句 `+3` 条、简拼/混拼零无候选。
- **不采用 `zh-hans-t-essay-bgw.gram`**：直接配繁体 `luna_pinyin` 会繁简错配导致退化（`top1=186/300`、`long-top1=11/30`）；配万象简体词库虽改善长句（`18/30`），但综合指标仍低于 `wanxiang-lts-zh-hans.gram`。
- **不随包分发雾凇拼音**：虽 `D3` Top-1 多 2 条，但受 `GPL-3.0-only` 许可限制，且短句、高频与 Top-64 均低于 `E3`。
- **平均按键与延迟**：`E3` 平均输入 `10.10` 键、选词 `1.44` 键（总计 `11.54` 键，可解样本 `256` 条 vs 基线 `220` 条）、消歧 `3` 次、`empty=0`。长句（30–36 码）叠加 `abbrev` 会抬高 P95 延迟（约 `312 ms`），非长句中位延迟仍约 `40–45 ms`。

## 四、学习与升级兼容验证

- **载荷目录学习闭环**（隔离目录）：`--learning-baseline`（`rank=6, compound-rank=-1`）→ `--learning-reject`（失败上屏后仍为 `6`，未污染词库）→ `--learning-train`（`rank=0, compound-rank=0`）→ `--learning-verify`（新进程读回 `rank=0, compound-rank=0`），均 `exit=0`。
- **`v2.0.5` 用户词库 → `v2.1.0`（E3）升级兼容**：先以 `v2.0.5` Luna 基线词表训练出 `luna_pinyin.userdb`（`rank=3→0, compound-rank=-1→0`），将其复制到隔离的 `v2.1.0` E3 用户目录后新进程运行 `--learning-verify`，返回 `exit=0`、`rank=0, compound-rank=0`。

## 五、已知问题与待真机验收清单

以下项目**未在真实桌面应用与系统级安装环境中执行**，标记为 **待真机验收**：

| 项目 | 当前状态 | 验收说明 |
| --- | --- | --- |
| 真实应用输入（记事本、Chrome/Edge、聊天软件、OpenCode） | **待真机验收** | 需用空白文档实测中英混输、长句延迟体感与候选框跟随 |
| 实体小键盘手感与长按行为 | **待真机验收** | 实测 `/` `*` `-` `+` 单手导航、`0` 连续删码、小键盘 `Enter` 与主键盘 `Enter` 防误发送及 NumLock 快速切换 |
| 真实系统覆盖升级与卸载 | **待真机验收** | 需在测试机从 `v2.0.5` 覆盖安装到 `v2.1.0`，核对加载 DLL 版本为 `2.1.0`、`v2-5` 旧目录清理情况、`%LOCALAPPDATA%\NineKeyTsf\profile` 个人词库保留及卸载干净程度 |
| 简拼命中率进一步提升 | 已知限制 | 当前 `abbrev/^([a-z]).+$/$1/` 下简拼 Top-1 为 `3/30`（Top-8 为 `6/30`，Top-64 为 `15/30`），例如 `2946`（`cxgn`）因词库未收录四字整词「程序功能」仍未能直接置顶；后续可评估引入万象 `t9_abbrev` 常用简码词频表（CC-BY-4.0）或优化简拼加权 |
| 安装包体积与内存 | 已知权衡 | 因内嵌 `383,997,996 B` `.gram` 模型，安装包约 `409.3 MiB`，运行峰值内存约 `252.8 MiB` |
| 64 位与未签名 | 已知限制 | 仅提供 x64 未签名安装包，无 32 位/ARM64 原生组件 |
| `v2.0.5` 安装器卸载目录清理边界 | 已知历史问题 | 卸载仍对已知旧运行目录（现含 `v2-5`）使用 `RMDir /r /REBOOTOK` |

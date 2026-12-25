# 更新日志

## v2.1.0

### 新增与优化
- **单手方向导航键位重排**（NumLock 灭灯）：保持 `1–9` 既有手机九键布局不变（`8=ABC`、`9=DEF`、`4=GHI`、`5=JKL`、`6=MNO`、`1=PQRS`、`2=TUV`、`3=WXYZ`、`7=符号`），将运算区与底部键重排为：`/`→`←`、`*`→`→`、`-`→`↑`、`+`→`↓`、`0`→退格、`Enter`→统一确认/回车（严格状态隔离，长按不触发发送/换行），`.` 与 `Esc` 保持原有行为。空闲状态下 `/` `*` `-` `+` 转发原生方向键。
- **万象简体词库 + 本地离线语法模型**：切换至 `rime-wanxiang-base v18.4.2`（CC-BY-4.0，`zi`/`jichu`/`duoyin`/`diming`/`mingren`/`yiren`，构建时去声调为纯 ASCII 拼音）并启用 `wanxiang-lts-zh-hans.gram`（`383,997,996 B`，CC-BY-4.0，`librime-octagram` 离线加载，官方九键搭配惩罚参数）。保留 `dictionary: luna_pinyin` 与 OpenCC `t2s.json`，兼容升级 `v2.0.5` 用户词库。
- **首字母简拼与混合拼音**：在 `speller/algebra` 的 `xlit` 之前启用 `abbrev/^([a-z]).+$/$1/`。
- **300 样本 9 类评估语料**：`quality/corpus.tsv` 扩充至 300 条（高频、长词、短句、长句、开发、简拼、混拼、歧义、低频），`quality_probe` 支持按组统计命中率、延迟、按键成本和峰值内存。

### 修复
- **拼音与中文候选联动不同步 Bug**：在 `RimeEngine` 中新增 `readingBaseInput_` 与 `PreviewReading` / `CommitReadingPreview` / `CancelReadingPreview`；在 `NineKeyTip::NavigateReading` 和 `SetCodeCaret` 中切换拼音候选时立即基于原始数字编码实时筛选下方中文候选并重置分页。未切换直接按 `↓` 仍保留默认全组合综合排序。
- **安装器清理白名单补齐**：`installer/setup_actions.cpp` 补齐 `LICENSES/` 全部许可文件、`THIRD_PARTY_NOTICES.md`、`wx_dicts/`、`wanxiang-lts-zh-hans.gram` 及旧版 `v2-5` 运行目录。

### 指标变化（300 条固定语料，对比 v2.0.5 基线）
- Top-1：`184/300 (61.3%)` → `199/300 (66.3%)`（`+5.0 pp`）
- Top-8：`201/300 (67.0%)` → `228/300 (76.0%)`（`+9.0 pp`）
- Top-64：`217/300` → `253/300`
- 长句 Top-1：`15/30` → `18/30`（`+10.0 pp`）
- 短句 Top-1：`27/35` → `30/35`（`+8.6 pp`）
- 简拼 / 混拼 Top-1：`0/30` → `3/30`、`0/20` → `8/20`

## v2.0.5

- 首次 GitHub 开源预览发布（MIT 许可），基于 Luna Pinyin + `essay` 与 `librime 1.19.0`。
- 完成首键字母与汉字候选、两行四列候选窗、统一高亮状态机、主/小键盘回车防误触、本地动态学习与跨进程持久化。

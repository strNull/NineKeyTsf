# 可重复的九键输入质量实验（v2.1.0）

先按项目 README 准备依赖并运行 `build.cmd`。本目录包含 300 条 9 类固定测试语料（[corpus.tsv](corpus.tsv)）和独立个人学习样本（[personal.tsv](personal.tsv)），两者互不重叠：

- `高频`（60）、`长词`（40）、`短句`（35）、`长句`（30）、`开发`（40）、`简拼`（30）、`混拼`（20）、`歧义`（25）、`低频`（20）。

运行基线与对照实验：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\quality\run-comparison.ps1
```

脚本在 `build\quality-<随机值>` 中创建隔离测试目录，不访问已安装输入法的个人词库（`%LOCALAPPDATA%\NineKeyTsf\profile`）。编译和推理均在本地离线完成。每组 TSV 明细写入 `quality.log`，按组及总体输出 `top1`、`top8`、`top64`、`input-keys-mean`、`select-keys-mean`、`keys-mean`、`disambiguation`、`empty`、`mean-ms`、`p95-ms` 和 `peak-working-set-MiB`。

## 指标口径

- 排名从 1 开始，`0` 表示直接候选前 64 项未命中；平均排名只统计命中样本。
- 估算按键为编码、翻页和数字确认之和；未直接命中时尝试一次可见拼音约束并计入移动/确认开销。
- 长句准确率为整句完全一致的 Top-1。
- 延迟从新建组合到取得首屏中文和拼音候选，包含打开用户库开销，不含 TSF 调度与界面绘制。
- 个人学习验证用独立目录测试：`--learning-baseline`、`--learning-reject`（确认拒绝写入不污染词库）、`--learning-train`、`--learning-verify`（跨进程读回）。

## v2.1.0 选型结论

- **采用方案**：`rime-wanxiang-base v18.4.2`（简体 6 表去声调）+ `wanxiang-lts-zh-hans.gram`（`383,997,996 B`）+ `abbrev/^([a-z]).+$/$1/` + 万象官方九键惩罚参数。两份数据均为 **CC-BY-4.0**，完整评估数据见 [验收记录](../docs/VALIDATION.md)。
- **未采用方案**：
  - `zh-hans-t-essay-bgw.gram`（40.9 MB，LGPL-3.0）：与繁体 `luna_pinyin` 词表繁简错配导致退化；配万象简体词库虽有改善，但仍低于 `wanxiang-lts-zh-hans.gram`。
  - [雾凇拼音](https://github.com/iDvel/rime-ice)（`1b6b7d8`，**GPL-3.0-only**）：仅用于本地参考基准，因协议限制且短句/高频/Top-64 指标未全面优于万象，不随项目分发。

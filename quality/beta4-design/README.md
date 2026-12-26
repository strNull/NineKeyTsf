# Beta.4 设计试验数据

[设计说明](../../docs/BETA4-DESIGN.md)对应基线 `6091978`。目录仅包含合成测试集、约定和汇总表。试验原型未进入默认构建。

## 条件

- 事前冻结[协议](protocol.md)、[合成样本](holdout.tsv)、[样本说明](sample.md)及 A 至 F 脚本和索引指纹。按 UTF-8 LF 校验语料 SHA-256 为 `ee9d425845e6a0f500e8c662ef83683cffb697f02ced01214001a2d89e4292e3`。本轮之后这批样本改作回归集，下轮泛化需新盲集。
- Windows x64，MSVC，`/O2 /EHsc /utf-8`，用项目 `run` 的 Rime、预编译方案、万象语法模型、入口脚本和专业索引。工作目录按变体和阶段隔离。只从本次或历史合成档案的副本开始训练，每轮测量另起进程。未连接应用程序或个人配置。
- 变体 A 是 Beta.3。B 至 F 的差异见协议。G 组合 B 与自适应学习，属于查看结果后追加的探索。同样属于探索的还有重码压力、只练混拼、长句、锁定读音和学习迁移。A 至 F 和 G 使用相同引擎源码。索引来源 `jichu.dict.yaml` SHA-256 为 `5fad5aa0ac107f397df2cc3631d01c7d3c1270b91867651924bfaf8597edfc44`。生成文件 SHA-256 为 `f7990455476d5183d89d6054818f553b79af793b235b2d11da54b48a8b8030a6`。G 的 Lua 文件 SHA-256 为 `c235f5821f0636c1273315a376d059f57d707136750aaea8b9bc3f3015f9feac`。

## 表格读法

- [配对结果](paired-summary.tsv)由 [paired.cpp](../paired.cpp) 和 [run-paired.py](../run-paired.py) 驱动。`fresh` 的 336 次包括 108 × 3 次短语和 12 条长句。`other` 为两种附加混拼，`past` 为原始 300 条与 126 条，`exposure` 为刻意选取的重码，`test1/test3` 为全拼训练一轮、三轮后。Top 列是命中数，gain 和 loss 是相对同阶段 A 逐条增加和丢失的数量。首选需确认一次且文本正确、组合清空。排名上限 64。
- [按键回放](key-summary.tsv)、[混拼练习](firstpick.tsv)、[纠错后的迁移](transfer.tsv)由 [practice.cpp](../practice.cpp) 回放每个编码键并刷新候选。`one_shot` 表示不移动光标就能正确确认。`nav` 为完成项的向下与向右次数总和。未进前 8 不猜选，保留在分母。`all_keys` 含未完成的编码键，不含取消或重试。每百字键数只计完成项。`short`、`abbrev` 均为简拼与混拼合计。未模拟翻页、主键盘直选、输入法切换和窗口写入。
- [覆盖](coverage.tsv)中 `dict_word` 为基础词表整词存在，`dict_reading` 为拼音也匹配，`mixed_eligible` 与 `mixed_kept` 核对该词的主混拼是否可生成并进入每码前八。即便是全拼行，最后两列仍只描述该词的混拼。`miss64` 按 B 的实际输出确定。
- [分段诊断](segments.tsv)复用 [sentence-probe.py](../sentence-probe.py) 的 `pool`、`cuts` 和 `expand`。`boundary` 和 `exact` 分别给定正确边界、完整拼音。`suffix` 与 `merged` 是按首项读音构造的独立去重候选池。耗时是对各后缀的额外 Rime 调用之和，未计 Python 合并及界面绘制。
- [漏词纠正](corrected.tsv)取全拼首次训练未能写入的全部 18 条。`menu` 逐步选择展开菜单中最长正确拼音前缀。`oracle` 直接给出目标拼音。两组都使用标准答案，`committed` 表示目标成功写入一次，后续排名均在重启后测量。迁移表 `control` 仅全拼一轮，`menu` 另加上述菜单纠错，`before` 为练缩写前禁学回放，`practice` 为实际练习，`restart` 为再启动后禁学回放。
- [性能](timings.tsv)复用 [perf3.py](../perf3.py)，只测 `--runtime-only`。顺序 A、G、G、A，每块三轮，每轮 10 词按三种拼法回放。`both` 对两块原始样本直接取分位数，不对两次 P95 做平均。`fresh` 是空用户档案，操作系统文件缓存未清空。

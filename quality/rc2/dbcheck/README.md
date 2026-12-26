# LevelDB 重开与恢复实验

此目录只供开发验证。探针独立运行，使用新建的合成库，不加载输入法，不接受词库路径。补丁只作用于指定的上游源码副本，项目构建和安装流程不会自动应用它。

## 为什么先测恢复

[librime 1.19.0](https://github.com/rime/librime/blob/1.19.0/src/rime/dict/level_db.cc#L73-L80) 使用 2 MiB 写缓冲区，未开启 LevelDB 的实验选项 [`reuse_logs`](https://github.com/google/leveldb/blob/bb74ef739973a70ca9f0d90788a1da89b788c0ad/include/leveldb/options.h#L138-L142)。该选项允许重开时复用预写日志（WAL）和清单（MANIFEST）。[读取器](https://github.com/google/leveldb/blob/bb74ef739973a70ca9f0d90788a1da89b788c0ad/db/log_reader.cc#L205-L255) 会把残缺的尾记录视为文件结束。此时按物理长度追加，会让后续有效记录接在一段无效数据后面。

[实验补丁](leveldb-replay-guard.patch) 复用原有读取和校验过程。仅当最后一条完整逻辑记录的结束位置与文件长度相等、读取时没有丢弃记录时，才允许对应文件追加。WAL 还要通过写批次检查。未通过时走原有重建或报错路径。即使首条记录残缺、没有可压实的内存表，也要更新清单，避免旧 WAL 在后续打开时反复重播。补丁保留上游默认关闭状态。

## 实测摘要

Windows x64，VS 2022，MSVC 19.44，Release。每格为重开后旧值和新值均可读的样本数。每个子样本从关闭后的库副本开始，故障数据均来自合成记录。复用关闭与开启分别计数。

| 场景 | 官方库关闭 | 官方库开启 | 保护版开启 |
| --- | ---: | ---: | ---: |
| 正常关闭、写后立即终止子进程 | 4/4 | 4/4 | 4/4 |
| WAL 残头 1–6 字节 | 12/12 | 0/12 | 12/12 |
| WAL 残体 11、51 字节 | 4/4 | 0/4 | 4/4 |
| 清单残尾后强制压实 | 7/7 | 0/7 | 7/7 |
| WAL 残尾且 `paranoid_checks=true` | 7/7 | 0/7 | 7/7 |
| 后两组各自的完整文件对照 | 2/2 | 2/2 | 2/2 |

前三行共 40 例，分别覆盖默认写入与 `sync=true`。官方开启复用时，16 个残尾样本均写入成功且当场可读，重开后全部缺少新值，其中 10 例的重开日志未出现损坏提示。后 32 例使用同步写入，残尾长度为 1–6、11 字节。清单残尾组的 5 例重开成功却无法读到原值和新值，另 2 例返回损坏错误。以上为定向注入，不能推算实际故障概率。

保护版在 `/MT` 和 `/MD` 下分别通过 72/72 例和 10/10 项附加检查。额外检查覆盖首条记录残缺、跨块分片缺尾、中段校验错误、清单校验失败、超过 2 MiB 触发恢复压实、两个 WAL 有序重播与删除、块末剩余 0–7 字节时的有效跨块写入。默认容错模式仍会跳过已损坏的块，保护措施无法恢复已经损坏的数据。严格模式遇到校验错误应拒绝打开。

每次运行还按关闭、开启的顺序各重开 100 次，检查计数、同进程二次打开失败、显式压实、切换配置后读取。保护版 `/MT` 单次运行的 `DB::Open` P50 为 30.58 → 2.37 ms，P95 为 42.95 → 3.41 ms，开启组 99 次复用 WAL。测试使用小型合成库，存在并发负载和顺序偏差。数据仅反映单库打开，不能换算成输入法首键延迟。子进程自终止不等同于突然断电。真实多进程切换、磁盘写满与长期大型库仍需单独验证。

## 同一日志块内的连带损失

**复用非空 WAL 的保护版仍存在已确认记录连带丢失的风险。** 独立运行 `guard.exe --block`，本次 `/MT` 结果返回 3。它使用 48 个不同键，每次同步写入、读回、关库，下次打开时再核对上一条。在关闭后的独立副本中，只翻转指定值的一位。探针按实际 WAL 内容选取损坏目标，若只剩最后一条，就跳过中间记录注入。

| 最终 WAL | 无损可读 | 损坏第 48 条 | 损坏第 24 条 |
| --- | ---: | ---: | ---: |
| 关闭复用，1 条，42 字节 | 48/48 | 47/48 | 已进入 SST，未注入 |
| 开启复用，48 条，2016 字节 | 48/48 | 47/48 | 23/48 |

默认容错模式下，[校验失败会跳过该物理块剩余部分](https://github.com/google/leveldb/blob/bb74ef739973a70ca9f0d90788a1da89b788c0ad/db/log_reader.cc#L243-L256)。第 24 条损坏后重开返回成功，日志显示丢弃 1050 字节，连带丢失第 25–48 条。另写一条再重开，新记录可读，原有缺失仍在。开启 `paranoid_checks` 时三个损坏副本均返回 `Corruption`，没有继续写入。此前的跨块检查只能证明后续完整块仍可读。以上为人为损坏后的影响范围，不能推算自然故障概率。

## 仅复用空日志

[另一项限制](../engine/empty.patch)只用于最终的隔离候选，须在恢复保护补丁之后应用。使用同一探针，执行默认命令、`--empty-edges` 和 `--block`。`--empty-edges` 另外检查空日志重用、第一笔写入及下次打开时轮换日志，跨块完整值检查同时要求文件名按预期轮换。默认组 72/72 通过，边界组 13/13 通过。重复写 48 次后，两侧最后的日志都只有第 48 条。破坏这条时，两边容错模式均保留前 47 条，严格模式均拒绝打开。此时已经不存在位于同一日志中的第 24 条，未对压实后的 SST 做等价破坏。

严格模式的结论只适用于数据库接口。[librime 的打开逻辑](https://github.com/rime/librime/blob/1.19.0/src/rime/dict/level_db.cc#L295-L315)还可能尝试修复。单个记录的校验失败、文件系统读写失败、断电和磁盘写满仍需单独验收。

## 复现

使用 VS 2022 x64 开发者命令提示符、CMake 3.22+、Ninja 和 Git。在仓库外准备一个空的、路径较短且仅含 ASCII 字符的目录，将本目录的 `dbcheck.cpp` 和 `leveldb-replay-guard.patch` 复制进去。解压 [librime 官方 x64 MSVC 依赖包](https://github.com/rime/librime/releases/download/1.19.0/rime-deps-1.19.0-Windows-msvc-x64.7z) 到 `deps`。本次归档的 SHA-256 为 `07723ebc2936dc0e711ed82551c3590348ebcd70cdf80ac76f3e747b5ddb09cc`。

在该空目录中编译官方对照组，以下两次运行预期均返回 3。

```bat
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DNDEBUG /Ideps\include dbcheck.cpp deps\lib\leveldb.lib /Fe:official.exe
official.exe
official.exe --edges
```

取 [librime 固定的 LevelDB 提交](https://github.com/google/leveldb/tree/bb74ef739973a70ca9f0d90788a1da89b788c0ad)（API 1.23）到新的源码副本，应用保护补丁。以下两次运行预期均返回 0。

```bat
git -c core.autocrlf=false clone --no-checkout https://github.com/google/leveldb.git leveldb
git -C leveldb -c core.autocrlf=false checkout --detach bb74ef739973a70ca9f0d90788a1da89b788c0ad
git -C leveldb -c core.autocrlf=false apply --check ..\leveldb-replay-guard.patch
git -C leveldb -c core.autocrlf=false apply ..\leveldb-replay-guard.patch
cmake -S leveldb -B mt -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DBUILD_SHARED_LIBS=OFF -DLEVELDB_BUILD_TESTS=OFF -DLEVELDB_BUILD_BENCHMARKS=OFF -DLEVELDB_INSTALL=OFF
cmake --build mt --target leveldb --parallel 2
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DNDEBUG /Ileveldb\include dbcheck.cpp mt\leveldb.lib /Fe:guard.exe
guard.exe
guard.exe --edges
```

若使用 `/MD`，将上述构建目录 `mt` 统一换成 `md`，运行时改为 `MultiThreadedDLL`，探针也改用 `/MD`。两种方式都生成静态 `leveldb.lib`，链接方需匹配相同的 CRT。不要混用官方 `/MT` 静态库和 `/MD` 探针。

默认运行在程序旁的新 `results_*` 目录保留 `results.csv`、`faults.csv` 及合成库，`--edges` 输出逐项结果。`--block` 单列同块损坏检查，发现额外记录丢失会返回 3。返回码 0 表示全部检查通过，2 表示测试过程异常，3 表示存在失败样本。不要提交这些目录或原始日志。

补丁所涉及的上游代码采用 BSD 3-Clause，完整版权声明、条件及免责条款见 [LevelDB 许可](../../../LICENSES/leveldb.txt)及[固定版本原文](https://github.com/google/leveldb/blob/bb74ef739973a70ca9f0d90788a1da89b788c0ad/LICENSE)。

# RC.2 引擎实验复现

本目录只生成独立探针对照用的 DLL。正常的 [prepare.ps1](../../../prepare.ps1) 仍校验并使用官方原版。禁止把实验文件复制到安装目录、生产依赖目录或个人词库，也不要直接分发实验产物。

## 在空目录构建

需要 Windows x64、VS 2022 x64 开发者 PowerShell、CMake、Ninja、Git、系统 tar、Python 3.12。请使用磁盘空间充足、短路径的本地目录。下载阶段仅获取公开源码和工具依赖，构建脚本本身不联网。

1. 在单独的缓存目录按 [sources.tsv](sources.tsv) 逐行取 `https://codeload.github.com/{仓库}/tar.gz/{提交}`，保存为 `{提交}.tar.gz`。四列分别是解压目标、仓库、提交和 SHA-256。Lua 最后一份归档包含该插件的第三方源码。
2. 缓存 [Boost 1.92.0](https://archives.boost.io/release/1.92.0/source/boost_1_92_0.tar.bz2)，保留文件名。将 [librime 1.19.0 MSVC x64 依赖](https://github.com/rime/librime/releases/download/1.19.0/rime-deps-1.19.0-Windows-msvc-x64.7z) 存为 `deps.7z`。
3. 从仓库根目录执行 `python -B -X utf8 quality/rc2/engine/build.py D:\rc2-cache D:\rc2-build --jobs 3`。输出目录必须不存在，且位于仓库和缓存之外。脚本校验所有归档后才解压。工具链不匹配时应停下核实，不能跳过校验。
4. 成功后输出 `base`、`index`、`candidate` 三个目录，每个目录各有一份 `rime.dll`。在各自的独立运行目录中配上同一份由 RC.1 公开构建部署的 `shared` 和 `user/build`。不得复制 `user` 的其他内容。再按[对照说明](../README.md)回放。文件时间戳、构建路径及 PDB 会影响二进制哈希。

## 版本差异

- `base` 为同源对照。保留上游三个插件。因本机 MSVC 14.44 链接官方静态包缺符号，按固定提交重编 yaml-cpp 与 marisa-trie，三组 LevelDB 也从同一提交构建。需另与官方发行 DLL 比较输出。
- `index` 仅应用 [查表补丁](index.patch)。保留[原查询](https://github.com/rime/librime/blob/1.19.0/src/rime/dict/table.cc#L663-L718)的层序、遍历顺序、评分及长词尾表。按层存储已匹配的前缀，交集稠密时同时遍历两个有序索引，稀疏时仍用二分查找。依赖固定版本的三级索引和每个音节 ID 对应一个分支的约定。升级后须复核。
- 中间版 `empty` 可从[退出修复前的实验](https://github.com/strNull/NineKeyTsf/tree/acf9ff87300d776c9ee140bd708d6bf64cbe3f1c/quality/rc2/engine)复现。在 `index` 上另用独立目录构建 [恢复保护](../dbcheck/leveldb-replay-guard.patch) 和 [空日志限制](empty.patch)。只复用长度为零的当前日志，涉及已有写入时恢复轮换。已写入的活跃日志、旧式前一日志、残尾或校验异常均不能作为正常空日志继续写入。参阅[恢复和单块故障](../dbcheck/README.md)。校验补丁应用后的源码，运行 `dbcheck`、`--empty-edges` 和 `--block` 后才允许在测试构建中开启复用。任何步骤失败均丢弃该次产物。
- `candidate` 采用上述限制并包含 [MSVC DLL 退出修复](exit.patch)，只针对进程已在终止的路径。明确调用 `finalize` 或宿主仍在运行时动态卸载均保留正常清理。不要将该 Windows 补丁直接用于静态链接或其他平台。
- [底层比对工具](compare-table.py) 可用 `python compare-table.py 原始table.cc 修改后table.cc 新文件.cc` 生成同时运行两种算法的测试源码。仅在另一份诊断构建中代替 `table.cc`，使用 `stages` 和 `measure` 回放。差异会触发进程终止，每 128 次记录一次比对下限。这类构建不能用于性能计时。

补丁涉及的上游源码遵循 BSD 3-Clause。见 [librime 许可](../../../LICENSES/librime.txt)、[LevelDB 许可](../../../LICENSES/leveldb.txt)和[第三方说明](../../../THIRD_PARTY_NOTICES.md)。实验构建不改变原始分发流程。

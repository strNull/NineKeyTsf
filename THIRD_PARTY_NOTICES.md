# 第三方来源与发布条件

九键拼音 2.0.5 安装包与本文件中的各组件均保留各自权利归属。原创项目许可证须由
权利人另行确认。本地包是发布候选；本文件末尾的门槛关闭后才可公开分发。

| 组件 | 来源与版本 | 使用与义务 |
| --- | --- | --- |
| Microsoft Windows Classic Samples：TSFApp | [固定提交 `434f6002`](https://github.com/microsoft/Windows-classic-samples/tree/434f6002bdf9cf9829406c3ff2b33387982d6168/Samples/Win7Samples/winui/tsf/tsfapp) | MIT，版权 Microsoft Corporation。`prepare.ps1` 下载并调整两个头文件，供可选测试宿主编译。安装包不含该宿主；复用处保留 `LICENSES/windows-classic-samples.txt`。 |
| librime | [1.19.0 Windows MSVC x64 官方发行](https://github.com/rime/librime/releases/tag/1.19.0) | `rime.dll` 原样分发。BSD-3-Clause，保留版权、条款和免责声明。该 DLL 静态包含上游依赖；仅核对导入的 Windows DLL 不足以审定静态成分，见下文。 |
| librime 官方 Windows 包中的插件 | [librime-lua `e4f42df`](https://github.com/hchunhui/librime-lua/tree/e4f42df)、[librime-octagram `57d18b9`](https://github.com/lotem/librime-octagram/tree/57d18b9)、[librime-predict `920bd41`](https://github.com/rime/librime-predict/tree/920bd41) | 官方包 `version-info.txt` 所列；三个插件均为 BSD-3-Clause。Lua 自身为 MIT。输入方案不加载这些插件的脚本或模型；其代码仍随上游 DLL 一起分发。 |
| librime 静态及头文件依赖 | [1.19.0 子模块清单](https://github.com/rime/librime/tree/1.19.0/deps)：LevelDB `bb74ef7`、yaml-cpp `56e3bb5`、marisa-trie `3e87d53`、OpenCC `025f371`；[Boost 1.92.0](https://github.com/boostorg/boost/tree/boost-1.92.0) | LevelDB BSD-3-Clause、yaml-cpp MIT、marisa-trie 双许可（按其版权文件的 BSD 选项）、OpenCC Apache-2.0、Boost BSL-1.0。`LICENSES/` 收录版权和许可文本。GoogleTest 是上游测试依赖，本包不单独分发。 |
| OpenCC 静态依赖 | [OpenCC 固定提交的 deps](https://github.com/BYVoid/OpenCC/tree/025f371dc76b598d77384fbdab90c937471844d8/deps) | 为可能进入 OpenCC 静态构建的 marisa、Darts-clone、RapidJSON 保留相应许可。官方构建是否启用每个条件组件须按构建记录复核。 |
| OpenCC `t2s` 字典与配置 | [OpenCC 1.1.9 PyPI wheel](https://pypi.org/project/OpenCC/1.1.9/)；固定下载及 SHA-256 见 `prepare.ps1` | 安装包仅取 `t2s.json`、`TSCharacters.ocd2` 和 `TSPhrases.ocd2`，不分发 Python 扩展。保留 wheel 许可和 OpenCC Apache-2.0 文本。公开前再核对对应字典文本来源、来源声明和是否有适用的 NOTICE。 |
| Luna Pinyin 词表 | [rime-luna-pinyin `f37b542`](https://github.com/rime/rime-luna-pinyin/tree/f37b542c8cc41e79682e5e3040154ce6e3f17ff8) | 上游附 LGPL-3.0 文本。安装包包含原样 YAML 和编译词表；保留词库头部来源声明、LGPL 和 GPLv3 文本，并随发布提供确切 YAML、编译配置和构建步骤。 |
| essay 预置词频 | [rime-essay `231c194`](https://github.com/rime/rime-essay/tree/231c194e114d0cdd33cb8efb436d31faac55b8bc) | 上游附 LGPL-3.0 文本。安装包包含原样 `essay.txt`，公开时同时提供原数据及构建步骤。 |
| NSIS | [NSIS 3.11](https://sourceforge.net/projects/nsis/files/NSIS%203/3.11/) | 编译器是构建工具，安装包包含其生成的 stub 和使用的插件；采用 zlib 压缩，保留完整 `LICENSES/nsis.txt`，不使用 LZMA/CPL 压缩模块。 |
| Windows SDK、MSVC、7-Zip | Microsoft／[7-Zip](https://www.7-zip.org/) | 构建依赖；不分发编译器、SDK、7-Zip 或调试符号。依赖系统 DLL 由 Windows 提供。 |
| 雾凇拼音 | [rime-ice](https://github.com/iDvel/rime-ice) | 仅供可选 `quality/` 对照脚本下载。GPL-3.0-only，上游词表和构建产物不在发布源码或安装包内。 |

## 公开发布前必须确认

1. **原创授权：** 由权利人批准项目自身许可证和版权署名。根目录 `LICENSE` 目前没有授予原创代码的公开许可。
2. **Luna、essay 及 OpenCC 数据：** 保留原文件、词库头的归属、对应许可和可重建资料。Luna 头部列出 CC-CEDICT、Android PinyinIME、Chewing、三拼简繁、OpenCC 和萌典等来源；不能仅凭上游 LGPL 文件认定所有上游数据的再分发义务已完全履行。核对适用的署名、共享条件、数据来源许可及可能的额外声明。在分发编译词表的同时，提供对应源数据及生成脚本；不能只发布一个 EXE。
3. **上游预编译 DLL：** 官方包未附完整二进制物料清单。与上游固定发行记录核对实际静态成分、Lua 第三方分支的具体提交与许可、OpenCC 条件构建项以及工具链静态运行库／再分发条款；若需更多声明则补齐，无法核实的情况下先不公开二进制。源码准备脚本给出官方上游的下载地址及版本。
4. **发布材料：** 安装包中的许可文本是此轮收集到的上游通知，不等于所有来源已批准。审核后把对应数据和必要声明与 Release 资产同处提供，并核对 SHA-256。

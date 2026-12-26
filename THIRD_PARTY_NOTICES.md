# 第三方来源与许可声明

九键拼音（NineKeyTsf）2.2.0-beta.3 原创代码与文档采用根目录 [MIT 许可证](LICENSE) 发布。安装包与本文件中的各第三方组件均保留各自权利归属与许可义务。

| 组件 | 来源与版本 | 使用与义务 |
| --- | --- | --- |
| Microsoft Windows Classic Samples：TSFApp | [固定提交 `434f6002`](https://github.com/microsoft/Windows-classic-samples/tree/434f6002bdf9cf9829406c3ff2b33387982d6168/Samples/Win7Samples/winui/tsf/tsfapp) | MIT，版权 Microsoft Corporation。`prepare.ps1` 下载并调整两个头文件，供可选测试宿主编译。安装包不含该宿主；复用处保留 `LICENSES/windows-classic-samples.txt`。 |
| librime | [1.19.0 Windows MSVC x64 官方发行](https://github.com/rime/librime/releases/tag/1.19.0) | `rime.dll` 原样分发。BSD-3-Clause，保留版权、条款和免责声明。 |
| librime 官方 Windows 包中的插件 | [librime-lua `e4f42df`](https://github.com/hchunhui/librime-lua/tree/e4f42df)、[librime-octagram `57d18b9`](https://github.com/lotem/librime-octagram/tree/57d18b9)、[librime-predict `920bd41`](https://github.com/rime/librime-predict/tree/920bd41) | 官方包 `version-info.txt` 所列的三个插件均为 BSD-3-Clause，Lua 自身为 MIT。`librime-octagram` 加载离线 `.gram` 语法模型。2.2.0-beta.2 起通过自带的 `librime-lua` 在本地运行项目的 `shared/lua/nine_key.lua`。未启用 `librime-predict`。 |
| librime 静态及头文件依赖 | [1.19.0 子模块清单](https://github.com/rime/librime/tree/1.19.0/deps)：LevelDB `bb74ef7`、yaml-cpp `56e3bb5`、marisa-trie `3e87d53`、OpenCC `025f371`；[Boost 1.92.0](https://github.com/boostorg/boost/tree/boost-1.92.0) | LevelDB BSD-3-Clause、yaml-cpp MIT、marisa-trie 双许可（BSD 选项）、OpenCC Apache-2.0、Boost BSL-1.0。`LICENSES/` 收录完整文本。 |
| OpenCC 静态依赖 | [OpenCC 固定提交的 deps](https://github.com/BYVoid/OpenCC/tree/025f371dc76b598d77384fbdab90c937471844d8/deps) | 收录 marisa、Darts-clone、RapidJSON 许可文本。 |
| OpenCC `t2s` 字典与配置 | [OpenCC 1.1.9 PyPI wheel](https://pypi.org/project/OpenCC/1.1.9/)；SHA-256 见 `prepare.ps1` | 仅取 `t2s.json`、`TSCharacters.ocd2` 和 `TSPhrases.ocd2`，用于兼容历史用户词库中的繁体词条转简体输出，不分发 Python 扩展。保留 `LICENSES/opencc.txt` 与 `LICENSES/opencc-wheel.txt`。 |
| 万象基础词库（rime-wanxiang-base） | [amzxyz/rime-wanxiang `v18.4.2`](https://github.com/amzxyz/rime-wanxiang/releases/tag/v18.4.2)（`rime-wanxiang-base.zip`，SHA-256 `34F4FCB80F1CB0A4381F360AB10F22492577B0021F7948A1465B5A5B6DE17B84`） | **CC-BY-4.0**。本项目仅提取 `zi`、`jichu`、`duoyin`、`diming`、`mingren`、`yiren` 六张简体词表，由 `prepare.ps1` 去除拼音声调符号转为纯小写 ASCII 拼音 YAML（`shared/wx_dicts/`），外层保留 `dictionary: luna_pinyin` 名称以延续现有用户词库。保留署名与完整 `LICENSES/cc-by-4.0.txt`。 |
| 九键专业词与三字索引（`shared/nine_key_terms.tsv`） | [万象 v18.4.2](https://github.com/amzxyz/rime-wanxiang/releases/tag/v18.4.2) 的 `jichu` 与 `zi`、下列 THUOCL IT | 万象数据按 **CC BY 4.0** 署名。项目以 `tools/Build-Terms.ps1` 筛选专业词、去重、切词补音、按词频和文档频率排序，生成九键简拼、混拼和补充全拼索引。Beta.6 另从 `jichu` 提取相邻三字组合并去重，用于整句排序。Beta.10 合并 THUOCL IT 的 2–6 字中文词与既有技术词根，去重后用于核对整句分词。保留各来源声明。 |
| 清华大学开放中文词库 IT | [THUOCL，固定提交 a30ce79](https://github.com/thunlp/THUOCL/tree/a30ce79d895d01ab5132a5c74c29703ff7efb4cc) | **MIT**，Copyright (c) 2018 THUNLP，随包附 [LICENSES/thuocl.txt](LICENSES/thuocl.txt)。本项目使用了清华大学开放中文词库。韩世依, 张钰晖, 马云山, 涂存超, 郭志芃, 刘知远, 孙茂松. THUOCL：清华大学开放中文词库. 2016. |
| 万象离线语法模型（wanxiang-lts-zh-hans.gram） | [amzxyz/RIME-LMDG `LTS`](https://github.com/amzxyz/RIME-LMDG/releases/tag/LTS)（`383,997,996 B`，SHA-256 `F524299E34277883F36068EC2CD036BAC91D16656C39F66279C91408AA0A742B`） | **CC-BY-4.0**。随安装包原样离线分发至 `shared/wanxiang-lts-zh-hans.gram`，由 `librime-octagram` 本地加载。保留署名与完整 `LICENSES/cc-by-4.0.txt`。 |
| Luna Pinyin / essay（旧版基线参考） | [rime-luna-pinyin `f37b542`](https://github.com/rime/rime-luna-pinyin/tree/f37b542c8cc41e79682e5e3040154ce6e3f17ff8)、[rime-essay `231c194`](https://github.com/rime/rime-essay/tree/231c194e114d0cdd33cb8efb436d31faac55b8bc) | 上游附 LGPL-3.0 文本。2.1.0 安装包不再随附这两套数据，仅在 `prepare.ps1` 与 `quality/` 对照脚本中保留用于历史基线复现；`LICENSES/` 中仍保留相应许可文本供参考。 |
| zh-hans-t-essay-bgw.gram（实验对照） | [lotem/rime-octagram-data](https://github.com/lotem/rime-octagram-data) | LGPL-3.0，仅在本地选型实验中使用，未随 2.1.0 源码或安装包分发。 |
| 雾凇拼音（实验对照） | [iDvel/rime-ice](https://github.com/iDvel/rime-ice) | **GPL-3.0-only**，仅用于本地 `quality/` 对照基准，未随源码包或安装包分发。 |
| NSIS | [NSIS 3.11](https://sourceforge.net/projects/nsis/files/NSIS%203/3.11/) | 安装包包含其 stub 与插件，采用 zlib 压缩（`.gram` 模型原样存储以缩短构建时间），保留完整 `LICENSES/nsis.txt`。 |
| Windows SDK、MSVC、7-Zip | Microsoft／[7-Zip](https://www.7-zip.org/) | 构建依赖；不分发编译器、SDK、7-Zip 或调试符号。 |

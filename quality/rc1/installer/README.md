# RC.1 安装流程与个人词库回归

以下三个测试只使用临时工作目录。复测时每次换一个尚不存在的本机目录，路径宜短。依赖 Python 3.12、PowerShell、Git 标签和仓库准备好的 NSIS 3.11。输入程序都应来自自己信任的公开源码构建。不要指定安装目录或个人词库。

## NSIS 控制流故障注入

在仓库根目录运行，按需替换测试盘符。第一条会复现归档版已知问题，预期以非零状态结束。第二条测试当前源码。

~~~powershell
python -X utf8 .\quality\rc1\installer\flow.py D:\nk-check-before --baseline
python -X utf8 .\quality\rc1\installer\flow.py D:\nk-check-after
~~~

[测试程序](flow.py)读取前一预览版 `v2.2.0-beta.1` 和待测版本的两个 [NSIS Section](../../../installer/NineKeyTsf.nsi)，仅接受已识别指令。编译[独立测试程序](fixture.nsi.in)，保留条件、跳转、错误标志和父子进程等待。用普通权限调用测试程序自身，替换提权操作。将注册表访问改到独立 INI，TSF 辅助命令改为指定结果，打包内容改为无执行能力的标记文件。移除目录时仅在测试范围内移到留证位置。检查模拟稳定版、学习档案、固定短语和统计文件的哨兵均保持原样。

输出按行依次为场景、版本、操作、注入故障、退出码、模拟启用状态、调用过的辅助命令集合。退出码非零可以表示测试正确地拦截了某一步，最终以断言和进程总退出码判定。

- 版本切换覆盖旧版安装、拒绝覆盖升级、卸旧后再装、旧版卸载程序拒绝新版本、同版重试不覆盖已有 DLL。新脚本还验证首次登记、旧登记缺少计数时的重试和登记计数写入失败。
- 新装覆盖提权取消、校验失败、注册失败、卸载信息写入失败、启用失败及随后重试。卸载覆盖取消、当前用户停用失败、注销失败、部分注销、残留 COM 路径和删除卸载信息失败。
- 归档 Beta.12 在测试中漏报同版本重试时的模型缺失。通过 [ExecShellWait](https://nsis.sourceforge.io/Docs/Chapter4.html#execshellwait) 等待的子进程已经退出，旧注册路径仍然存在。另有同版登记失败和三个卸载异常分支未保留重试入口。
- 初版 RC.1 通过 16 组场景、47 次外层调用。真实来宾系统发现旧版排队删除公共卸载路径后，追加跨版本路径保护与同版重装检查。旧脚本覆盖了模拟的待删除文件。改为版本目录后，17 组场景、50 次外层调用全部通过。
- 没有在此测试中执行真实安装包、调用 UAC、注册或移除系统输入法。启动参数处理、重启时删文件、系统权限以及真实 TSF 返回值需在独立 Windows 虚拟机验收。取消提权发生在当前用户已停用后，可重跑同版本安装程序恢复。

| 故障注入 | Beta.12 原脚本 | RC.1 脚本 |
| --- | --- | --- |
| 同版重装时模型缺失 | 误报成功并调用启用 | 拒绝启用，提示卸旧再装 |
| 同版登记时写入 NoRepair 失败 | 注销并删除旧登记 | 返回失败，保留原登记 |
| 注销失败但 COM 路径已消失 | 报成功，移除重试工具 | 保留重试工具 |
| 注销报告成功但 COM 路径仍在 | 报失败，移除重试工具 | 保留重试工具 |
| 删除卸载登记失败 | 仍移除重试工具 | 保留重试工具 |

## 真实辅助程序校验

用已构建的公开运行目录，另留约 500 MiB。`--stable-dll` 可选，提供时应为稳定版源码构建的 DLL。

~~~powershell
python -X utf8 .\quality\rc1\installer\payload.py .\run D:\nk-check-files --stable-dll ..\stable\run\NineKeyTip.dll
~~~

[文件校验](payload.py)只复制[辅助程序](../../../installer/setup_actions.cpp)校验的 21 项公开资源及两个二进制文件，唯一调用参数为 `/check`。检查完整文件、模型及字表等长改动、关键文件缺失、空文件、错误 COM 类和还原后的结果。当前实现对模型和六份词表核验 SHA-256，其他资源主要检查存在性、文件属性及非空。此项不能证明所有资源内任意内容改变均可检出。

## 词库重置及恢复

[测试脚本](test-reset.ps1)先将重置脚本的个人目录定位替换成全新工作路径，只运行替换后的副本。默认运行合成目录测试，覆盖空档案、预演、组合锁忙、移动途中注入异常、成对备份和手工恢复。

~~~powershell
.\quality\rc1\installer\test-reset.ps1 -WorkDirectory D:\nk-check-reset
~~~

可选的真实数据库回放使用 [Beta.12 编译步骤](../../beta12/README.md#编译和回放)中分别链接 Beta.11 和 Beta.12 引擎的两个 `alias-test.exe`，以公开测试词“不紧不慢”核验跨版本读取、重置后冷态以及恢复后的简拼首选。示例假定 `$work`、`$a`、`$b` 来自该步骤。

~~~powershell
.\quality\rc1\installer\test-reset.ps1 -WorkDirectory D:\nk-check-db `
  -PreviousTool "$work\qa\a\alias-test.exe" -PreviousRuntime "$a\run" `
  -NewTool "$work\qa\b\alias-test.exe" -NewRuntime "$b\run"
~~~

实测 Beta.11 的偏好在 Beta.12 及 RC.1 两套运行资源中均可读取，重置后不再出现，手工还原后恢复。RC.1 与 Beta.12 的引擎源码及 Lua 一致，复测时使用同一份 Beta.12 探针，将 `-NewRuntime` 指向 RC.1 的独立部署目录。

实测学习信息保存在 `luna_pinyin.userdb`。双库成对回滚使用合成旧格式目录。真实数据库验证只针对测试词，无法代表其他年代的全部档案。

# Windows 编辑控件与 TSF 样例

在 x64 MSVC 开发者 PowerShell 中完成[项目构建](../../../README.md#实测与开发)及 `--deploy`。以下命令从仓库根目录执行，使用一个不存在的本地目录。若需测试另一份已部署的公开构建，请替换第二个参数。不要使用安装目录、已有用户档案或私人词库。

~~~powershell
$work = Join-Path $PWD "build\rc-apps-$([guid]::NewGuid())"
.\quality\rc1\apps\run-controls.cmd $work .\run --replay
if ($LASTEXITCODE) { throw "Windows control checks failed" }
~~~

省略 `--replay` 仅运行 61 项控件断言。完整回放将公开的 `shared` 和 `rime.dll` 复制到新目录，并重新部署到空白 `user`，需另留约 600 MiB。测试进程创建独立的非输入桌面，检查 `UOI_IO` 后才使用自建窗口，不切换桌面、不注册 TIP、不发送系统按键。用安全模式初始化测试线程的 TSF 服务，通过宿主适配器传入合成参数。若不可创建隔离桌面，测试会停止。

## 验收范围

- 系统 `EDIT` 控件验证光标、替换选区、英文接续、撤销、退格、CRLF 和 UTF-16 代理对。`RichEdit20W` 和 `RICHEDIT50W` 检查光标、失焦、密码、只读以及不走经典控件的直写路径。
- 微软 TSF 样例托管真实 `EDIT`，按实体小键盘 `6 4 4 8 6` 生成“你好”，分别以 `0` 确认或紧接主键盘英文键。初始 `abc`、长度限制 3 或 4 时，必须保留原文和全部 5 码，解除限制后重试一次即可。限制 5 时应允许完整写入，并按原规则将英文键交回应用。另测附带标点时整体拒写、重新确认，以及拒写后回车隔离与取消。
- 微软说明 [EM_REPLACESEL 没有可用的返回值](https://learn.microsoft.com/en-us/windows/win32/controls/em-replacesel)。Beta.12 在两种限长场景都曾错误清空组合。修复后先核对经典 Unicode 编辑框的容量、当前长度及选区，避免未写入或只写一部分却记录为成功。
- 完整回放在第二个进程中调用 `host.cpp` 的 `wWinMain`，使用原有 `--replay` 流程。请检查 `replay.log` 末尾 `REPLAY PASS` 和 `exit=0`。只在本地保留临时日志，避免将逐键轨迹提交仓库。

此处验证 Windows 控件及 TSF 编辑会话。系统安装、物理键盘分派、第三方应用、特殊子类自定义拒写和其他富文本引擎的限长行为仍需单独验收。

[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'

# Build from the same six-table distribution as the main scheme. Only the
# general lexicon is used here, not proper-name tables, profiles or test data.
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Text;
using System.Collections.Generic;
using System.Linq;
using System.Text.RegularExpressions;

public static class NineKeyTerms {
    // Two-character morphemes shared across computing disciplines. No word
    // or T9 overrides. The original Wanxiang weights decide within a code.
    const string Roots = @"
    编程 编译 代码 语法 算法 函数 变量 常量 参数 指针 数组 字符 字段 字节 类型 对象 接口
    继承 构造 枚举 模块 属性 组件 实例 封装 逻辑 异常 调试 脚本 正则 递归 迭代 闭包
    线程 进程 并发 异步 同步 队列 死锁 调度 执行 调用 中断 内核 缓存 内存 堆栈 地址
    处理 器件 芯片 硬件 显卡 磁盘 存储 驱动 固件 设备 电路 端口 总线 终端 键盘
    软件 程序 系统 电脑 计算 操作 文件 目录 路径 权限 启动 默认 配置 设置 环境
    数据 索引 事务 查询 视图 主键 约束 日志 备份 还原 读写 格式 编码 加密 解密 压缩
    网络 路由 通信 协议 链接 连接 网关 域名 网页 代理 请求 响应 服务 客户 浏览 访问
    密码 认证 登录 令牌 证书 验证 账号 用户 隐私 漏洞 防火 安全
    版本 仓库 提交 分支 合并 开源 部署 构建 发布 测试 依赖 安装 卸载 补丁 更新 升级
    界面 窗口 控件 按钮 菜单 工具 插件 编辑 输入 输出 解析 加载 渲染 图形 图像 视频
    音频 像素 动画 布局 页面 文本 光标 剪贴 字体 图标 屏幕 识别 交互
    智能 机器 神经 模型 训练 推理 向量 特征 语音 语言 学习 分析 搜索 引擎 检索";
    const string Phone = "22233344455566677778889999";
    static IEnumerable<string> Spellings(string spelling) {
        var parts = spelling.Split(' ').Select(s => new string(s.Select(c => Phone[c-'a']).ToArray())).ToArray();
        var initials = parts.Select(s => s.Substring(0, 1)).ToArray();
        yield return String.Concat(initials);
        for (int i = 1; i < parts.Length; ++i) {
            yield return String.Concat(parts.Take(i).Concat(initials.Skip(i)));
            yield return String.Concat(initials.Take(i).Concat(parts.Skip(i)));
        }
    }
    public static void Build(string source, string destination) {
        var roots = new HashSet<string>(Roots.Split((char[])null, StringSplitOptions.RemoveEmptyEntries),
                                        StringComparer.Ordinal);
        var rows = new List<KeyValuePair<int,string>>();
        var utf8 = new UTF8Encoding(false, true);
        foreach (string line in File.ReadLines(source, utf8)) {
            int n = line.IndexOf('\t');
            if (n < 3 || n > 6) continue;
            bool hit = false;
            for (int i = 1; i < n && !hit; i++) hit = roots.Contains(line.Substring(i-1, 2));
            if (!hit) continue;
            string[] fields = line.Split('\t');
            int weight;
            if (fields.Length != 3 || !Int32.TryParse(fields[2], out weight) ||
                !Regex.IsMatch(fields[0], @"^[\u3400-\u4dbf\u4e00-\u9fff]+$") ||
                !Regex.IsMatch(fields[1], @"^[a-z]+( [a-z]+)+$") || fields[1].Split(' ').Length != n) continue;
            rows.Add(new KeyValuePair<int,string>(weight, fields[0] + "\t" + fields[1]));
        }
        if (rows.Count == 0) throw new InvalidDataException("Empty Wanxiang term list.");
        rows.Sort((a,b) => a.Key == b.Key ? String.CompareOrdinal(a.Value,b.Value) : b.Key.CompareTo(a.Key));
        var codes = new Dictionary<string,List<string>>(StringComparer.Ordinal);
        foreach (var pair in rows) {
            var row = pair.Value.Split('\t');
            foreach (string code in Spellings(row[1])) {
                List<string> matches;
                if (!codes.TryGetValue(code, out matches)) codes.Add(code, matches = new List<string>());
                if (matches.Count < 3 && !matches.Contains(row[0])) matches.Add(row[0]);
            }
        }
        // Up to 512 buckets. Store relative UTF-8 byte offsets so a session
        // reads just one line rather than loading the entire table.
        var index = new List<string>();
        var buckets = new List<string>();
        int offset = 0;
        foreach (var group in codes.Keys.OrderBy(s => s, StringComparer.Ordinal).GroupBy(s => s.Substring(0,3))) {
            index.Add(group.Key + "=" + offset);
            var bucket = "\t" + String.Join("\t", group.Select(k => k + "=" + String.Join(" ",codes[k]))) + "\n";
            buckets.Add(bucket);
            offset += utf8.GetByteCount(bucket);
        }
        using (var output = new StreamWriter(destination, false, utf8)) {
            output.Write(String.Join("\t", index) + "\n");
            foreach (var bucket in buckets) output.Write(bucket);
        }
        Console.WriteLine("Wanxiang technical terms: {0}, codes: {1}", rows.Count, codes.Count);
    }
}
'@
[NineKeyTerms]::Build((Get-Item -LiteralPath $Source).FullName,
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination))

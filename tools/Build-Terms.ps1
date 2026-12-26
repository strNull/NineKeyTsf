[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Technical,
    [Parameter(Mandatory)][string]$Characters,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'

# Build from Wanxiang jichu + zi and THUOCL_IT. No user dictionary or test data.
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Text;
using System.Collections.Generic;
using System.Linq;
using System.Text.RegularExpressions;

public static class NineKeyTerms {
    // Two-character morphemes shared across computing disciplines. No word
    // or T9 overrides. Only admit phrases attested in one of the two lexicons.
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
    static readonly Encoding Utf8 = new UTF8Encoding(false, true);
    static readonly Regex Han = new Regex(@"^[\u3400-\u4dbf\u4e00-\u9fff]+$");
    static readonly Regex Pinyin = new Regex(@"^[a-z]+( [a-z]+)*$");

    class Reading {
        public string Pinyin;
        public int Weight, Singles, Parts;
        public bool Reliable = true;
    }

    // Pick the reading with the most evidence. Different tones of one
    // character collapse to the same spelling in the cleaned zi table.
    static void AddCharacters(string file, Dictionary<string,Reading> lexicon) {
        var rows = File.ReadLines(file, Utf8).Where(s => s.IndexOf('\t') == 1)
            .Select(s => s.Split('\t')).Where(f => f.Length == 3 && Han.IsMatch(f[0])
                && Pinyin.IsMatch(f[1]) && !f[1].Contains(" "));
        int count = 0;
        foreach (var group in rows.GroupBy(f => f[0])) {
            var variants = group.GroupBy(f => f[1])
                .Select(g => new Reading { Pinyin = g.Key, Weight = g.Sum(f => Int32.Parse(f[2])), Singles = 1 })
                .OrderByDescending(r => r.Weight).ThenBy(r => r.Pinyin, StringComparer.Ordinal).ToArray();
            var best = variants[0];
            // Keep uncertain readings for abbreviations only. Suppress full
            // expansions unless the fallback syllable dominates alternatives.
            best.Reliable = variants.Length == 1 || best.Weight >= 9L * variants.Skip(1).Sum(r => r.Weight);
            lexicon[group.Key] = best;
            ++count;
        }
        if (count == 0) throw new InvalidDataException("Empty Wanxiang character table.");
    }

    // Resolve a missing *attested* term, never generate arbitrary compounds.
    // Prefer known phrases over single characters, then fewer, longer pieces.
    static Reading Resolve(string word, Dictionary<string,Reading> lexicon) {
        var best = new Reading[word.Length + 1];
        best[word.Length] = new Reading();
        for (int i = word.Length - 1; i >= 0; --i) {
            for (int end = word.Length; end > i; --end) {
                var tail = best[end];
                Reading head;
                if (tail == null || !lexicon.TryGetValue(word.Substring(i, end-i), out head)) continue;
                var path = new Reading {
                    Pinyin = head.Pinyin + (end == word.Length ? "" : " " + tail.Pinyin),
                    Singles = head.Singles + tail.Singles, Parts = 1 + tail.Parts,
                    Reliable = head.Reliable && tail.Reliable
                };
                var prev = best[i];
                if (prev == null || path.Singles < prev.Singles ||
                    (path.Singles == prev.Singles && path.Parts < prev.Parts)) best[i] = path;
                else if (path.Singles == prev.Singles && path.Parts == prev.Parts &&
                         path.Pinyin != prev.Pinyin) prev.Reliable = false;
            }
        }
        return best[0];
    }

    static IEnumerable<string> Spellings(string[] parts) {
        var initials = parts.Select(s => s.Substring(0, 1)).ToArray();
        yield return String.Concat(initials);
        for (int i = 1; i < parts.Length; ++i) {
            yield return String.Concat(parts.Take(i).Concat(initials.Skip(i)));
            yield return String.Concat(initials.Take(i).Concat(parts.Skip(i)));
        }
    }
    static void Add(Dictionary<string,List<string>> codes, string code, string token) {
        List<string> matches;
        if (!codes.TryGetValue(code, out matches)) codes.Add(code, matches = new List<string>());
        if (matches.Count < 16 && !matches.Contains(token)) matches.Add(token);
    }

    public static void Build(string source, string technical, string characters, string destination) {
        var domain = new Dictionary<string,int>(StringComparer.Ordinal);
        var segments = new HashSet<string>(StringComparer.Ordinal);
        var fragments = new HashSet<string>(StringComparer.Ordinal);
        foreach (string line in File.ReadLines(technical, Utf8)) {
            var fields = line.Split('\t');
            string word = fields[0].Trim();
            if (word.Length < 2 || word.Length > 6 || !Han.IsMatch(word)) continue;
            segments.Add(word);
            if (word.Length < 3) continue;
            if (fields.Length != 2) throw new InvalidDataException("Invalid THUOCL record.");
            int prior;
            domain.TryGetValue(word, out prior);
            domain[word] = Math.Max(prior, Int32.Parse(fields[1].Trim()));
            for (int i = 0; i < word.Length; ++i)
                for (int j = i+2; j <= word.Length; ++j) fragments.Add(word.Substring(i,j-i));
        }
        if (domain.Count == 0) throw new InvalidDataException("Empty THUOCL term list.");
        var roots = new HashSet<string>(Roots.Split((char[])null, StringSplitOptions.RemoveEmptyEntries),
                                        StringComparer.Ordinal);
        segments.UnionWith(roots);
        var lexicon = new Dictionary<string,Reading>(StringComparer.Ordinal);
        var terms = new HashSet<string>(domain.Keys, StringComparer.Ordinal);
        // Public three-character contexts only. Repeated words, weights
        // and alternative pronunciations must not multiply the evidence.
        var triples = new Dictionary<char, HashSet<string>>();
        foreach (string line in File.ReadLines(source, Utf8)) {
            int n = line.IndexOf('\t');
            if (n >= 3 && Han.IsMatch(line.Substring(0, n))) {
                for (int i = 0; i + 2 < n; ++i) {
                    HashSet<string> tails;
                    if (!triples.TryGetValue(line[i], out tails))
                        triples.Add(line[i], tails = new HashSet<string>(StringComparer.Ordinal));
                    tails.Add(line.Substring(i + 1, 2));
                }
            }
            if (n < 2 || n > 6) continue;
            var word = line.Substring(0,n);
            bool hit = false;
            if (n >= 3) for (int i = 1; i < n && !hit; i++) hit = roots.Contains(word.Substring(i-1, 2));
            if (!hit && !fragments.Contains(word)) continue;
            string[] fields = line.Split('\t');
            if (!Han.IsMatch(word) || !Pinyin.IsMatch(fields[1]) || fields[1].Split(' ').Length != n) continue;
            int weight = fields.Length == 2 ? 0 : Int32.Parse(fields[2]);
            Reading prior;
            if (!lexicon.TryGetValue(word, out prior) || weight > prior.Weight)
                lexicon[word] = new Reading { Pinyin = fields[1], Weight = weight };
            if (hit) terms.Add(word);
        }
        if (lexicon.Count == 0) throw new InvalidDataException("Empty Wanxiang term list.");
        AddCharacters(characters, lexicon);
        var codes = new Dictionary<string,List<string>>(StringComparer.Ordinal);
        var derived = new Dictionary<string,Reading>(StringComparer.Ordinal);
        int full = 0;
        foreach (string word in domain.Keys.OrderByDescending(w => domain[w]).ThenBy(w => w, StringComparer.Ordinal)) {
            if (lexicon.ContainsKey(word)) continue;
            var reading = Resolve(word, lexicon);
            if (reading == null) { terms.Remove(word); continue; }
            // F goes in first. Require at least one known phrase and never
            // feed inferred readings back into segmentation of longer words.
            if (reading.Reliable && reading.Singles < word.Length) {
                var code = new string(reading.Pinyin.Where(c => c != ' ').Select(c => Phone[c-'a']).ToArray());
                Add(codes, code, "F" + word + ":" + reading.Pinyin.Replace(' ', '\''));
                ++full;
            }
            derived[word] = reading;
        }
        foreach (var item in derived) lexicon.Add(item.Key, item.Value);
        // Mix two independently normalized frequency distributions. A rare
        // domain hit need not outrank a familiar general term on the same key.
        long nativeTotal = terms.Sum(w => (long)lexicon[w].Weight);
        long domainTotal = domain.Values.Sum(n => (long)n);
        foreach (string word in terms.OrderByDescending(w =>
                     lexicon[w].Weight * domainTotal + (domain.ContainsKey(w) ? domain[w] : 0) * nativeTotal)
                   .ThenBy(w => w, StringComparer.Ordinal)) {
            var parts = lexicon[word].Pinyin.Split(' ')
                .Select(s => new string(s.Select(c => Phone[c-'a']).ToArray())).ToArray();
            var token = (domain.ContainsKey(word) ? "C" : "W") + word;
            int fullLength = parts.Sum(s => s.Length);
            foreach (var code in Spellings(parts))
                if (code.Length < fullLength) Add(codes, code, token);
        }
        // Up to 512 numeric buckets. Store relative UTF-8 byte offsets so a session
        // reads just one line rather than loading the entire table.
        var index = new List<string>();
        var buckets = new List<string>();
        int offset = 0;
        foreach (var group in codes.Keys.OrderBy(s => s, StringComparer.Ordinal).GroupBy(s => s.Substring(0,3))) {
            index.Add(group.Key + "=" + offset);
            var bucket = "\t" + String.Join("\t", group.Select(k => k + "=" + String.Join(" ",codes[k]))) + "\n";
            buckets.Add(bucket);
            offset += Utf8.GetByteCount(bucket);
        }
        // Separate keys share the existing offset table and file handle.
        // Space delimiters allow exact, allocation-free membership checks.
        foreach (var group in triples.OrderBy(p => p.Key)) {
            string key = "~" + group.Key;
            index.Add(key + "=" + offset);
            string bucket = key + "= " + String.Join(" ", group.Value.OrderBy(x => x, StringComparer.Ordinal)) + " \n";
            buckets.Add(bucket);
            offset += Utf8.GetByteCount(bucket);
        }
        // Exact multi-character segments for scoring only. Append after all
        // legacy rows so both the existing data and its offsets stay intact.
        index.Add("@=" + offset);
        buckets.Add("@= " + String.Join(" ", segments.OrderBy(w => w, StringComparer.Ordinal)) + " \n");
        using (var output = new StreamWriter(destination, false, Utf8)) {
            output.Write(String.Join("\t", index) + "\n");
            foreach (var bucket in buckets) output.Write(bucket);
        }
        Console.WriteLine("Terms: {0}, THUOCL: {1}, inferred: {2}, full: {3}, codes: {4}",
                          terms.Count, domain.Count, derived.Count, full, codes.Count);
    }
}
'@
[NineKeyTerms]::Build((Get-Item -LiteralPath $Source).FullName,
    (Get-Item -LiteralPath $Technical).FullName,
    (Get-Item -LiteralPath $Characters).FullName,
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination))

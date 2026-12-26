// Console worker for perf3.py. Only fixed, synthetic text, no user data.
#include "rime_engine.h"
#include <psapi.h>
#include <chrono>
#include <cstdio>

namespace {
using Clock = std::chrono::steady_clock;

long long Micros(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration_cast<std::chrono::microseconds>(b - a).count();
}

// Each item has full, initial and mixed (first two syllables full) spellings.
struct Fixture { const wchar_t* text; const char* spelling; };
constexpr Fixture fixtures[] = {
    {L"不紧不慢", "bu jin bu man"}, {L"数据库", "shu ju ku"},
    {L"操作系统", "cao zuo xi tong"}, {L"源代码", "yuan dai ma"},
    {L"软件工程", "ruan jian gong cheng"}, {L"数据类型", "shu ju lei xing"},
    {L"文件系统", "wen jian xi tong"}, {L"命名空间", "ming ming kong jian"},
    {L"编程语言", "bian cheng yu yan"}, {L"智能手机", "zhi neng shou ji"},
};

std::string Code(const char* spelling, size_t fullSyllables) {
    std::string digits;
    size_t n = 0;
    bool first = true;
    for (auto p = spelling; *p; ++p) {
        if (*p == ' ') { ++n; first = true; continue; }
        if (first || n < fullSyllables) digits += "22233344455566677778889999"[*p - 'a'];
        first = false;
    }
    return digits;
}

bool Probe(RimeEngine& engine, const Fixture& fixture, size_t fullSyllables,
           long long init, bool train) {
    const bool full = fullSyllables > 2;
    const auto code = Code(fixture.spelling, fullSyllables);
    Candidates page;
    long long keys[4] = {}, menus[4] = {};
    const auto begin = Clock::now();
    for (size_t i = 0; i < code.size(); ++i) {
        const auto a = Clock::now();
        if (!engine.Key(code[i])) return false;
        const auto b = Clock::now();
        engine.LoadCandidates(page);
        if (page.codeCount) engine.LoadReadings(false);
        const auto c = Clock::now();
        const auto slot = i < 3 ? i : 3;
        keys[slot] += Micros(a, b);
        menus[slot] += Micros(b, c);
    }
    const auto shown = Clock::now();
    if (page.items.empty() || page.codeCount != code.size()) return false;
    PROCESS_MEMORY_COUNTERS_EX mem = {};
    mem.cb = sizeof(mem);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem), mem.cb))
        return false;
    // Keep spelling, write path and word identical across versions. Abort if
    // a default changes rather than timing a different commit or skipping it.
    if (full && (page.highlighted != 0 || page.items.front() != fixture.text)) return false;
    const auto start = Clock::now();
    if (full) {
        size_t writes = 0;
        if (!engine.Confirm(0, train, [&](const std::wstring& text) {
            return ++writes == 1 && text == fixture.text;
        }) || writes != 1) return false;
    } else {
        engine.Clear();
    }
    const auto end = Clock::now();
    engine.LoadCandidates(page);
    if (page.codeCount || !page.items.empty()) return false;
    printf("%s\t%zu\t%lld", full ? "full" : fullSyllables ? "mixed" : "initial", code.size(), init);
    for (size_t i = 0; i < 4; ++i) printf("\t%lld\t%lld", keys[i], menus[i]);
    printf("\t%lld\t%lld\t%zu\t%zu\t%zu\n", Micros(begin, shown), Micros(start, end),
           mem.WorkingSetSize, mem.PeakWorkingSetSize, mem.PrivateUsage);
    return true;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    const bool train = wcscmp(argv[2], L"train") == 0;
    if (!train && wcscmp(argv[2], L"measure")) return 2;
    wchar_t cwd[MAX_PATH] = {};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    RimeEngine engine;
    const auto t0 = Clock::now();
    if (!engine.StartPrepared(argv[1], std::wstring(cwd) + L"\\perf-profile", true)) return 3;
    const auto init = Micros(t0, Clock::now());
    puts("mode\tkeys\tinit_us\tkey1_us\tmenu1_us\tkey2_us\tmenu2_us\tkey3_us\tmenu3_us"
         "\trest_us\tmenu_rest_us\tdecode_us\tfinish_us\tws_bytes\tpeak_ws_bytes\tprivate_bytes");
    for (size_t i = 0; i < ARRAYSIZE(fixtures); ++i) {
        for (size_t nFull : {6u, 0u, 2u}) {
            if (train && !nFull) break;
            if (!Probe(engine, fixtures[i], nFull, init, train)) {
                fprintf(stderr, "Probe failed: fixture %zu, full syllables %zu\n", i, nFull);
                return 4;
            }
        }
    }
    return 0;
}

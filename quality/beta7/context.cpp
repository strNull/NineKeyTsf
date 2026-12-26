// Disposable synthetic profiles only. No TSF registration or document access.
#include "rime_engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <sstream>
#include <psapi.h>

namespace {
struct Turn {
    std::wstring code, word;
};

struct Result {
    size_t rank = 0;
    long long micros = 0;
    std::wstring page;
    bool written = false;
};

bool enter(RimeEngine& engine, const Turn& turn, const std::wstring& left,
           Result& result, std::wstring* carry = nullptr) {
    engine.Clear();
    Candidates menu;
    const auto start = std::chrono::steady_clock::now();
    for (size_t i = 0; i < turn.code.size(); ++i) {
        if (!(i ? engine.Key(turn.code[i]) : engine.Key(turn.code[i], left))) return false;
        engine.LoadCandidates(menu);
        if (menu.codeCount != i + 1) return false;
        if (!menu.items.empty() || !menu.initialLetters.empty()) engine.LoadReadings(false);
    }
    result.micros = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    if (menu.highlighted || menu.page) return false;
    for (const auto& word : menu.items) result.page += word + L"|";
    for (size_t page = 0; page < 64 / kCandidatePageSize; ++page) {
        if (page) {
            if (menu.lastPage || !engine.GoToPage(page)) break;
            engine.LoadCandidates(menu);
            if (menu.page != page) return false;
        }
        const auto found = std::find(menu.items.begin(), menu.items.end(), turn.word);
        if (found == menu.items.end()) continue;
        const auto index = static_cast<size_t>(found - menu.items.begin());
        result.rank = page * kCandidatePageSize + index + 1;
        if (page && !carry) return true;
        engine.Highlight(index);
        size_t writes = 0;
        result.written = engine.Confirm(index, carry != nullptr,
            [&](const std::wstring& text) { return ++writes == 1 && text == turn.word; }, carry);
        engine.LoadCandidates(menu);
        return result.written && writes == 1 && !menu.codeCount && menu.items.empty() &&
               menu.preedit.empty() && (!carry || *carry == turn.word);
    }
    return true;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    wchar_t cwd[MAX_PATH] = {};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(argv[1], std::wstring(cwd) + L"\\profile", true)) return 3;
    FILE *in = nullptr, *out = nullptr;
    if (_wfopen_s(&in, L"queries.tsv", L"r, ccs=UTF-8") || !in ||
        _wfopen_s(&out, L"results.tsv", L"wx, ccs=UTF-8") || !out) return 4;
    wchar_t line[256];
    while (fgetws(line, ARRAYSIZE(line), in)) {
        Turn prev, current;
        std::wistringstream fields(line);
        if (!(fields >> prev.code >> prev.word >> current.code >> current.word)) return 5;
        Result first, second;
        std::wstring left;
        if (prev.code != L"-") {
            if (!enter(engine, prev, L"", first, &left)) return 6;
        } else if (prev.word != L"-") {
            left = prev.word;
        }
        // If the first target is missing, record it and still measure the
        // second without context. Never silently drop a failed chain.
        if (!enter(engine, current, left, second)) return 7;
        PROCESS_MEMORY_COUNTERS_EX mem = {};
        if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),
                                  sizeof(mem))) return 8;
        if (fwprintf(out, L"%zu\t%zu\t%d\t%lld\t%zu\t%zu\t%ls\n", first.rank, second.rank,
                     second.written, second.micros, mem.PeakWorkingSetSize, mem.PrivateUsage,
                     second.page.c_str()) < 0) return 9;
    }
    return ferror(in) || fclose(in) || fclose(out) ? 10 : 0;
}

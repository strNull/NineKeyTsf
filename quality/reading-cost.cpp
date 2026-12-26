// Engine replay for reading-cost.py. The target guides only simulated user
// actions. No target text or expected spelling is passed to the decoder.
#include "rime_engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>

namespace {
using Clock = std::chrono::steady_clock;
struct Result {
    size_t first = 0, final = 0, visits = 0, switches = 0, arrows = 0, locks = 0;
    long long firstBrowseUs = 0;
    bool fullReading = false, written = false;
};

size_t Rank(const Candidates& page, const std::wstring& word) {
    const auto it = std::find(page.items.begin(), page.items.end(), word);
    return it == page.items.end() ? 0 : 1 + (it - page.items.begin());
}

bool TryTarget(RimeEngine& engine, const std::wstring& digits, const std::string& spelling,
               const std::wstring& word, bool learn, bool legacy, Result& out) {
    engine.Clear();
    Candidates page;
    for (const auto ch : digits) {
        if (!engine.Key(ch)) return false;
        engine.LoadCandidates(page);
        engine.LoadReadings(false);
    }
    out.first = Rank(page, word);
    size_t locked = 0;
    while (!Rank(page, word) && locked < spelling.size()) {
        auto normal = engine.LoadReadings(false);
        const auto start = Clock::now();
        auto options = engine.LoadReadings(true);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start);
        if (out.visits++ == 0) out.firstBrowseUs = us.count();
        // EnterReadings preserves the previous choice. Older builds cannot
        // expand an empty first page.
        if (legacy && normal.empty()) break;
        size_t from = 0, best = options.size(), longest = locked;
        for (size_t i = 0; i < options.size(); ++i) {
            const auto& p = options[i].spelling;
            if (!normal.empty() && p == normal.front().spelling) from = i;
            if (p.size() <= longest || p.size() > spelling.size()) continue;
            if (spelling.compare(0, p.size(), p) == 0 &&
                (p.size() == spelling.size() || spelling[p.size()] == ' ')) {
                longest = p.size();
                best = i;
            }
        }
        if (best == options.size()) break;
        // PgUp/PgDn move a reading at a time. Also count the equivalent
        // numpad-only path through individual letters from the current caret.
        size_t caret = normal.empty() ? std::min(digits.size(), options[from].CodeEnd())
                                     : normal.front().CodeEnd();
        for (size_t i = from; i != best;) {
            ++out.switches;
            out.arrows += 1 + (i < best ? options[i].CodeEnd() - caret : caret - options[i].codeOffset);
            i = i < best ? i + 1 : i - 1;
            caret = from < best ? options[i].codeOffset : options[i].CodeEnd();
            if (!engine.PreviewReading(options[i])) return false;
        }
        if (!engine.ConstrainReading(options[best])) return false;
        ++out.locks;
        locked = longest;
        out.fullReading = locked == spelling.size();
        engine.LoadCandidates(page);
    }
    out.final = Rank(page, word);
    if (!out.final) return true;
    size_t calls = 0;
    out.written = engine.Confirm(out.final - 1, learn, [&](const std::wstring& text) {
        return ++calls == 1 && text == word;
    });
    engine.LoadCandidates(page);
    return out.written && calls == 1 && !page.codeCount && page.items.empty() && page.preedit.empty();
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 && (argc != 4 || wcscmp(argv[3], L"--legacy"))) return 2;
    const bool train = wcscmp(argv[2], L"train") == 0;
    if (!train && wcscmp(argv[2], L"measure")) return 2;
    wchar_t cwd[MAX_PATH] = {};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    FILE* input = nullptr;
    if (_wfopen_s(&input, L"queries.tsv", L"r, ccs=UTF-8") || !input) return 2;
    const std::unique_ptr<FILE, decltype(&fclose)> closeInput(input, &fclose);
    RimeEngine engine;
    if (!engine.StartPrepared(argv[1], std::wstring(cwd) + L"\\paired-profile", true)) return 3;
    wchar_t line[1024];
    while (fgetws(line, ARRAYSIZE(line), input)) {
        const std::wstring row(line, wcscspn(line, L"\r\n"));
        const auto a = row.find(L'\t'), b = row.rfind(L'\t');
        if (a == 0 || b == std::wstring::npos || b <= a + 1 || b + 1 >= row.size() ||
            row.find_first_not_of(L"23456789") != a) return 4;
        std::string spelling;
        for (auto ch : row.substr(a + 1, b - a - 1)) {
            if (ch != ' ' && (ch < 'a' || ch > 'z')) return 4;
            spelling += static_cast<char>(ch);
        }
        Result r;
        const bool ok = TryTarget(engine, row.substr(0, a), spelling, row.substr(b + 1), train, argc == 4, r);
        printf("%zu\t%zu\t%zu\t%zu\t%zu\t%zu\t%lld\t%d\t%d\t%d\n",
               r.first, r.final, r.visits, r.switches, r.arrows, r.locks, r.firstBrowseUs,
               r.fullReading, r.written, !ok);
    }
    return ferror(input) ? 4 : 0;
}

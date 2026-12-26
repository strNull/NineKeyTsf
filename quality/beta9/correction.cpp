// Synthetic first-page choices only. Run via correction.py in a disposable cwd.
#include "rime_engine.h"
#include <algorithm>
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    if (argc != 8) return 2;
    const std::wstring code = argv[2], leftA = argv[3], wordA = argv[4];
    const std::wstring leftB = argv[5], wordB = argv[6], action = argv[7];
    if (action != L"probe" && action != L"private" &&
        action != L"learn" && action != L"reverse") return 2;
    wchar_t cwd[MAX_PATH] = {};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(argv[1], std::wstring(cwd) + L"\\profile", true)) return 3;

    Candidates page;
    const auto type = [&](const std::wstring& left) {
        engine.Clear();
        for (size_t i = 0; i < code.size(); ++i) {
            if (!(i ? engine.Key(code[i]) : engine.Key(code[i], left))) return false;
            engine.LoadCandidates(page);
            if (page.codeCount != i + 1) return false;
            if (!page.items.empty() || !page.initialLetters.empty()) engine.LoadReadings(false);
        }
        return !page.page && !page.highlighted && !page.items.empty();
    };
    const auto rank = [&](const std::wstring& text) -> size_t {
        auto it = std::find(page.items.begin(), page.items.end(), text);
        return it == page.items.end() ? 0 : 1 + static_cast<size_t>(it - page.items.begin());
    };
    if (action != L"probe") {
        const bool learn = action != L"private";
        if (!type(leftB)) return 4;
        if (action != L"reverse" && rank(wordB) != 1) return 5;
        const auto& chosen = action == L"reverse" ? wordB : wordA;
        const auto pos = rank(chosen);
        if (!pos) return 6;
        engine.Highlight(pos - 1);
        size_t writes = 0;
        std::wstring carry;
        if (!engine.Confirm(pos - 1, learn, [&](const std::wstring& text) {
            return ++writes == 1 && text == chosen;
        }, &carry) || writes != 1 || (learn ? carry != chosen : !carry.empty())) return 7;
    }
    // First repeat the misleading hint; the other probes do not confirm.
    for (const auto& left : {leftB, leftA, std::wstring{}}) {
        if (!type(left)) return 8;
        std::printf("%zu %zu\n", rank(wordA), rank(wordB));
    }
    return 0;
}

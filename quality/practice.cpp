// Engine-level replay, not TSF injection. See NineKeyTip::Navigate and
// NineKeyTip::Refresh. practice.py provides only synthetic first-page tasks.
#include "rime_engine.h"
#include <algorithm>
#include <cstdio>
#include <memory>

namespace {
struct Result {
    size_t rank = 0, digits = 0, down = 0, right = 0;
    size_t complete = 0, prefix = 0;
    bool confirm = false, accepted = false;
};

bool replay(RimeEngine& engine, bool learn, const std::wstring& code,
            const std::wstring& target, Result& result) {
    engine.Clear();
    Candidates menu;
    for (wchar_t digit : code) {
        ++result.digits;
        if (!engine.Key(digit)) return false;
        engine.LoadCandidates(menu);
        if (!menu.items.empty() || !menu.initialLetters.empty()) {
            const auto readings = engine.LoadReadings(false);
            if (result.digits == code.size()) {
                for (const auto& reading : readings) {
                    if (reading.CodeEnd() == code.size()) ++result.complete;
                    else if (reading.CodeEnd() < code.size()) ++result.prefix;
                }
            }
        }
    }
    if (menu.page || menu.highlighted || menu.items.size() > kCandidatePageSize) return false;
    const auto found = std::find(menu.items.begin(), menu.items.end(), target);
    if (found == menu.items.end()) return true; // Incomplete. No speculative confirmation.
    const size_t index = found - menu.items.begin();
    result.rank = index + 1;

    const auto original = menu.items;
    auto move = [&](size_t next) {
        if (next >= original.size()) return false;
        engine.Highlight(next);
        engine.LoadCandidates(menu);
        return !menu.page && menu.items == original && menu.highlighted == next;
    };
    if (index >= kCandidateColumns) {
        ++result.down; // +
        if (!move(kCandidateColumns)) return false;
    }
    while (menu.highlighted < index) {
        ++result.right; // *
        if (!move(menu.highlighted + 1)) return false;
    }
    if (menu.highlighted != index || menu.items[index] != target) return false;

    result.confirm = true; // numpad 0
    size_t writes = 0;
    bool exact = false;
    const bool committed = engine.Confirm(menu.highlighted, learn, [&](const std::wstring& text) {
        exact = ++writes == 1 && text == target;
        return exact;
    });
    engine.LoadCandidates(menu);
    result.accepted = committed && exact && !menu.codeCount && menu.preedit.empty() && menu.items.empty();
    return result.accepted;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    const bool learn = wcscmp(argv[2], L"train") == 0;
    const bool inspect = wcscmp(argv[2], L"readings") == 0;
    if (!learn && !inspect && wcscmp(argv[2], L"measure")) return 2;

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
        const auto sep = row.find(L'\t');
        if (!sep || sep == std::wstring::npos || sep + 1 == row.size() ||
            row.find_first_not_of(L"23456789") != sep) return 4;
        Result item;
        const bool ok = replay(engine, learn, row.substr(0, sep), row.substr(sep + 1), item);
        printf("%zu\t%zu\t%zu\t%zu\t%d\t%d\t%d", item.rank, item.digits, item.down,
               item.right, item.confirm, item.accepted, !ok);
        if (inspect) printf("\t%zu\t%zu", item.complete, item.prefix);
        putchar('\n');
    }
    return ferror(input) ? 4 : 0;
}

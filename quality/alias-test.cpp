// Build against the engine under test. check-alias.py supplies a fresh profile.
#include "rime_engine.h"
#include <algorithm>
#include <cstdio>

namespace {
// bu jin bu man. Rime phone codes, not the physical numpad labels.
constexpr wchar_t word[] = L"不紧不慢";
constexpr wchar_t custom[] = L"固定短语";
constexpr wchar_t sameCodeWord[] = L"阿兰";
constexpr char full[] = "2854628626";
constexpr const char* shortcuts[] = {"2526", "28526", "2854626"};

#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); return false; } } while (false)

Candidates menu(RimeEngine& engine) {
    Candidates page;
    engine.LoadCandidates(page);
    return page;
}

bool type(RimeEngine& engine, const char* code) {
    engine.Clear();
    for (; *code; ++code) if (!engine.Key(*code)) return false;
    const auto page = menu(engine);
    return !page.items.empty() && !page.page && !page.highlighted;
}

bool commitFirst(RimeEngine& engine, const wchar_t* expected, const std::wstring& action) {
    const auto before = menu(engine);
    CHECK(!before.items.empty() && before.items.front() == expected);
    size_t writes = 0;
    std::wstring actual;
    bool reentered = false;
    const bool ok = engine.Confirm(0, action != L"private", [&](const std::wstring& text) {
        ++writes;
        actual = text;
        if (action == L"interrupt") reentered = type(engine, "64");
        return action != L"reject";
    });
    CHECK(writes == 1 && actual == expected && ok == (action != L"reject"));
    const auto after = menu(engine);
    if (action == L"reject") {
        CHECK(before.items == after.items && before.preedit == after.preedit &&
              before.codeCount == after.codeCount && before.highlighted == after.highlighted);
    } else if (action == L"interrupt") {
        CHECK(reentered && after.codeCount == 2 && !after.items.empty());
    } else {
        CHECK(!after.codeCount && after.preedit.empty() && after.items.empty());
    }
    return true;
}

bool choose(RimeEngine& engine, const wchar_t* expected, bool accept) {
    const auto page = menu(engine);
    const auto item = std::find(page.items.begin(), page.items.end(), expected);
    CHECK(item != page.items.end());
    size_t writes = 0;
    const bool ok = engine.Confirm(item - page.items.begin(), true, [&](const std::wstring& text) {
        return ++writes == 1 && text == expected && accept;
    });
    CHECK(writes == 1 && ok == accept);
    if (accept) CHECK(!menu(engine).codeCount);
    else CHECK(menu(engine).items == page.items);
    return true;
}

bool verifyShortcuts(RimeEngine& engine, bool learned) {
    for (const auto code : shortcuts) {
        CHECK(type(engine, code));
        const auto page = menu(engine);
        const auto count = std::count(page.items.begin(), page.items.end(), word);
        printf("%s first=%d count-on-page=%td\n", code, page.items.front() == word, count);
        if (learned) {
            CHECK(count == 1);
            if (code == shortcuts[0]) CHECK(page.items.front() == sameCodeWord);
        } else {
            CHECK(count == 0);
        }
    }
    return true;
}

bool verifyReading(RimeEngine& engine, const wchar_t* expected) {
    // The same digits also spell "a lan". An explicit reading overrides both
    // the inferred abbreviation and any user-defined exact shortcut.
    const PinyinReading reading{L"a lan", "a lan", 0};
    CHECK(type(engine, shortcuts[0]));
    CHECK(menu(engine).items.front() == expected);
    CHECK(engine.PreviewReading(reading));
    const auto preview = menu(engine);
    CHECK(!preview.items.empty());
    for (const auto& item : preview.items) CHECK(item != word && item != custom);
    engine.CancelReadingPreview();
    CHECK(commitFirst(engine, expected, L"private"));
    CHECK(type(engine, shortcuts[0]) && engine.ConstrainReading(reading));
    CHECK(menu(engine).items == preview.items);
    return true;
}

bool test(RimeEngine& engine, const std::wstring& action) {
    if (action == L"cold") return verifyShortcuts(engine, false);
    if (action == L"learned") {
        CHECK(verifyShortcuts(engine, true));
        CHECK(type(engine, shortcuts[0]));
        return choose(engine, word, false);
    }
    if (action == L"select") {
        CHECK(type(engine, shortcuts[0]) && menu(engine).items.front() == sameCodeWord);
        return choose(engine, word, true);
    }
    if (action == L"private_short" || action == L"rejected_short" || action == L"reenter_short") {
        CHECK(type(engine, shortcuts[0]));
        const auto before = menu(engine);
        CHECK(before.items.front() == sameCodeWord);
        const auto item = std::find(before.items.begin(), before.items.end(), word);
        CHECK(item != before.items.end());
        size_t writes = 0;
        bool reentered = false, exact = false;
        const bool ok = engine.Confirm(item - before.items.begin(), action != L"private_short",
            [&](const std::wstring& text) {
                ++writes;
                exact = text == word;
                if (action == L"reenter_short") reentered = type(engine, "64");
                return action != L"rejected_short";
            });
        CHECK(writes == 1 && exact && ok == (action != L"rejected_short"));
        if (action == L"reenter_short") CHECK(reentered && menu(engine).codeCount == 2);
        if (action == L"rejected_short") CHECK(menu(engine).items == before.items);
        return true;
    }
    if (action == L"explicit") return verifyReading(engine, word);
    if (action == L"correct_locked") {
        CHECK(type(engine, shortcuts[0]) && menu(engine).items.front() == word);
        CHECK(engine.ConstrainReading({L"a lan", "a lan", 0}));
        return choose(engine, sameCodeWord, true);
    }
    if (action == L"correct") {
        CHECK(type(engine, shortcuts[0]));
        const auto page = menu(engine);
        CHECK(page.items.front() == word);
        return choose(engine, sameCodeWord, true);
    }
    if (action == L"corrected") {
        CHECK(type(engine, shortcuts[0]));
        CHECK(commitFirst(engine, sameCodeWord, L"private"));
        // A correction is local to the competing code.
        return verifyShortcuts(engine,true);
    }
    if (action == L"custom") return verifyReading(engine, custom);
    CHECK(action == L"train" || action == L"private" || action == L"reject" || action == L"interrupt");
    CHECK(verifyShortcuts(engine, false));
    for (int i = 0; i < 3; ++i) {
        CHECK(type(engine, full));
        CHECK(commitFirst(engine, word, action));
    }
    // Check for transient leakage as well as persistent changes after restart.
    return action == L"train" || verifyShortcuts(engine, false);
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    wchar_t cwd[MAX_PATH] = {};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(argv[1], std::wstring(cwd) + L"\\profile", true)) return 3;
    return test(engine, argv[2]) ? 0 : 1;
}

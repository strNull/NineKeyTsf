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

bool commitAt(RimeEngine& engine, const wchar_t* expected, const std::wstring& action, size_t index = 0) {
    const auto before = menu(engine);
    CHECK(index < before.items.size() && before.items[index] == expected);
    size_t writes = 0;
    std::wstring actual;
    bool reentered = false;
    const bool ok = engine.Confirm(index, action != L"private", [&](const std::wstring& text) {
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
    CHECK(commitAt(engine, expected, L"private"));
    CHECK(type(engine, shortcuts[0]) && engine.ConstrainReading(reading));
    CHECK(menu(engine).items == preview.items);
    return true;
}

// This sentence was absent from the first 64 items on Beta.4. Its spelling
// must survive the application's private replay and the next process.
bool supplement(RimeEngine& engine, const std::wstring& action) {
    const wchar_t target[] = L"线程隔离";
    const char* codes[] = {"9426243644354", "9245", "94262436445"};
    if (action == L"learned") {
        for (auto code : codes) {
            CHECK(type(engine, code));
            CHECK(commitAt(engine, target, L"private"));
        }
        return true;
    }
    CHECK(type(engine, codes[0]));
    const auto page = menu(engine);
    const auto it = std::find(page.items.begin(), page.items.end(), target);
    CHECK(it != page.items.end() && it != page.items.begin());
    CHECK(std::count(page.items.begin(), page.items.end(), target) == 1);
    if (action == L"cold") {
        for (size_t i = 1; i < ARRAYSIZE(codes); ++i) {
            CHECK(type(engine, codes[i]));
            CHECK(menu(engine).items.front() != target);
        }
        return true;
    }
    CHECK(action == L"reject" || action == L"private" || action == L"interrupt" || action == L"train");
    const size_t index = it - page.items.begin();
    engine.Highlight(index);
    CHECK(menu(engine).highlighted == index);
    return commitAt(engine, target, action, index);
}

// Both full readings share a code. A correction must beat the public
// context on restart, even when it restores the former default.
bool rerank(RimeEngine& engine, const std::wstring& action) {
    CHECK(type(engine, "34265438924"));
    const auto page = menu(engine);
    if (action == L"corrected" || action == L"legacy")
        return commitAt(engine, L"电机负载", L"private");
    if (action == L"learned") return commitAt(engine, L"电力负载", L"private");
    CHECK(page.items.size() >= 2 && page.items[0] == L"电力负载" && page.items[1] == L"电机负载");
    if (action == L"train") return commitAt(engine, L"电力负载", action);
    if (action != L"cold") {
        CHECK(action == L"correct" || action == L"reject" || action == L"private" || action == L"interrupt");
        engine.Highlight(1);
        CHECK(menu(engine).highlighted == 1);
        return commitAt(engine, L"电机负载", action == L"correct" ? L"train" : action, 1);
    }
    CHECK(type(engine, "963392674463") && menu(engine).items.front() == L"我的钥匙呢");
    CHECK(type(engine, "9246243264636568") && menu(engine).items.front() == L"外卖放门口");
    CHECK(type(engine, "74685426736943748492") && menu(engine).items.front() == L"收件人写谁呀");
    return true;
}

// Older engine headers can still build this worker for --baseline.
template<class Engine>
bool context(Engine&, const std::wstring&, long) { return false; }

template<class Engine>
auto context(Engine& engine, const std::wstring& action, int) -> decltype(engine.Key(0, L"")) {
    // qi zhi and ri zhi share all five keys. The hint is delivered once.
    const auto withHint = [&]() {
        engine.Clear();
        if (!engine.Key('7', L"查看")) return false;
        for (const char* p = "4944"; *p; ++p) if (!engine.Key(*p)) return false;
        return !menu(engine).items.empty();
    };
    if (action == L"confidence") {
        const auto check = [&](const wchar_t* left, const char* code, const wchar_t* expected) {
            CHECK(type(engine, code));
            const auto before = menu(engine);
            engine.Clear();
            CHECK(engine.Key(*code, left));
            for (auto p = code + 1; *p; ++p) CHECK(engine.Key(*p));
            const auto after = menu(engine);
            CHECK(!after.items.empty() && after.items.front() == expected);
            CHECK(std::is_permutation(before.items.begin(), before.items.end(),
                                      after.items.begin(), after.items.end()));
            return commitAt(engine, expected, L"private");
        };
        CHECK(check(L"服务器", "52334", L"咖啡"));
        CHECK(check(L"洗衣粉", "92426", L"牙膏"));
        CHECK(check(L"旅游", "4664583", L"攻略"));
        return true;
    }
    if (action == L"custom") {
        CHECK(withHint());
        return commitAt(engine, custom, L"private");
    }
    if (action == L"infer") {
        // qi ye gao guan also produces the mixed shortcut qi y g g.
        CHECK(type(engine, "74934264826"));
        return choose(engine, L"企业高管", true);
    }
    if (action == L"pages") {
        // A lookahead after Rime's uniquifier used to let a duplicate
        // through on this code, pushing the last item onto another page.
        for (const auto* hint : {L"", L"查看"}) {
            engine.Clear();
            CHECK(engine.Key('9', hint) && engine.Key('3') && engine.Key('6'));
            std::vector<std::wstring> seen;
            for (size_t i = 0; i < 4; ++i) {
                if (i) CHECK(engine.GoToPage(i));
                for (const auto& text : menu(engine).items) {
                    CHECK(std::find(seen.begin(), seen.end(), text) == seen.end());
                    seen.push_back(text);
                }
            }
            CHECK(seen.size() == 32 && seen.back() == L"璺");
        }
        return true;
    }
    CHECK(type(engine, "74944"));
    const auto base = menu(engine);
    CHECK(withHint());
    const auto ranked = menu(engine);
    if (action == L"guard") {
        CHECK(base.items.size() >= 3 && ranked.items.size() == base.items.size());
        CHECK(base.items[0] == L"气质" && ranked.items[0] == L"日志");
        CHECK(base.items[1] == L"企业高管" && ranked.items[1] == base.items[1]);
        return commitAt(engine, L"企业高管", L"private", 1);
    }
    if (action == L"learned" || action == L"corrected") {
        const auto expected = action == L"learned" ? L"日志" : L"气质";
        CHECK(base.items.front() == expected);
        return commitAt(engine, expected, L"private");
    }
    CHECK(base.items.front() == L"气质" && ranked.items.size() >= 2 &&
          ranked.items[0] == L"日志" && ranked.items[1] == L"气质");
    CHECK(std::is_permutation(base.items.begin(), base.items.end(), ranked.items.begin(), ranked.items.end()));
    if (action == L"reset") {
        engine.Highlight(1);
        CHECK(commitAt(engine, ranked.items[1].c_str(), L"reject", 1));
        CHECK(type(engine, "74944") && menu(engine).items == base.items);
        for (bool edit : {false, true}) {
            CHECK(withHint() && menu(engine).items == ranked.items);
            for (size_t i = ranked.codeCount; i; --i) {
                if (edit) CHECK(engine.EditCode(i - 1, 0));
                else engine.EraseLastCode();
            }
            const auto erased = menu(engine);
            CHECK(!erased.codeCount && erased.items.empty() && erased.preedit.empty());
            // Do not call type(): its extra Clear would mask stale session properties.
            if (edit) CHECK(engine.EditCode(0, '7'));
            else CHECK(engine.Key('7'));
            for (const char* p = "4944"; *p; ++p) CHECK(engine.Key(*p));
            const auto fresh = menu(engine);
            CHECK(fresh.items == base.items && fresh.preedit == base.preedit && !fresh.highlighted && !fresh.page);
        }
        return true;
    }
    if (action == L"long") {
        const char code[] = "74685426736943748492";
        CHECK(type(engine, code));
        const auto control = menu(engine);
        const auto readings = engine.LoadReadings(true);
        CHECK(!readings.empty());
        engine.Clear();
        CHECK(engine.Key(code[0], L"查看"));
        for (const char* p = code + 1; *p; ++p) CHECK(engine.Key(*p));
        CHECK(menu(engine).items == control.items);
        const auto after = engine.LoadReadings(true);
        CHECK(after.size() == readings.size());
        for (size_t i = 0; i < after.size(); ++i)
            CHECK(after[i].label == readings[i].label && after[i].spelling == readings[i].spelling &&
                  after[i].codeOffset == readings[i].codeOffset);
        CHECK(type(engine, "74944") && menu(engine).items == base.items);
        return true;
    }
    if (action == L"cold") {
        const PinyinReading reading{L"qi zhi", "qi zhi", 0};
        CHECK(engine.PreviewReading(reading));
        const auto locked = menu(engine);
        CHECK(!locked.items.empty() && locked.items.front() == L"气质");
        engine.CancelReadingPreview();
        CHECK(menu(engine).items == ranked.items);
        CHECK(engine.ConstrainReading(reading) && menu(engine).items == locked.items);
        return commitAt(engine, L"气质", L"private");
    }
    std::wstring next = L"stale";
    if (action == L"limit") {
        engine.Clear();
        CHECK(!engine.Confirm(0, true, [](const std::wstring&) { return true; }, &next) && next.empty());
        CHECK(type(engine, "963392674463"));
        CHECK(engine.Confirm(0, true, [](const std::wstring& text) { return text == L"我的钥匙呢"; }, &next));
        CHECK(next == L"的钥匙呢");
        return true;
    }
    CHECK(action == L"correct" || action == L"retry" || action == L"train" || action == L"reject" ||
          action == L"private" || action == L"interrupt");
    const size_t index = action == L"train" ? 0 : 1;
    engine.Highlight(index);
    CHECK(menu(engine).highlighted == index);
    if (action == L"retry") {
        // A private selection still enters Rime's 20-record commit history.
        // Once full, the same highlighted index must keep writing the same text.
        for (int attempt = 0; attempt < 25; ++attempt)
            CHECK(commitAt(engine, L"气质", L"reject", index));
    }
    size_t writes = 0;
    bool exact = false, reentered = false;
    const bool ok = engine.Confirm(index, action != L"private", [&](const std::wstring& text) {
        ++writes;
        exact = text == ranked.items[index];
        if (action == L"interrupt") reentered = type(engine, "64");
        return action != L"reject";
    }, &next);
    CHECK(writes == 1 && exact && ok == (action != L"reject"));
    if (action == L"train" || action == L"correct" || action == L"retry") {
        CHECK(next == ranked.items[index] && !menu(engine).codeCount);
    } else {
        CHECK(next.empty());
        const auto after = menu(engine);
        if (action == L"reject") CHECK(after.items == ranked.items && after.highlighted == index);
        if (action == L"interrupt") CHECK(reentered && after.codeCount == 2);
    }
    return true;
}

bool test(RimeEngine& engine, const std::wstring& action) {
    if (action.find(L"partial_") == 0 || action.find(L"initial_") == 0) {
        // Same physical keys, two ways to disambiguate only the first syllable.
        const PinyinReading first{L"a", "a", 0};
        const auto mode = action.substr(8);
        if (action.find(L"initial_") == 0) {
            CHECK(type(engine, "2") && engine.ConstrainReading(first));
            for (const char* p = shortcuts[0] + 1; *p; ++p) CHECK(engine.Key(*p));
        } else {
            CHECK(type(engine, shortcuts[0]) && menu(engine).items.front() == word);
            CHECK(engine.ConstrainReading(first));
        }
        const auto page = menu(engine);
        const auto item = std::find(page.items.begin(), page.items.end(), sameCodeWord);
        CHECK(item != page.items.end());
        return commitAt(engine, sameCodeWord, mode, item - page.items.begin());
    }
    if (action.find(L"paths_") == 0) {
        constexpr char code[] = "2439264535426482";
        CHECK(type(engine, code));
        if (action == L"paths_fixed") return commitAt(engine, custom, L"private");
        if (action == L"paths_learned") return commitAt(engine, L"别忘了浇花", L"private");
        if (action == L"paths_corrected") return commitAt(engine, L"别忘了将他", L"private");
        const auto page = menu(engine);
        CHECK(page.items.front() == L"别忘了浇花");
        CHECK(std::count(page.items.begin(), page.items.end(), L"别忘了将他") == 1);
        if (action == L"paths_train") return commitAt(engine, L"别忘了浇花", L"train");
        if (action == L"paths_correct") return choose(engine, L"别忘了将他", true);
        CHECK(commitAt(engine, L"别忘了浇花", L"reject"));
        const auto readings = engine.LoadReadings(false);
        CHECK(!readings.empty() && readings.front().spelling == "bie wang le jiao hua");
        CHECK(engine.PreviewReading({L"bie wang le jiang ta", "bie wang le jiang ta", 0}));
        CHECK(menu(engine).items.front() == L"别忘了将他");
        engine.CancelReadingPreview();
        CHECK(menu(engine).items == page.items);
        engine.EraseLastCode();
        CHECK(engine.Key('2') && menu(engine).items == page.items);
        const auto prefix = std::find(page.items.begin(), page.items.end(), L"别忘了");
        CHECK(prefix != page.items.end());
        bool wrote = false;
        const auto noWrite = [&](const std::wstring&) { wrote = true; return false; };
        CHECK(!engine.Confirm(prefix - page.items.begin(), false, noWrite));
        CHECK(!wrote && menu(engine).codeCount && !menu(engine).items.empty());
        CHECK(type(engine, code));
        CHECK(commitAt(engine, L"别忘了浇花", L"private"));
        CHECK(type(engine, "943826434843326542426462"));
        CHECK(commitAt(engine, L"这趟地铁到机场吗", L"private"));
        // A free particle must not displace a complete lexical ending.
        CHECK(type(engine, "2429862869862"));
        CHECK(commitAt(engine, L"查询错误码", L"private"));
        CHECK(type(engine, "72648674266426333222"));
        CHECK(commitAt(engine, L"绕过前面的大巴", L"private"));
        CHECK(type(engine, "33642374472692692484542632462"));
        CHECK(commitAt(engine, L"等测试跑完再提交代码", L"private"));
        CHECK(type(engine, "6424863633744468543348263364"));
        CHECK(commitAt(engine, L"你出门的时候记得关灯", L"private"));
        CHECK(type(engine, code));
        return commitAt(engine, L"别忘了浇花", L"private");
    }
    if (action.find(L"terminal_") == 0) {
        // Full pinyin followed by a single initial. The raw code must
        // survive display, rejection, editing, replay and a new process.
        const char code[] = "326982623744582645";
        CHECK(type(engine, code));
        if (action == L"terminal_custom") return commitAt(engine, custom, L"private");
        const auto before = menu(engine);
        CHECK(before.items.front() == L"单元测试框架");
        if (action == L"terminal_restart") return commitAt(engine, L"单元测试框架", L"private");
        CHECK(commitAt(engine, L"单元测试框架", L"reject"));
        CHECK(engine.Key('4') && engine.Key('2'));
        const auto complete = menu(engine);
        CHECK(!complete.items.empty() && complete.items.front() == L"单元测试框架");
        engine.EraseLastCode();
        engine.EraseLastCode();
        CHECK(menu(engine).items == before.items && menu(engine).preedit == before.preedit);
        CHECK(engine.EditCode(17, 0) && engine.EditCode(17, '5'));
        CHECK(menu(engine).items == before.items);
        engine.Clear();
        std::wstring typed;
        for (const char* p = "54684269267426496524986326"; *p; ++p) {
            CHECK(engine.Key(*p));
            typed += static_cast<wchar_t>(*p);
            const auto page = menu(engine);
            CHECK(!page.items.empty() && page.codeCount == typed.size());
            if (typed.size() >= 10) {
                auto shown = page.preedit;
                shown.erase(std::remove(shown.begin(), shown.end(), L' '), shown.end());
                CHECK(shown == typed);
            }
            engine.LoadReadings(false);
        }
        CHECK(commitAt(engine, L"今天晚上我来做饭", L"private"));
        CHECK(type(engine, "6494264786237"));
        const auto readings = engine.LoadReadings(false);
        CHECK(!readings.empty() && readings.front().spelling == "ni xiang qu na er");
        CHECK(commitAt(engine, L"你想去哪儿", L"private"));
        // A second page can recover a deliberate mixed spelling even
        // when the earlier digits also parse as complete syllables.
        CHECK(type(engine, "8426582445") && engine.GoToPage(1));
        const auto next = menu(engine);
        const auto match = std::find(next.items.begin(), next.items.end(), L"天快黑了");
        CHECK(match != next.items.end());
        CHECK(commitAt(engine, L"天快黑了", L"reject", match - next.items.begin()));
        CHECK(commitAt(engine, L"天快黑了", L"private", match - next.items.begin()));
        CHECK(type(engine, code));
        return commitAt(engine, L"单元测试框架", L"train");
    }
    if (action.find(L"context_") == 0) return context(engine, action.substr(8), 0);
    if (action.find(L"rerank_") == 0) return rerank(engine, action.substr(7));
    if (action.find(L"supplement_") == 0) return supplement(engine, action.substr(11));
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
        CHECK(commitAt(engine, sameCodeWord, L"private"));
        // A correction is local to the competing code.
        return verifyShortcuts(engine,true);
    }
    if (action == L"custom") return verifyReading(engine, custom);
    CHECK(action == L"train" || action == L"private" || action == L"reject" || action == L"interrupt");
    CHECK(verifyShortcuts(engine, false));
    for (int i = 0; i < 3; ++i) {
        CHECK(type(engine, full));
        CHECK(commitAt(engine, word, action));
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

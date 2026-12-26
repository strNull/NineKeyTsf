#include "rime_engine.h"
#include "quality_probe.h"
#include <algorithm>
#include <cstdio>

// Inputs are Rime phone codes, not physical numpad key labels.
static int failed = 0;
#define CHECK(expr) do { if (!(expr)) { ++failed; printf("FAIL line %d %s\n", __LINE__, #expr); } } while (false)

static Candidates menu(RimeEngine& engine) {
    Candidates c;
    engine.LoadCandidates(c);
    return c;
}
static size_t rankOfHighlight(RimeEngine& engine) {
    const auto c = menu(engine);
    return c.page * kCandidatePageSize + c.highlighted;
}
static bool same(const Candidates& a, const Candidates& b) {
    return a.preedit == b.preedit && a.page == b.page && a.highlighted == b.highlighted &&
           a.codeCount == b.codeCount && a.items == b.items && a.lastPage == b.lastPage;
}
static bool type(RimeEngine& engine, const char* digits) {
    engine.Clear();
    for (; *digits; ++digits) if (!engine.Key(*digits)) return false;
    return true;
}
static bool find(RimeEngine& engine, const wchar_t* target) {
    for (size_t n = 0; n < 32; ++n) {
        auto list = menu(engine);
        auto it = std::find(list.items.begin(), list.items.end(), target);
        if (it != list.items.end()) {
            engine.Highlight(it - list.items.begin());
            return true;
        }
        if (list.lastPage || !engine.GoToPage(list.page + 1)) break;
    }
    return false;
}
static bool reject(const std::wstring&) { return false; }
static bool unexpectedWrite(const std::wstring&) { CHECK(false); return false; }

static void test(RimeEngine& e, bool shared) {
    const int start = failed;
    CHECK(type(e, "64426"));
    auto before = menu(e);
    int count = 0;
    CHECK(!e.Confirm(0, true, [&](const std::wstring& text) { ++count; CHECK(text == L"你好"); return false; }));
    auto after = menu(e);
    printf("shared=%d rejected: calls=%d codes=%zu -> %zu, restored=%d\n",
        shared, count, before.codeCount, after.codeCount, same(before, after));
    CHECK(count == 1 && same(before, after));
    CHECK(e.Confirm(0, true, [&](const std::wstring& text) { ++count; return text == L"你好"; }));
    CHECK(count == 2 && !menu(e).codeCount);
    CHECK(!e.Confirm(0, false, unexpectedWrite));

    CHECK(type(e, "64"));
    CHECK(e.GoToPage(1));
    e.Highlight(2);
    before = menu(e);
    CHECK(before.page == 1 && before.highlighted == 2);
    CHECK(!e.Confirm(1, false, reject));
    CHECK(same(before, menu(e)));

    CHECK(type(e, "546486") && find(e, L"进"));
    CHECK(!e.Confirm(menu(e).highlighted, true, unexpectedWrite));
    CHECK(find(e, L"货"));
    before = menu(e);
    CHECK(!e.Confirm(before.highlighted, true, reject));
    CHECK(same(before, menu(e)));
    CHECK(e.Confirm(before.highlighted, false, [](const std::wstring& text) { return text == L"进货"; }));

    CHECK(type(e, "546486") && e.ConstrainReading({L"jin", "jin", 0}) && find(e, L"进"));
    CHECK(!e.Confirm(menu(e).highlighted, true, unexpectedWrite));
    CHECK(e.ConstrainReading({L"huo", "huo", 3}) && find(e, L"货"));
    before = menu(e);
    CHECK(!e.Confirm(before.highlighted, true, reject));
    CHECK(same(before, menu(e)));
    const auto readings = e.LoadReadings(true);
    CHECK(!readings.empty() && readings.front().spelling == "huo" && readings.front().codeOffset == 3);
    CHECK(e.Confirm(before.highlighted, false, [](const std::wstring& text) { return text == L"进货"; }));

    CHECK(type(e, "646426") && e.PreviewReading({L"nin hao", "nin hao", 0}));
    before = menu(e);
    CHECK(!e.Confirm(0, true, reject));
    CHECK(e.HasReadingPreview() && same(before, menu(e)));
    e.CancelReadingPreview();
    CHECK(!e.HasReadingPreview() && menu(e).codeCount == 6);

    // Delete at the end is a no-op, even while viewing a different reading.
    CHECK(type(e, "9894") && e.PreviewReading({L"wu yi", "wu yi", 0}));
    before = menu(e);
    CHECK(!e.EditCode(before.codeCount, 0));
    CHECK(e.HasReadingPreview() && same(before, menu(e)));
    e.CommitReadingPreview();
    CHECK(!before.items.empty() && e.Confirm(0, false, [&](const std::wstring& text) {
        return text == before.items.front();
    }));

    // Changing the suffix twice must not undo a previously selected character.
    CHECK(type(e, "546486") && find(e, L"进"));
    CHECK(!e.Confirm(menu(e).highlighted, true, unexpectedWrite));
    CHECK(e.PreviewReading({L"guo", "guo", 3}));
    CHECK(e.PreviewReading({L"huo", "huo", 3}));
    CHECK(e.ConstrainReading({L"huo", "huo", 3}) && find(e, L"货"));
    CHECK(e.Confirm(menu(e).highlighted, false, [](const std::wstring& text) { return text == L"进货"; }));

    CHECK(type(e, "64426"));
    CHECK(!e.Confirm(0, true, [&](const std::wstring&) { e.Clear(); return false; }));
    CHECK(!menu(e).codeCount);
    CHECK(type(e, "64426"));
    CHECK(!e.Confirm(0, true, [&](const std::wstring&) { CHECK(e.Key('6')); return false; }));
    CHECK(menu(e).codeCount == 1);
    CHECK(type(e, "64426"));
    CHECK(!e.Confirm(0, true, [&](const std::wstring&) {
        CHECK(e.Key('6')); e.EraseLastCode(); return false;
    }));
    CHECK(!menu(e).codeCount);
    CHECK(type(e, "64426"));
    CHECK(e.Confirm(0, true, [&](const std::wstring&) { CHECK(type(e, "64")); return true; }));
    CHECK(menu(e).codeCount == 2);

    CHECK(type(e, "546486") && find(e, L"进"));
    count = 0;
    std::wstring offered;
    const auto accept = [&](const std::wstring& text) { ++count; offered = text; return true; };
    const auto passthrough = [&]() { return e.Confirm(menu(e).highlighted, false, accept); };
    const bool ok = passthrough();
    printf("shared=%d partial: accepted=%d calls=%d chars=%zu remaining=%zu\n",
           shared, ok, count, offered.size(), menu(e).codeCount);
    CHECK(!ok && !count && menu(e).codeCount && !menu(e).items.empty());
    CHECK(find(e, L"货"));
    CHECK(passthrough() && offered == L"进货" && count == 1);
    CHECK(type(e, "64") && find(e, L"拟"));
    const auto rank = rankOfHighlight(e);
    // Low-level selection has no application write callback. It may expose
    // the text, but only a verified Confirm is allowed to change its rank.
    for (int i = 0; i < 8; ++i) {
        CHECK(type(e, "64") && find(e, L"拟"));
        CHECK(e.Select(menu(e).highlighted) && e.TakeCommit() == L"拟");
    }
    CHECK(type(e, "64") && find(e, L"拟"));
    CHECK(rankOfHighlight(e) == rank && rank > 0);
    for (int i = 0; i < 12; ++i) {
        CHECK(type(e, "64") && find(e, L"拟"));
        CHECK(passthrough() && offered == L"拟");
    }
    CHECK(type(e, "64") && find(e, L"拟"));
    const auto pos = rankOfHighlight(e);
    CHECK(rank == pos && pos > 0);
    for (int i = 0; i < 12; ++i) {
        CHECK(type(e, "64") && find(e, L"拟"));
        CHECK(!e.Confirm(menu(e).highlighted, true, reject));
    }
    CHECK(type(e, "64") && find(e, L"拟"));
    const auto rejectedRank = rankOfHighlight(e);
    CHECK(rank == rejectedRank);
    for (int i = 0; i < 12; ++i) {
        CHECK(type(e, "64") && find(e, L"拟"));
        CHECK(e.Confirm(menu(e).highlighted, true, accept));
    }
    CHECK(type(e, "64") && find(e, L"拟"));
    const auto learnedRank = rankOfHighlight(e);
    CHECK(learnedRank == (shared ? 0 : rank));
    printf("shared=%d rank zero-based: initial=%zu passthrough=%zu rejected=%zu learned=%zu\n",
           shared, rank, pos, rejectedRank, learnedRank);
    e.Clear();
    printf("shared=%d failed=%d\n", shared, failed - start);
}

static void testShortcut(RimeEngine& engine, const Candidates& shorter, const Candidates& longer) {
    const auto firstIs = [&](const wchar_t* text) {
        const auto c = menu(engine);
        return !c.items.empty() && c.items.front() == text;
    };
    CHECK(type(engine, "6442") && same(menu(engine), shorter));
    CHECK(type(engine, "64426") && firstIs(L"固定短语"));
    CHECK(engine.PreviewReading({L"ni hao", "ni hao", 0}));
    CHECK(firstIs(L"你好"));
    engine.CancelReadingPreview();
    CHECK(firstIs(L"固定短语"));
    CHECK(engine.Key('6') && engine.Key('2') && same(menu(engine), longer));
    engine.EraseLastCode(); engine.EraseLastCode();
    CHECK(firstIs(L"固定短语"));
    CHECK(!engine.Confirm(0, true, reject) && firstIs(L"固定短语"));
    CHECK(engine.Confirm(0, true, [](const std::wstring& w) { return w == L"固定短语"; }));
    CHECK(!menu(engine).codeCount);
    CHECK(type(engine, "64426") && engine.ConstrainReading({L"ni hao", "ni hao", 0}));
    CHECK(firstIs(L"你好"));
    engine.Clear();
}

// The runner supplies a fresh working directory and a synthetic custom phrase.
int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    FILE* log = nullptr;
    if (freopen_s(&log, "rime.log", "a", stderr)) return 2;
    const std::wstring run = argv[1], work = argv[2];
    if (run == L"--quality") {
        if (_wfopen_s(&log, L"quality.log", L"w, ccs=UTF-8") || !log) return 2;
        const int result = VerifyInputQuality(work.c_str(), log);
        fclose(log);
        return result;
    }
    Candidates shorter, longer;
    for (bool shared : {false, true}) {
        const auto profile = work + (shared ? L"\\shared-learning" : L"\\session");
        if (!CreateDirectoryW(profile.c_str(), nullptr)) return 3;
        RimeEngine engine;
        if (!engine.StartPrepared(run, profile, shared)) return 4;
        if (shared) {
            CHECK(type(engine, "6442"));
            engine.LoadCandidates(shorter);
            CHECK(type(engine, "6442662"));
            engine.LoadCandidates(longer);
            CHECK(!shorter.items.empty() && !longer.items.empty());
        }
        test(engine, shared);
    }
    RimeEngine personal;
    if (!personal.StartPrepared(run, work + L"\\custom", true)) return 5;
    testShortcut(personal, shorter, longer);
    printf("failures=%d\n", failed);
    return failed ? 1 : 0;
}

#include <windows.h>
#include <msctf.h>
#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <share.h>
#include "TSFWnd.h"
#include "globals.h"
#include "nine_key_tip.h"
#include "candidate_panel.h"
#include "local_profile.h"
#include "quality_probe.h"
#include "native_session.h"

using Microsoft::WRL::ComPtr;

ITfThreadMgr* g_pThreadMgr = nullptr;

namespace {
// The sample's document, not the document of a Windows-provided EDIT adapter.
ITfDocumentMgr* testDocument = nullptr;

const GUID kProbeClient = {0x8cb2f48d, 0xe914, 0x4633,
                           {0x8c, 0xbb, 0x50, 0x53, 0xd4, 0x75, 0x7d, 0x32}};

bool IsDown(UINT message) { return message == WM_KEYDOWN || message == WM_SYSKEYDOWN; }
bool IsUp(UINT message) { return message == WM_KEYUP || message == WM_SYSKEYUP; }

bool Held(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }
bool NumLock() { return (GetKeyState(VK_NUMLOCK) & 1) != 0; }

bool IsEditor(HWND window, HWND main) {
    wchar_t name[16] = {};
    return IsChild(main, window) && GetClassNameW(window, name, ARRAYSIZE(name)) &&
           _wcsicmp(name, L"Edit") == 0;
}

bool Modifier(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

void UpdatePanel(CandidatePanel& panel, HWND owner, const Candidates& candidates, bool numeric) {
    SetWindowTextW(owner, numeric ? L"Nine-key TSF probe | Numeric" : L"Nine-key TSF probe | Chinese");
    panel.Update(!numeric && IsChild(owner, GetFocus()) ? owner : nullptr, candidates);
}

bool Route(NineKeyTip& tip, ITfKeystrokeMgr* keys, MSG message, bool numeric, bool modified) {
    tip.Observe(message, numeric, modified);
    BOOL eaten = FALSE;
    if (!tip.NativeSink()) {
        ComPtr<ITfDocumentMgr> document;
        ComPtr<ITfContext> context;
        if (GetFocus() == message.hwnd &&
            SUCCEEDED(g_pThreadMgr->GetFocus(&document)) && document.Get() != testDocument)
            g_pThreadMgr->SetFocus(testDocument);
        testDocument->GetBase(&context);
        if (IsDown(message.message)) {
            tip.OnTestKeyDown(context.Get(), message.wParam, message.lParam, &eaten);
            if (eaten) tip.OnKeyDown(context.Get(), message.wParam, message.lParam, &eaten);
            if (!eaten && !Modifier(message.wParam) && message.wParam != VK_NUMLOCK) tip.Clear();
        } else if (IsUp(message.message)) {
            tip.OnTestKeyUp(context.Get(), message.wParam, message.lParam, &eaten);
            if (eaten) tip.OnKeyUp(context.Get(), message.wParam, message.lParam, &eaten);
        }
        return eaten != FALSE;
    }
    if (IsDown(message.message)) {
        if (keys->TestKeyDown(message.wParam, message.lParam, &eaten) == S_OK && eaten &&
            keys->KeyDown(message.wParam, message.lParam, &eaten) == S_OK && eaten)
            return true;
        if (!Modifier(message.wParam) && message.wParam != VK_NUMLOCK) tip.Clear();
    } else if (IsUp(message.message)) {
        if (keys->TestKeyUp(message.wParam, message.lParam, &eaten) == S_OK && eaten &&
            keys->KeyUp(message.wParam, message.lParam, &eaten) == S_OK && eaten)
            return true;
    }
    return false;
}

bool ReplayKey(NineKeyTip& tip, ITfKeystrokeMgr* keys, HWND edit, WPARAM vk,
               unsigned scan, bool numeric, unsigned repeats = 0, bool shortcut = false,
               unsigned* passedDowns = nullptr) {
    // Synthetic callback parameters. No SendInput and no desktop state changes.
    const auto flags = static_cast<LPARAM>((scan << 16) | 1);
    MSG message = {};
    message.hwnd = edit;
    message.message = WM_KEYDOWN;
    message.wParam = vk;
    message.lParam = flags;
    const bool eaten = Route(tip, keys, message, numeric, shortcut);
    if (passedDowns && !eaten) ++*passedDowns;
    for (unsigned i = 0; i < repeats; ++i) {
        message.lParam = flags | 0x40000000;
        if (!Route(tip, keys, message, numeric, shortcut) && passedDowns) ++*passedDowns;
    }
    message.message = WM_KEYUP;
    message.lParam = flags | 0xc0000000;
    Route(tip, keys, message, numeric, shortcut);
    return eaten;
}

void ReplayCode(NineKeyTip& tip, ITfKeystrokeMgr* keys, HWND edit, const wchar_t* digits) {
    static const unsigned scans[] = {0x48, 0x49, 0x4b, 0x4c, 0x4d, 0x4f, 0x50, 0x51};
    static const WPARAM nav[] = {VK_UP, VK_PRIOR, VK_LEFT, VK_CLEAR,
                                 VK_RIGHT, VK_END, VK_DOWN, VK_NEXT};
    for (; *digits; ++digits) {
        const unsigned index = *digits - L'2';
        ReplayKey(tip, keys, edit, nav[index], scans[index], false);
    }
}

HWND FindCandidatePanel(HWND owner) {
    struct Search { HWND owner; HWND found; } search = {owner, nullptr};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
        auto* result = reinterpret_cast<Search*>(data);
        if (GetWindow(window, GW_OWNER) != result->owner || !IsWindowVisible(window)) return TRUE;
        result->found = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

bool Replay(NineKeyTip& tip, ITfKeystrokeMgr* keys, HWND edit, FILE* log, CandidatePanel& panel) {
    fwprintf(log, L"REPLAY: constructed key parameters; route=%ls\n",
             tip.NativeSink() ? L"TSF keystroke manager" : L"test-host adapter");
    bool pass = true;
    bool idleEditing = true;
    std::wstring expected;
    const auto editorEquals = [edit](const wchar_t* expectedText) {
        wchar_t actual[64] = {};
        GetWindowTextW(edit, actual, ARRAYSIZE(actual));
        return wcscmp(actual, expectedText) == 0;
    };
    // Each case starts with a real commit in the sample editor. No prediction
    // menu may remain when the composition ends, even on a held zero.
    const auto prepareContext = [&]() {
        tip.Clear();
        SetWindowTextW(edit, L"");
        ReplayCode(tip, keys, edit, L"242526"); // cha kan
        const auto& items = tip.Options().items;
        const auto found = std::find(items.begin(), items.end(), L"查看");
        if (found == items.end()) return false;
        const auto index = static_cast<size_t>(found - items.begin());
        for (size_t i = 0; i < index; ++i)
            if (!ReplayKey(tip, keys, edit, VK_MULTIPLY, 0x37, false)) return false;
        return tip.Options().highlighted == index;
    };
    const auto startContext = [&]() {
        return prepareContext() && ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false, 2) &&
               editorEquals(L"查看") && !tip.Options().codeCount &&
               tip.Options().preedit.empty() && tip.Options().items.empty();
    };
    const auto nextChoice = [&](const wchar_t* target) {
        ReplayCode(tip, keys, edit, L"74944"); // ri zhi / qi zhi
        const auto& page = tip.Options();
        return page.codeCount == 5 && !page.page && !page.highlighted &&
               !page.items.empty() && page.items.front() == target;
    };
    const bool contextBase = nextChoice(L"气质");
    const bool continuous = startContext() && nextChoice(L"日志") &&
        ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) && editorEquals(L"查看日志") &&
        tip.Options().items.empty() && !tip.Options().codeCount;
    // A pause before typing should forget the hint. A pause after the first
    // digit must not reshuffle an active composition. Replay host only.
    bool paused = startContext();
    Sleep(4100);
    paused = paused && nextChoice(L"气质") && editorEquals(L"查看");
    bool slow = startContext();
    ReplayCode(tip, keys, edit, L"7");
    Sleep(4100);
    ReplayCode(tip, keys, edit, L"4944");
    slow = slow && !tip.Options().items.empty() && tip.Options().items.front() == L"日志" &&
        ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) && editorEquals(L"查看日志");
    fwprintf(log, L"REPLAY context-paused=%d slow=%d\n", paused, slow);
    const bool idleZero = startContext() && ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) &&
        editorEquals(L"查看 ") && nextChoice(L"气质");
    const bool idleEnter = startContext() && !ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false) &&
        editorEquals(L"查看") && nextChoice(L"气质");
    const bool latin = startContext() && !ReplayKey(tip, keys, edit, 'A', 0x1e, false) &&
        editorEquals(L"查看") && nextChoice(L"气质");
    const bool handoff = prepareContext() && !ReplayKey(tip, keys, edit, 'A', 0x1e, false) &&
        editorEquals(L"查看") && nextChoice(L"气质");
    const bool period = startContext() && ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false) &&
        editorEquals(L"查看。") && nextChoice(L"气质");
    const bool attached = prepareContext() && ReplayKey(tip, keys, edit, VK_HOME, 0x47, false) &&
        ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) && editorEquals(L"查看？") && nextChoice(L"气质");
    const bool erase = startContext() && ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
        editorEquals(L"查") && nextChoice(L"气质");
    const bool modeChange = startContext() && !ReplayKey(tip, keys, edit, VK_NUMLOCK, 0x45, true) &&
        !ReplayKey(tip, keys, edit, VK_NUMLOCK, 0x45, false) && nextChoice(L"气质");
    const bool cancel = startContext() && nextChoice(L"日志") &&
        ReplayKey(tip, keys, edit, VK_ESCAPE, 0x01, false) && editorEquals(L"查看") && nextChoice(L"气质");
    const bool refocus = startContext() && tip.OnSetFocus(FALSE) == S_OK &&
        tip.OnSetFocus(TRUE) == S_OK && nextChoice(L"气质");
    const auto moved = [&](LPARAM end) {
        if (!startContext()) return false;
        SendMessageW(edit, EM_SETSEL, 0, end);
        return nextChoice(L"气质") && editorEquals(L"查看");
    };
    const bool caretMoved = moved(0);
    const bool rangeSelected = moved(2);
    const auto movedDuringInput = [&](WPARAM vk, unsigned scan, bool latinKey) {
        if (!startContext() || !nextChoice(L"日志")) return false;
        SendMessageW(edit, EM_SETSEL, 0, 2);
        unsigned passed = 0;
        const bool eaten = ReplayKey(tip, keys, edit, vk, scan, false, latinKey ? 0 : 2, false, &passed);
        return eaten != latinKey && passed == (latinKey ? 1u : 0u) && editorEquals(L"查看") &&
            !tip.Options().codeCount && tip.Options().items.empty();
    };
    const bool movedEnter = movedDuringInput(VK_RETURN, 0x11c, false);
    const bool movedLatin = movedDuringInput('A', 0x1e, true);
    const bool movedZero = movedDuringInput(VK_INSERT, 0x52, false);
    bool movedDigit = startContext();
    ReplayCode(tip, keys, edit, L"7");
    SendMessageW(edit, EM_SETSEL, 0, 0);
    movedDigit = movedDigit && nextChoice(L"气质") && editorEquals(L"查看");
    fwprintf(log, L"REPLAY context-moved-enter=%d moved-latin=%d moved-zero=%d moved-digit=%d\n",
             movedEnter, movedLatin, movedZero, movedDigit);
    fwprintf(log, L"REPLAY context-base=%d continuous=%d idle-zero=%d idle-enter=%d latin=%d "
                  L"handoff=%d period=%d attached=%d erase=%d numlock=%d cancel=%d refocus=%d caret=%d selection=%d\n",
             contextBase, continuous, idleZero, idleEnter, latin, handoff, period, attached, erase, modeChange,
             cancel, refocus, caretMoved, rangeSelected);
    const bool contextReplay = contextBase && continuous && idleZero && idleEnter && latin && handoff &&
        period && attached && erase && modeChange && cancel && refocus && caretMoved && rangeSelected &&
        movedEnter && movedLatin && movedZero && movedDigit && paused && slow;
    tip.Clear();
    SetWindowTextW(edit, expected.c_str());
    const wchar_t* const letters[] = {L"abc", L"def", L"ghi", L"jkl", L"mno", L"pqrs", L"tuv", L"wxyz"};
    for (size_t key = 0; key < ARRAYSIZE(letters); ++key) {
        const wchar_t digit[] = {static_cast<wchar_t>(L'2' + key), L'\0'};
        ReplayCode(tip, keys, edit, digit);
        const auto& first = tip.Options();
        pass = pass && first.initialLetters == letters[key] && !first.readingActive &&
               !first.items.empty() && first.readings.size() == wcslen(letters[key]);
        fwprintf(log, L"REPLAY first-key %ls options=%zu top=%ls\n", digit, first.items.size(),
                 first.items.empty() ? L"" : first.items.front().c_str());
        ReplayCode(tip, keys, edit, L"4");
        pass = pass && tip.Options().initialLetters.empty();
        tip.Clear();
    }
    fwprintf(log, L"REPLAY initial-key-letter-groups-and-multi-key-restore=%d\n", pass);
    ReplayCode(tip, keys, edit, L"2");
    const auto grouped = tip.Options().items;
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
    const auto& firstReading = tip.Options();
    const bool choseB = firstReading.readingActive && firstReading.readingIndex < firstReading.readings.size() &&
                        firstReading.readings[firstReading.readingIndex].spelling == "b";
    ReplayKey(tip, keys, edit, VK_RETURN, 0x1c, false);
    const auto& filtered = tip.Options();
    const bool filteredB = !filtered.readingActive && filtered.preedit == L"b" && !filtered.items.empty() &&
                           filtered.items != grouped && GetWindowTextLengthW(edit) == 0;
    ReplayCode(tip, keys, edit, L"2");
    const bool keptB = tip.Options().codeCount == 2 && !tip.Options().items.empty() &&
                       !tip.Options().readings.empty() && tip.Options().readings.front().spelling == "ba";
    const auto word = tip.Options().items.empty() ? std::wstring() : tip.Options().items.front();
    ReplayKey(tip, keys, edit, L'1', 0x02, false);
    wchar_t firstChoice[64] = {};
    GetWindowTextW(edit, firstChoice, ARRAYSIZE(firstChoice));
    const bool selectedFirst = !word.empty() && word == firstChoice && !tip.Options().codeCount;
    const bool initialSelection = choseB && filteredB && keptB && selectedFirst;
    fwprintf(log, L"REPLAY initial-reading-select=%d filter=%d continue=%d commit=%d\n",
             choseB, filteredB, keptB, selectedFirst);
    pass = pass && initialSelection;
    tip.Clear();
    SetWindowTextW(edit, L"");
    struct Sample { const wchar_t* digits; const wchar_t* text; };
    for (const Sample sample : {Sample{L"64", L"你"}, Sample{L"64426", L"你好"},
                               Sample{L"6442662", L"你好吗"}}) {
        ReplayCode(tip, keys, edit, sample.digits);
        const auto options = tip.Options().items;
        size_t index = 0;
        while (index < options.size() && options[index] != sample.text) ++index;
        fwprintf(log, L"REPLAY %ls:", sample.digits);
        for (const auto& word : options) fwprintf(log, L" [%ls]", word.c_str());
        fwprintf(log, L"\n");
        bool matches = false;
        if (index < options.size()) {
            if (index >= kCandidateColumns) ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
            for (size_t i = 0; i < index % kCandidateColumns; ++i)
                ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
            const bool accepted = ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false);
            expected += sample.text;
            wchar_t text[256] = {};
            GetWindowTextW(edit, text, ARRAYSIZE(text));
            matches = accepted && expected == text;
            fwprintf(log, L"REPLAY expected=[%ls] editor=[%ls] match=%d\n",
                     expected.c_str(), text, matches);
            idleEditing = !ReplayKey(tip, keys, edit, VK_LEFT, 0x14b, false) &&
                          !ReplayKey(tip, keys, edit, VK_DELETE, 0x153, false) &&
                          !ReplayKey(tip, keys, edit, VK_PRIOR, 0x149, false) &&
                          !ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false) && idleEditing;
        }
        if (!matches) {
            tip.Clear();
            pass = false;
        }
    }
    ReplayCode(tip, keys, edit, L"642");
    const bool backspace = ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false) &&
                           tip.Options().preedit == L"64" &&
                           ReplayKey(tip, keys, edit, VK_DELETE, 0x153, false) &&
                           tip.Options().initialLetters == L"mno" && !tip.Options().items.empty();
    const bool clear = ReplayKey(tip, keys, edit, VK_ESCAPE, 0x01, false) &&
                       tip.Options().preedit.empty();
    idleEditing = !ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false) &&
                  !ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false) &&
                  !ReplayKey(tip, keys, edit, VK_DELETE, 0x153, false) && idleEditing;
    bool mainKeys = true;
    struct MainKey { WPARAM vk; unsigned scan; };
    for (const MainKey key : {MainKey{'A', 0x1e}, MainKey{'9', 0x0a}, MainKey{VK_OEM_COMMA, 0x33}}) {
        ReplayCode(tip, keys, edit, L"64426");
        const bool eaten = ReplayKey(tip, keys, edit, key.vk, key.scan, false);
        expected += L"你好";
        wchar_t text[256] = {};
        GetWindowTextW(edit, text, ARRAYSIZE(text));
        mainKeys = !eaten && expected == text && tip.Options().preedit.empty() && mainKeys;
    }
    ReplayCode(tip, keys, edit, L"64426");
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
    const auto selected = tip.Options().items[tip.Options().highlighted];
    const bool highlightedPassed = !ReplayKey(tip, keys, edit, '9', 0x0a, false);
    expected += selected;
    wchar_t checked[256] = {};
    GetWindowTextW(edit, checked, ARRAYSIZE(checked));
    const bool highlightedCommit = highlightedPassed && expected == checked;

    ReplayCode(tip, keys, edit, L"64426");
    const bool confirmSpace = ReplayKey(tip, keys, edit, VK_SPACE, 0x39, false, 2);
    expected += L"你好";
    GetWindowTextW(edit, checked, ARRAYSIZE(checked));
    const bool spaceNoExtra = confirmSpace && expected == checked && tip.Options().preedit.empty();
    const bool nextSpacePassed = !ReplayKey(tip, keys, edit, VK_SPACE, 0x39, false);
    if (nextSpacePassed) SendMessageW(edit, WM_CHAR, L' ', 1);
    expected += L' ';
    GetWindowTextW(edit, checked, ARRAYSIZE(checked));
    const bool space = spaceNoExtra && nextSpacePassed && expected == checked;
    fwprintf(log, L"REPLAY space-confirm-no-extra=%d next-space-native=%d\n",
             spaceNoExtra, nextSpacePassed && expected == checked);

    ReplayCode(tip, keys, edit, L"64426");
    const bool shortcutPassed = !ReplayKey(tip, keys, edit, 'C', 0x2e, false, 0, true);
    GetWindowTextW(edit, checked, ARRAYSIZE(checked));
    const bool shortcutNoCommit = shortcutPassed && expected == checked;
    ReplayCode(tip, keys, edit, L"999999999");
    const bool noCandidate = tip.Options().items.empty();
    const auto unresolved = tip.Options().codeCount;
    unsigned invalidForwarded = 0;
    const bool invalidEaten = ReplayKey(tip, keys, edit, VK_RETURN, 0x1c, false, 4, true, &invalidForwarded);
    GetWindowTextW(edit, checked, ARRAYSIZE(checked));
    // With abbrev/^([a-z]).+$/$1/ active, 999999999 resolves to abbreviation candidates;
    // verify Enter stays isolated (never forwards) whether candidates exist or not.
    const bool invalidNoCommit = invalidEaten && invalidForwarded == 0 && unresolved == 9 &&
                                  (noCandidate ? (expected == checked && tip.Options().codeCount == unresolved)
                                               : tip.Options().codeCount == 0);
    if (!noCandidate) {
        SetWindowTextW(edit, expected.c_str());
        SendMessageW(edit, EM_SETSEL, expected.size(), expected.size());
    }
    fwprintf(log, L"REPLAY abbrev-999-had-candidates=%d isolated-enter=%d\n", !noCandidate, invalidNoCommit);
    tip.Clear();
    ReplayCode(tip, keys, edit, L"64426");
    const bool toggle = !ReplayKey(tip, keys, edit, VK_NUMLOCK, 0x45, true) &&
                        !ReplayKey(tip, keys, edit, VK_NUMPAD8, 0x48, true) &&
                        !ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, true) &&
                        tip.Options().preedit.empty();
    const bool resume = ReplayKey(tip, keys, edit, VK_RIGHT, 0x4d, false) &&
                        !tip.Options().preedit.empty();
    tip.Clear();
    ReplayCode(tip, keys, edit, L"23744");
    const auto page = tip.Options().items;
    bool grid = page.size() == kCandidatePageSize;
    grid = ReplayKey(tip, keys, edit, VK_LEFT, 0x14b, false) && tip.Options().highlighted == 0 && grid;
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
    grid = grid && tip.Options().highlighted == 1;
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    grid = grid && tip.Options().highlighted == 5;
    ReplayKey(tip, keys, edit, VK_LEFT, 0x14b, false);
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    grid = grid && tip.Options().highlighted == 0;
    ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
    bool paging = !tip.Options().items.empty() && tip.Options().items != page &&
                  tip.Options().highlighted == 0;
    ReplayKey(tip, keys, edit, VK_PRIOR, 0x149, false);
    paging = paging && tip.Options().items == page;
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    const bool readingReached = tip.Options().readingActive && !tip.Options().readings.empty();
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    bool across = !tip.Options().readingActive && tip.Options().page == 0 &&
                  tip.Options().highlighted == 0;
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false, 2);
    across = across && tip.Options().highlighted == 3;
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false, 1);
    across = across && tip.Options().page == 1 && tip.Options().highlighted == 3;
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    across = across && tip.Options().page == 0 && tip.Options().highlighted == 7;
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
    const bool rightWrap = tip.Options().page == 1 && tip.Options().highlighted == 0;
    for (unsigned pageNumber = 0; pageNumber < 128 && !tip.Options().lastPage; ++pageNumber)
        ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
    const auto lastPage = tip.Options().page;
    const auto lastCount = tip.Options().items.size();
    bool lastRow = tip.Options().lastPage && lastPage > 0 && lastCount > 0;
    if (lastRow) {
        ReplayKey(tip, keys, edit, VK_PRIOR, 0x149, false);
        ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false, 2);
        ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false, 1);
        lastRow = tip.Options().page == lastPage &&
                  tip.Options().highlighted == std::min(kCandidateColumns - 1, lastCount - 1);
        ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false, 2);
        ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
        lastRow = lastRow && tip.Options().page == lastPage;
    }
    bool readingNavigation = readingReached;
    for (const unsigned scan : {0x52u, 0x11cu, 0x1cu}) {
        tip.Clear();
        ReplayCode(tip, keys, edit, L"646426");
        readingNavigation = readingNavigation && !tip.Options().readingActive &&
                            tip.Options().highlighted == 0 && !tip.Options().readings.empty();
        const auto before = tip.Options().items;
        const auto length = GetWindowTextLengthW(edit);
        ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
        auto alternative = std::find_if(tip.Options().readings.begin(), tip.Options().readings.end(),
            [](const PinyinReading& pinyin) { return pinyin.spelling == "nin hao"; });
        if (!tip.Options().readingActive || alternative == tip.Options().readings.end()) {
            readingNavigation = false;
            continue;
        }
        const size_t target = alternative - tip.Options().readings.begin();
        for (size_t step = 0; step < target; ++step)
            ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
        const bool confirmed = ReplayKey(tip, keys, edit, scan == 0x52u ? VK_INSERT : VK_RETURN, scan, false);
        readingNavigation = readingNavigation && confirmed && !tip.Options().readingActive &&
             tip.Options().highlighted == 0 && tip.Options().items != before &&
             !tip.Options().items.empty() && tip.Options().items.front() == L"您好" &&
             !tip.Options().readings.empty() && tip.Options().readings.front().spelling == "nin hao" &&
             GetWindowTextLengthW(edit) == length;
    }
    const int beforePinyinCommit = GetWindowTextLengthW(edit);
    readingNavigation = ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false) &&
        GetWindowTextLengthW(edit) == beforePinyinCommit + 2 && tip.Options().preedit.empty() &&
        !ReplayKey(tip, keys, edit, VK_DELETE, 0x153, false) && readingNavigation;
    fwprintf(log, L"REPLAY pinyin-default-Chinese=%d pinyin-navigation-confirm-0-Enter-main-Enter=%d\n",
             readingReached, readingNavigation);
    tip.Clear();
    ReplayCode(tip, keys, edit, L"646426");
    const auto initialChinese = tip.Options().items;
    const auto initialInput = tip.Options().preedit;
    const auto initialEnd = tip.Options().readings.empty() ? 0 : tip.Options().readings.front().CodeEnd();
    bool readingCaret = !tip.Options().readingActive && tip.Options().highlighted == 0 &&
                         initialEnd > 0 && tip.Options().codeCaret == initialEnd;
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    readingCaret = readingCaret && tip.Options().readingActive && tip.Options().readingIndex == 0 &&
                   tip.Options().codeCaret == initialEnd && tip.Options().readings.size() > 2;
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false, 1);
    readingCaret = readingCaret && tip.Options().readingIndex == 1 && tip.Options().codeCaret == 1;
    ReplayKey(tip, keys, edit, VK_LEFT, 0x14b, false, 1);
    readingCaret = readingCaret && tip.Options().readingIndex == 0 && tip.Options().codeCaret == initialEnd;
    ReplayKey(tip, keys, edit, VK_HOME, 0x147, false);
    ReplayKey(tip, keys, edit, VK_LEFT, 0x14b, false);
    readingCaret = readingCaret && tip.Options().readingIndex == 0 && tip.Options().codeCaret == 0;
    ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false, 1);
    readingCaret = readingCaret && tip.Options().readingIndex == 2 &&
                   tip.Options().codeCaret == tip.Options().readings[2].CodeEnd();
    ReplayKey(tip, keys, edit, VK_PRIOR, 0x149, false);
    readingCaret = readingCaret && tip.Options().readingIndex == 1 &&
                   tip.Options().codeCaret == tip.Options().readings[1].CodeEnd();
    const auto rightmost = tip.Options().readings.size();
    for (size_t i = 1; i <= rightmost; ++i) ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
    readingCaret = readingCaret && tip.Options().readingIndex + 1 == rightmost &&
                   tip.Options().codeCaret == tip.Options().readings.back().CodeEnd();
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    // After browsing to a different reading, returning with Down keeps that reading's filtered candidates!
    readingCaret = readingCaret && !tip.Options().readingActive && tip.Options().page == 0 &&
                   tip.Options().highlighted == 0 && !tip.Options().items.empty();
    // Immediate Up -> Down without switching reading preserves default mixed candidates!
    tip.Clear();
    ReplayCode(tip, keys, edit, L"646426");
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    readingCaret = readingCaret && !tip.Options().readingActive && tip.Options().items == initialChinese &&
                   tip.Options().preedit == initialInput && tip.Options().highlighted == 0;
    fwprintf(log, L"REPLAY pinyin-character-page-boundaries-and-unlocked-return=%d\n", readingCaret);
    tip.Clear();
    ReplayCode(tip, keys, edit, L"646426");
    bool caretEditing = ReplayKey(tip, keys, edit, VK_HOME, 0x147, false) &&
                        tip.Options().readingActive && tip.Options().codeCaret == 0;
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false, 1);
    ReplayKey(tip, keys, edit, VK_DELETE, 0x153, false);
    caretEditing = caretEditing && tip.Options().codeCaret == 2 && tip.Options().codeCount == 5 &&
                   !tip.Options().items.empty() && tip.Options().items.front() == L"你好";
    ReplayCode(tip, keys, edit, L"6");
    caretEditing = caretEditing && tip.Options().codeCaret == 3 && tip.Options().codeCount == 6;
    ReplayKey(tip, keys, edit, VK_END, 0x14f, false);
    caretEditing = caretEditing && tip.Options().codeCaret == 6 &&
                   ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false) &&
                   tip.Options().codeCaret == 5 && tip.Options().codeCount == 5;
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    caretEditing = caretEditing && !tip.Options().readingActive && tip.Options().codeCount == 5;
    tip.Clear();
    caretEditing = caretEditing && !ReplayKey(tip, keys, edit, VK_HOME, 0x147, false) &&
                   !ReplayKey(tip, keys, edit, VK_END, 0x14f, false);
    ReplayCode(tip, keys, edit, L"646426");
    const HWND owner = GetAncestor(edit, GA_ROOT);
    panel.Update(owner, tip.Options());
    const HWND popup = FindCandidatePanel(owner);
    if (popup) SendMessageW(popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(35, 22));
    const bool clickCaret = popup && tip.Options().readingActive && tip.Options().preedit == initialInput &&
                            tip.Options().codeCaret > 0 && tip.Options().codeCaret < 6 && GetFocus() == edit;
    tip.Clear();
    panel.Hide();
    fwprintf(log, L"REPLAY pinyin-caret-Home-End-insert-delete=%d mouse-caret-focus=%d\n",
             caretEditing, clickCaret);
    ReplayCode(tip, keys, edit, L"646426");
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    const int beforeCancel = GetWindowTextLengthW(edit);
    bool pinyinCancel = !ReplayKey(tip, keys, edit, 'A', 0x1e, false) &&
                        !tip.Options().readingActive && tip.Options().preedit.empty() &&
                        GetWindowTextLengthW(edit) == beforeCancel;
    ReplayCode(tip, keys, edit, L"646426");
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false);
    pinyinCancel = pinyinCancel && tip.Options().readingActive && tip.Options().codeCount == 5;
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    ReplayKey(tip, keys, edit, VK_NUMLOCK, 0x45, true);
    pinyinCancel = pinyinCancel && !tip.Options().readingActive && tip.Options().preedit.empty();
    ReplayCode(tip, keys, edit, L"646426");
    ReplayKey(tip, keys, edit, VK_UP, 0x148, false);
    tip.OnSetFocus(FALSE);
    pinyinCancel = pinyinCancel && !tip.Options().readingActive && tip.Options().preedit.empty();
    fwprintf(log, L"REPLAY pinyin-cancel-text-erase-NumLock-focus=%d\n", pinyinCancel);
    ReplayCode(tip, keys, edit, L"999");
    ReplayKey(tip, keys, edit, VK_END, 0x14f, false);
    const bool repeatErases = tip.Options().readingActive && tip.Options().codeCaret == 3 &&
        ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false, 2) && !tip.Options().readingActive &&
        tip.Options().codeCount == 0 && !ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false);
    fwprintf(log, L"REPLAY pinyin-repeat-erase-restores-native=%d\n", repeatErases);
    ReplayCode(tip, keys, edit, L"9");
    bool recover = tip.Options().codeCount == 1 && !tip.Options().items.empty();
    ReplayCode(tip, keys, edit, L"4");
    recover = recover && !tip.Options().items.empty();
    ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false);
    recover = recover && !tip.Options().items.empty() && tip.Options().codeCount == 1 &&
              ReplayKey(tip, keys, edit, VK_ESCAPE, 0x01, false) && tip.Options().codeCount == 0 &&
              !ReplayKey(tip, keys, edit, VK_ESCAPE, 0x01, false);
    ReplayCode(tip, keys, edit, L"64426");
    recover = recover && !tip.Options().items.empty() && tip.Options().items.front() == L"你好";
    tip.Clear();
    fwprintf(log, L"REPLAY incomplete-resume-backspace-escape=%d\n", recover);
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"64426");
    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
    const auto& enterOptions = tip.Options();
    const auto enterChoice = enterOptions.highlighted < enterOptions.items.size() ?
                             enterOptions.items[enterOptions.highlighted] : std::wstring();
    unsigned enterForwarded = 0;
    const bool enterOnlyConfirms = !enterChoice.empty() &&
                                   ReplayKey(tip, keys, edit, VK_RETURN, 0x1c, false, 5, false, &enterForwarded) &&
                                   enterForwarded == 0 && editorEquals(enterChoice.c_str()) &&
                                   tip.Options().codeCount == 0;
    const bool idleEnterPassed = !ReplayKey(tip, keys, edit, VK_RETURN, 0x1c, false, 0, false, &enterForwarded);
    if (idleEnterPassed) SendMessageW(edit, WM_CHAR, L'\r', 1);
    const bool idleEnterNewline = idleEnterPassed && enterForwarded == 1 &&
                                  editorEquals((enterChoice + L"\r\n").c_str());
    fwprintf(log, L"REPLAY main-enter-confirm-no-forward-on-hold=%d no-candidate-no-forward=%d "
                  L"next-enter-native-newline=%d\n", enterOnlyConfirms, invalidNoCommit, idleEnterNewline);
    tip.Clear();
    SetWindowTextW(edit, L"甲");
    SendMessageW(edit, EM_SETSEL, 1, 1);
    ReplayCode(tip, keys, edit, L"642");
    const bool minusCode = ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
                           tip.Options().preedit == L"64" && editorEquals(L"甲");
    const bool heldMinus = ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false, 3) &&
                           tip.Options().preedit.empty() && editorEquals(L"甲");
    ReplayCode(tip, keys, edit, L"64426");
    const bool minusDocument = ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) &&
        editorEquals(L"甲你好") && ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
        editorEquals(L"甲你");
    const bool minusNative = !ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, true) &&
        !ReplayKey(tip, keys, edit, VK_OEM_MINUS, 0x0c, false) &&
        !ReplayKey(tip, keys, edit, VK_BACK, 0x0e, false) && editorEquals(L"甲你");
    SendMessageW(edit, EM_SETSEL, 0, 2);
    const bool minusSelection = ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
                                editorEquals(L"");
    SetWindowTextW(edit, L"甲\xd83d\xde00\r\n");
    SendMessageW(edit, EM_SETSEL, 5, 5);
    const bool minusUnicode = ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
        editorEquals(L"甲\xd83d\xde00") && ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
        editorEquals(L"甲");
    SetWindowTextW(edit, L"甲\xd83d\xde00\r\n");
    SendMessageW(edit, EM_SETSEL, 5, 5);
    const bool legacyEdit = NativeSession::BackspaceStandardEdit(edit) &&
        editorEquals(L"甲\xd83d\xde00") && NativeSession::BackspaceStandardEdit(edit) &&
        editorEquals(L"甲") && SendMessageW(edit, EM_CANUNDO, 0, 0);
    // Test v2.1.1 numpad layout: / (Left), * (Right), + (Down), . (Up while composing), - (Backspace), 0 (Confirm)
    tip.Clear();
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"23744");
    bool numpadNav = ReplayKey(tip, keys, edit, VK_MULTIPLY, 0x37, false) && tip.Options().highlighted == 1 &&
                     ReplayKey(tip, keys, edit, VK_ADD, 0x4e, false) && tip.Options().highlighted == 5 &&
                     ReplayKey(tip, keys, edit, VK_DIVIDE, 0x135, false) && tip.Options().highlighted == 4 &&
                     ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false) && tip.Options().highlighted == 0 &&
                     ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false) && tip.Options().readingActive &&
                     ReplayKey(tip, keys, edit, VK_ADD, 0x4e, false) && !tip.Options().readingActive;
    // From the unfiltered Chinese list, + then zero to three * taps must
    // reach choices 5..8. Verify actual output, not just the highlight.
    for (size_t col = 0; col < kCandidateColumns; ++col) {
        tip.Clear();
        SetWindowTextW(edit, L"");
        ReplayCode(tip, keys, edit, L"64");
        const auto unfiltered = tip.Options().items;
        const auto index = kCandidateColumns + col;
        bool reached = !tip.Options().readingActive && tip.Options().highlighted == 0 &&
                       unfiltered.size() == kCandidatePageSize &&
                       ReplayKey(tip, keys, edit, VK_ADD, 0x4e, false);
        for (size_t step = 0; step < col && reached; ++step)
            reached = ReplayKey(tip, keys, edit, VK_MULTIPLY, 0x37, false);
        reached = reached && tip.Options().items == unfiltered && !tip.Options().readingActive &&
                  tip.Options().highlighted == index &&
                  ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) &&
                  editorEquals(unfiltered[index].c_str()) && !tip.Options().codeCount;
        fwprintf(log, L"REPLAY one-hand-position-%zu=%d\n", index + 1, reached);
        numpadNav = reached && numpadNav;
    }
    tip.Clear();
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"2");
    const bool readingSpace = ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false) &&
        tip.Options().readingActive && ReplayKey(tip, keys, edit, VK_SPACE, 0x39, false, 2) &&
        !tip.Options().readingActive && tip.Options().codeCount == 1 &&
        tip.Options().preedit == L"a" && editorEquals(L"");
    fwprintf(log, L"REPLAY reading-space-no-loss=%d\n", readingSpace);
    pass = pass && readingSpace;
    // Idle numpad / * + are routed as native arrows; NumLock ON / * - + . 0 pass through natively
    tip.Clear();
    numpadNav = numpadNav &&
                ReplayKey(tip, keys, edit, VK_DIVIDE, 0x135, false) &&
                ReplayKey(tip, keys, edit, VK_MULTIPLY, 0x37, false) &&
                ReplayKey(tip, keys, edit, VK_ADD, 0x4e, false) &&
                !ReplayKey(tip, keys, edit, VK_DIVIDE, 0x135, true) &&
                !ReplayKey(tip, keys, edit, VK_MULTIPLY, 0x37, true) &&
                !ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, true) &&
                !ReplayKey(tip, keys, edit, VK_ADD, 0x4e, true) &&
                !ReplayKey(tip, keys, edit, VK_DELETE, 0x53, true) &&
                !ReplayKey(tip, keys, edit, VK_INSERT, 0x52, true);
    // 0 continuous confirm (hold-to-repeat safe, never forwards) + idle 0 inserts space (v2.0.5)
    SetWindowTextW(edit, L"");
    unsigned zeroForwarded = 0;
    ReplayCode(tip, keys, edit, L"64426");
    bool zeroConfirm = ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false, 4, false, &zeroForwarded) &&
                       zeroForwarded == 0 && editorEquals(L"你好") && tip.Options().codeCount == 0;
    ReplayCode(tip, keys, edit, L"64426");
    zeroConfirm = zeroConfirm && ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false, 0, false, &zeroForwarded) &&
                  zeroForwarded == 0 && editorEquals(L"你好你好") && tip.Options().codeCount == 0;
    const bool zeroIdleSpace = ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) &&
                               editorEquals(L"你好你好 ");
    // Numpad Enter hold-to-repeat isolation
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"64426");
    unsigned kpEnterForwarded = 0;
    const bool kpEnterConfirm = ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false, 4, false, &kpEnterForwarded) &&
                                kpEnterForwarded == 0 && editorEquals(L"你好") && tip.Options().codeCount == 0;
    const bool kpEnterIdle = !ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false, 0, false, &kpEnterForwarded) &&
                             kpEnterForwarded == 1;
    // Live pinyin <-> Chinese sync bug regression: 9894 (zu yi -> wu yi) & 38433 (dui de -> fu he)
    tip.Clear();
    ReplayCode(tip, keys, edit, L"9894");
    const auto mixed9894 = tip.Options().items;
    const bool hasMixed9894 = std::find(mixed9894.begin(), mixed9894.end(), L"足以") != mixed9894.end() &&
                              std::find(mixed9894.begin(), mixed9894.end(), L"无疑") != mixed9894.end();
    // Test page reset: move to page 2 first, then enter pinyin via Home and switch reading
    ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
    const bool onPage1 = tip.Options().page == 1;
    ReplayKey(tip, keys, edit, VK_HOME, 0x147, false);
    const auto wyIt = std::find_if(tip.Options().readings.begin(), tip.Options().readings.end(),
        [](const PinyinReading& r) { return r.spelling == "wu yi"; });
    bool pinyinSync = hasMixed9894 && onPage1 && tip.Options().readingActive && wyIt != tip.Options().readings.end();
    if (pinyinSync) {
        const size_t steps = wyIt - tip.Options().readings.begin();
        for (size_t s = 0; s < steps; ++s) ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
        const auto& filtered = tip.Options().items;
        const bool noZuYi = std::find(filtered.begin(), filtered.end(), L"足以") == filtered.end();
        const bool hasWuYi = std::find(filtered.begin(), filtered.end(), L"无疑") != filtered.end() ||
                             std::find(filtered.begin(), filtered.end(), L"五一") != filtered.end();
        pinyinSync = tip.Options().page == 0 && tip.Options().highlighted == 0 && noZuYi && hasWuYi;
        // End + forward Delete has no code to remove. A stale preview would
        // still display the filtered menu but commit the default candidate.
        const auto expected = filtered.empty() ? std::wstring() : filtered.front();
        pinyinSync = pinyinSync && !expected.empty() &&
                     ReplayKey(tip, keys, edit, VK_END, 0x14f, false) &&
                     ReplayKey(tip, keys, edit, VK_DELETE, 0x153, false);
        // Return with Down (+): filtered candidates MUST stay active
        ReplayKey(tip, keys, edit, VK_ADD, 0x4e, false);
        pinyinSync = pinyinSync && !tip.Options().readingActive && tip.Options().page == 0 &&
                     std::find(tip.Options().items.begin(), tip.Options().items.end(), L"足以") == tip.Options().items.end();
        SetWindowTextW(edit, L"");
        pinyinSync = pinyinSync && ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) &&
                     editorEquals(expected.c_str()) && !tip.Options().codeCount;
    }
    // 38433: dui de -> fu he prefix (enter pinyin via numpad .!)
    tip.Clear();
    ReplayCode(tip, keys, edit, L"38433");
    ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false); // numpad . -> Up into pinyin
    const auto fhIt = std::find_if(tip.Options().readings.begin(), tip.Options().readings.end(),
        [](const PinyinReading& r) { return r.spelling == "fu he"; });
    bool fuHeSync = fhIt != tip.Options().readings.end();
    if (fuHeSync) {
        const size_t steps = fhIt - tip.Options().readings.begin();
        for (size_t s = 0; s < steps; ++s) ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
        const auto& fhItems = tip.Options().items;
        fuHeSync = tip.Options().page == 0 &&
                   std::find(fhItems.begin(), fhItems.end(), L"对的") == fhItems.end() &&
                   std::find(fhItems.begin(), fhItems.end(), L"符合") != fhItems.end();
    }
    // Mouse click (SetCodeCaret) filters immediately too
    tip.Clear();
    ReplayCode(tip, keys, edit, L"9894");
    const auto wyClick = std::find_if(tip.Options().readings.begin(), tip.Options().readings.end(),
        [](const PinyinReading& r) { return r.spelling == "wu yi"; });
    bool clickSync = wyClick != tip.Options().readings.end() &&
                     tip.SetCodeCaret(0, wyClick - tip.Options().readings.begin()) &&
                     tip.Options().page == 0 &&
                     std::find(tip.Options().items.begin(), tip.Options().items.end(), L"足以") == tip.Options().items.end();
    // Editing code after preview restores base input cleanly without losing digits
    const bool editAfterPreview = clickSync && tip.SetCodeCaret(4) &&
                                  ReplayKey(tip, keys, edit, VK_SUBTRACT, 0x4a, false) &&
                                  tip.Options().codeCount == 3 && !tip.Options().items.empty();
    tip.Clear();
    fwprintf(log, L"REPLAY numpad-nav=%d zero-confirm=%d zero-idle-space=%d kp-enter-confirm=%d kp-enter-idle=%d pinyin-sync-9894=%d fu-he-sync=%d click-sync=%d edit-after-preview=%d\n",
             numpadNav, zeroConfirm, zeroIdleSpace, kpEnterConfirm, kpEnterIdle, pinyinSync, fuHeSync, clickSync, editAfterPreview);
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"64426");
    bool indices = ReplayKey(tip, keys, edit, '1', 0x02, false) && editorEquals(L"你好") &&
                   !ReplayKey(tip, keys, edit, '1', 0x02, false);
    SendMessageW(edit, WM_CHAR, L'1', 1);
    indices = indices && editorEquals(L"你好1");
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"64");
    const bool nextPage = ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false) && tip.Options().page == 1;
    const auto secondPage = tip.Options().items;
    indices = indices && nextPage && !secondPage.empty() &&
              ReplayKey(tip, keys, edit, '1', 0x02, false) && editorEquals(secondPage.front().c_str());
    ReplayCode(tip, keys, edit, L"64");
    for (int n = 0; n < 64 && !tip.Options().lastPage; ++n)
        ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
    const auto count = tip.Options().items.size();
    const auto pageIndex = tip.Options().page;
    indices = indices && tip.Options().lastPage && count < kCandidatePageSize &&
              ReplayKey(tip, keys, edit, '8', 0x09, false) && tip.Options().page == pageIndex &&
              tip.Options().items.size() == count && editorEquals(secondPage.front().c_str());
    tip.Clear();
    // Idle numpad . inserts 。; symbol grid navigates with . / + and confirms with 0 / Enter
    SetWindowTextW(edit, L"");
    bool punctuation = ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false) && editorEquals(L"。") &&
                       !ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false);
    ReplayKey(tip, keys, edit, VK_HOME, 0x47, false);
    punctuation = punctuation && tip.Options().items.size() == kCandidatePageSize &&
                  ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) && editorEquals(L"。？");
    ReplayKey(tip, keys, edit, VK_HOME, 0x47, false);
    ReplayKey(tip, keys, edit, VK_ADD, 0x4e, false);
    punctuation = punctuation && tip.Options().highlighted == 4 &&
                  ReplayKey(tip, keys, edit, VK_DELETE, 0x53, false) && tip.Options().highlighted == 0 &&
                  ReplayKey(tip, keys, edit, VK_RETURN, 0x11c, false) && editorEquals(L"。？？");
    ReplayCode(tip, keys, edit, L"9");
    ReplayKey(tip, keys, edit, VK_HOME, 0x47, false);
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    ReplayKey(tip, keys, edit, VK_DOWN, 0x150, false);
    punctuation = punctuation && tip.Options().page == 1;
    ReplayKey(tip, keys, edit, VK_HOME, 0x47, false);
    punctuation = punctuation && tip.Options().codeCount == 1 &&
                  ReplayKey(tip, keys, edit, VK_ESCAPE, 0x01, false) && tip.Options().codeCount == 0;
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"546486");
    const auto focusWord = [&](const wchar_t* word) {
        for (int n = 0; n < 32; ++n) {
            const auto& options = tip.Options();
            const auto match = std::find(options.items.begin(), options.items.end(), word);
            if (match != options.items.end()) {
                const size_t index = match - options.items.begin();
                for (size_t step = 0; step < kCandidatePageSize && tip.Options().highlighted < index; ++step)
                    ReplayKey(tip, keys, edit, VK_RIGHT, 0x14d, false);
                return tip.Options().highlighted == index;
            }
            if (options.lastPage) break;
            ReplayKey(tip, keys, edit, VK_NEXT, 0x151, false);
        }
        return false;
    };
    const bool partialPunctuation = focusWord(L"进") && ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) &&
        editorEquals(L"") && tip.Options().codeCount != 0 && focusWord(L"货") &&
        ReplayKey(tip, keys, edit, VK_INSERT, 0x52, false) && editorEquals(L"进货");
    tip.Clear();
    SetWindowTextW(edit, L"");
    ReplayCode(tip, keys, edit, L"546486");
    unsigned latinForwarded = 0;
    const bool partialLatin = focusWord(L"进") &&
        ReplayKey(tip, keys, edit, 'A', 0x1e, false, 3, false, &latinForwarded) &&
        !latinForwarded && editorEquals(L"") && tip.Options().codeCount &&
        !tip.Options().notice.empty() && focusWord(L"货") &&
        !ReplayKey(tip, keys, edit, 'A', 0x1e, false) && !tip.Options().codeCount &&
        editorEquals(L"进货");
    fwprintf(log, L"REPLAY partial-before-latin=%d\n", partialLatin);
    pass = pass && partialLatin;
    tip.Clear();
    fwprintf(log, L"REPLAY indexed-select-page-short-page-mix=%d keypad-symbols-punctuation=%d "
                  L"partial-punctuation-kept=%d\n", indices, punctuation, partialPunctuation);
    const RECT negativeWork = {-840, -40, -40, 560};
    const RECT edge = PlaceCandidateWindow({-70, 543, -69, 558}, {255, 115}, negativeWork, 5);
    const RECT oversized = PlaceCandidateWindow({-70, 543, -69, 558}, {1300, 700}, negativeWork, 5);
    const bool edgeOkay = edge.right == negativeWork.right && edge.bottom == 538 &&
                          EqualRect(&oversized, &negativeWork);
    MONITORINFO monitor = {sizeof(monitor)};
    bool follows = false, hidden = false;
    double uiP95 = 0;
    if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const auto work = monitor.rcWork;
        SetWindowPos(owner, nullptr, work.left + 36, work.top + 40, 590, 300,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowTextW(edit, L"第一行\r\n第二行");
        SendMessageW(edit, EM_SETSEL, 0, 0);
        ReplayCode(tip, keys, edit, L"646426");
        panel.Update(owner, tip.Options());
        const HWND live = FindCandidatePanel(owner);
        if (live) {
            RECT a = {}, b = {}, c = {};
            GetWindowRect(live, &a);
            SendMessageW(edit, EM_SETSEL, 5, 5);
            SendMessageW(live, WM_TIMER, 1, 0);
            GetWindowRect(live, &b);
            SetWindowPos(owner, nullptr, work.left + 86, work.top + 80, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            SendMessageW(live, WM_TIMER, 1, 0);
            GetWindowRect(live, &c);
            follows = b.top > a.top && c.left - b.left == 50 && c.top - b.top == 40 && GetFocus() == edit;
            LARGE_INTEGER frequency;
            if (QueryPerformanceFrequency(&frequency)) {
                LONGLONG ticks[80];
                for (auto& sample : ticks) {
                    LARGE_INTEGER begin, end;
                    QueryPerformanceCounter(&begin);
                    panel.Update(owner, tip.Options());
                    QueryPerformanceCounter(&end);
                    sample = end.QuadPart - begin.QuadPart;
                }
                std::sort(ticks, ticks + ARRAYSIZE(ticks));
                uiP95 = ticks[75] * 1e6 / frequency.QuadPart;
            }
            panel.Update(owner, Candidates{});
            hidden = !IsWindowVisible(live);
        }
        tip.Clear();
    }
    fwprintf(log, L"REPLAY ui-placement-edge=%d live-caret-and-move=%d ui-hide=%d "
                  L"ui-update-p95-us=%.1f\n", edgeOkay, follows, hidden, uiP95);
    fwprintf(log, L"REPLAY minus-code=%d held-minus=%d minus-document=%d minus-native=%d "
                  L"minus-selection=%d minus-unicode=%d legacy-edit=%d\n",
             minusCode, heldMinus, minusDocument, minusNative, minusSelection, minusUnicode, legacyEdit);
    fwprintf(log, L"REPLAY backspace=%d clear=%d main-handoff=%d highlighted=%d shortcut=%d invalid=%d "
                  L"numeric-routing=%d resume=%d grid=%d paging=%d across=%d right-wrap=%d last-row=%d last-count=%zu "
                  L"idle-editing=%d handler invocations=%u\n",
             backspace, clear, mainKeys, highlightedCommit, shortcutNoCommit, invalidNoCommit,
             toggle, resume, grid, paging, across, rightWrap, lastRow, lastCount, idleEditing, tip.Callbacks());
    pass = pass && backspace && clear && mainKeys && highlightedCommit && space &&
            enterOnlyConfirms && idleEnterNewline && shortcutNoCommit &&
           invalidNoCommit && toggle && resume && grid && paging && across && rightWrap && lastRow &&
            idleEditing && readingNavigation && readingCaret && caretEditing && clickCaret && pinyinCancel &&
            repeatErases && minusCode && heldMinus && minusDocument && minusNative && minusSelection &&
            minusUnicode && legacyEdit && numpadNav && zeroConfirm && zeroIdleSpace && kpEnterConfirm && kpEnterIdle &&
            pinyinSync && fuHeSync && clickSync && editAfterPreview &&
            edgeOkay && follows && hidden && recover &&
            indices && punctuation && partialPunctuation && contextReplay && tip.Callbacks();
    fwprintf(log, L"REPLAY %ls\n", pass ? L"PASS" : L"FAIL");
    return pass;
}

bool ProbeRichEdit(HINSTANCE instance, HWND owner, TfClientId client, FILE* log) {
    HMODULE library = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return false;
    HWND original = GetFocus();
    HWND edit = CreateWindowExW(0, L"RICHEDIT50W", L"", WS_CHILD | WS_VISIBLE,
                               4, 4, 100, 30, owner, nullptr, instance, nullptr);
    bool writable = false, readOnly = false, protectedText = false;
    ComPtr<ITfContext> context;
    if (edit && SUCCEEDED(testDocument->GetTop(&context)) && context) {
        SetFocus(edit);
        NativeSession session(instance);
        writable = GetFocus() == edit && session.Editable(context.Get(), client);
        SendMessageW(edit, EM_SETREADONLY, TRUE, 0);
        readOnly = !session.Editable(context.Get(), client);
        SendMessageW(edit, EM_SETREADONLY, FALSE, 0);
        SendMessageW(edit, EM_SETPASSWORDCHAR, L'*', 0);
        protectedText = SendMessageW(edit, EM_GETPASSWORDCHAR, 0, 0) != 0 &&
                        !session.Editable(context.Get(), client);
    }
    if (edit) DestroyWindow(edit);
    SetFocus(original);
    FreeLibrary(library);
    fwprintf(log, L"REPLAY rich-edit-writable=%d read-only-blocked=%d password-blocked=%d\n",
             writable, readOnly, protectedText);
    return writable && readOnly && protectedText;
}

int Run(HINSTANCE instance, bool replay, bool local, bool deploy, const wchar_t* preview, FILE* log) {
    RimeEngine engine;
    if (!local) {
        const bool ready = engine.Start();
        fwprintf(log, L"Rime deployment=%d\n", ready);
        if (!ready || deploy) return ready ? 0 : 2;
    }
    CTSFMainWnd host(instance);
    if (!host.Initialize(SW_SHOWNORMAL)) {
        fwprintf(log, L"TSF sample host initialization failed\n");
        return 3;
    }
    testDocument = host.ProbeDocument();
    if (!testDocument) return 3;

    HWND main = FindWindowExW(nullptr, nullptr, L"TSFMainWndClass", L"TSF Test Application");
    if (!main || GetWindowThreadProcessId(main, nullptr) != GetCurrentThreadId()) return 3;
    ComPtr<ITfKeystrokeMgr> keys;
    ComPtr<ITfMessagePump> pump;
    TfClientId client = TF_CLIENTID_NULL;
    if (FAILED(g_pThreadMgr->QueryInterface(IID_PPV_ARGS(&keys))) ||
        FAILED(g_pThreadMgr->QueryInterface(IID_PPV_ARGS(&pump))) ||
        FAILED(g_pThreadMgr->Activate(&client))) return 3;
    fwprintf(log, L"TSF thread manager active\n");
    if (local) {
        const int result = ProbeLocalProfile(keys.Get(), log);
        g_pThreadMgr->Deactivate();
        testDocument = nullptr;
        return result;
    }
    ComPtr<NineKeyTip> tip;
    tip.Attach(new NineKeyTip(engine, log));
    int result = 4;
    ComPtr<ITfClientId> clientIds;
    TfClientId probeClient = TF_CLIENTID_NULL;
    auto probeId = g_pThreadMgr->QueryInterface(IID_PPV_ARGS(&clientIds));
    if (SUCCEEDED(probeId)) probeId = clientIds->GetClientId(kProbeClient, &probeClient);
    fwprintf(log, L"TSF process-local client id=0x%08lx id=%lu\n", probeId, probeClient);
    const HRESULT activation = tip->Activate(g_pThreadMgr, SUCCEEDED(probeId) ? probeClient : client);
    if (FAILED(activation)) {
        tip->UseHostClient(client);
        fwprintf(log, L"Host adapter enabled; this is not TSF keyboard dispatch\n");
    }
    {
        // Replay/preview can run behind the invoking terminal; normal input
        // and the COM TIP always require the foreground application.
        CandidatePanel panel(!replay && !preview);
        panel.SetCaretHandler([&](size_t position, size_t reading) {
            if (tip->SetCodeCaret(position, reading)) panel.Update(main, tip->Options());
        });
        panel.SetAnchorProvider([&](RECT& rect) {
            ComPtr<ITfDocumentMgr> document;
            ComPtr<ITfContext> context;
            return SUCCEEDED(g_pThreadMgr->GetFocus(&document)) && document &&
                   SUCCEEDED(document->GetTop(&context)) && context &&
                   NativeSession::CaretRect(context.Get(), client, rect);
        });
        UpdatePanel(panel, main, tip->Options(), NumLock());
        SetFocus(main); // The sample redirects focus to its EDIT control.
        if (preview && IsEditor(GetFocus(), main)) {
            const HWND edit = GetFocus();
            MONITORINFO monitor = {sizeof(monitor)};
            const bool edge = wcscmp(preview, L"edge") == 0;
            if (GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &monitor)) {
                const auto work = monitor.rcWork;
                SetWindowPos(main, nullptr, edge ? work.right - 565 : work.left + 110,
                             edge ? work.bottom - 240 : work.top + 75,
                             edge ? 550 : 690, edge ? 225 : 365, SWP_NOACTIVATE | SWP_NOZORDER);
            }
            SetWindowTextW(edit, edge ?
                L"屏幕右下角位置测试\r\n\r\n\r\n\r\n\r\n\r\n\r\n"
                L"这一行用来观察候选框在接近屏幕右侧及底部时如何摆放：" :
                L"候选位置测试\r\n请在这里继续输入：");
            const auto end = GetWindowTextLengthW(edit);
            SendMessageW(edit, EM_SETSEL, end, end);
            ReplayCode(*tip.Get(), keys.Get(), edit, wcscmp(preview, L"long") == 0 ?
                       L"2374498394644266264426" : wcscmp(preview, L"first-key") == 0 ? L"2" : L"646426");
            if (wcscmp(preview, L"pinyin") == 0) {
                ReplayKey(*tip.Get(), keys.Get(), edit, VK_UP, 0x148, false);
                ReplayKey(*tip.Get(), keys.Get(), edit, VK_RIGHT, 0x14d, false);
            } else if (wcscmp(preview, L"caret") == 0) {
                ReplayKey(*tip.Get(), keys.Get(), edit, VK_HOME, 0x147, false);
                ReplayKey(*tip.Get(), keys.Get(), edit, VK_RIGHT, 0x14d, false, 1);
            }
            UpdatePanel(panel, main, tip->Options(), false);
        }
        if (replay) {
            HWND edit = GetFocus();
            if (IsEditor(edit, main)) {
                const bool richEdit = ProbeRichEdit(instance, main, client, log);
                const bool inserted = NativeSession::TryStandardEdit(edit, L"你好", true) ==
                                      NativeSession::EditResult::Inserted;
                SendMessageW(edit, WM_CHAR, L'A', 1);
                wchar_t actual[16] = {};
                GetWindowTextW(edit, actual, ARRAYSIZE(actual));
                const bool classicHandoff = inserted && wcscmp(actual, L"你好A") == 0;
                SetWindowTextW(edit, L"");
                fwprintf(log, L"REPLAY classic-edit-insert-and-native-character=%d\n", classicHandoff);
                result = Replay(*tip.Get(), keys.Get(), edit, log, panel) && richEdit && classicHandoff ? 0 : 5;
            } else {
                fwprintf(log, L"REPLAY aborted: sample EDIT has no focus\n");
                result = 6;
            }
        } else {
            for (;;) {
                MSG message;
                BOOL running = TRUE;
                if (tip->NativeSink()) {
                    if (FAILED(pump->GetMessageW(&message, nullptr, 0, 0, &running)) || !running)
                        break;
                } else if (GetMessageW(&message, nullptr, 0, 0) <= 0) {
                    break;
                }

                if (IsEditor(message.hwnd, main) &&
                    (IsDown(message.message) || IsUp(message.message))) {
                    const bool numeric = NumLock();
                    const bool modified = Held(VK_SHIFT) || Held(VK_CONTROL) || Held(VK_MENU) ||
                                          Held(VK_LWIN) || Held(VK_RWIN);
                    const bool eaten = Route(*tip.Get(), keys.Get(), message, numeric, modified);
                    UpdatePanel(panel, main, tip->Options(), numeric);
                    if (eaten) continue;
                }
                const bool textMessage = (message.message == WM_CHAR || message.message == WM_IME_CHAR) &&
                                         IsEditor(message.hwnd, main);
                const int before = textMessage ? GetWindowTextLengthW(message.hwnd) : 0;
                TranslateMessage(&message);
                DispatchMessageW(&message);
                if (!IsChild(main, GetFocus())) {
                    tip->Clear();
                    UpdatePanel(panel, main, tip->Options(), NumLock());
                }
                if (textMessage) {
                    // Diagnostics record acceptance, never the character value.
                    fwprintf(log, L"%llu native text message editor-length=%d->%d\n",
                             GetTickCount64(), before, GetWindowTextLengthW(message.hwnd));
                    fflush(log);
                }
            }
            result = 0;
        }
        tip->Deactivate();
    }
    g_pThreadMgr->Deactivate();
    testDocument = nullptr;
    return result;
}

int VerifyPrepared(const wchar_t* directory, FILE* log) {
    const auto user = std::wstring(directory) + L"\\prepared-probe";
    if (!CreateDirectoryW(user.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(directory, user)) {
        fwprintf(log, L"Prepared librime initialization failed\n");
        return 3;
    }
    struct Sample { const char* code; const wchar_t* simplified; const wchar_t* traditional; };
    bool pass = true;
    for (const auto& sample : {Sample{"6442662", L"你好吗", L"你好嗎"},
                               Sample{"23744", L"测试", L"測試"},
                               Sample{"98394", L"学习", L"學習"}}) {
        for (const char* key = sample.code; *key; ++key) engine.Key(*key);
        Candidates candidates;
        engine.LoadCandidates(candidates);
        const auto match = std::find(candidates.items.begin(), candidates.items.end(), sample.simplified);
        const bool noTraditional = std::find(candidates.items.begin(), candidates.items.end(),
                                             sample.traditional) == candidates.items.end();
        const bool committed = match != candidates.items.end() &&
            engine.Select(match - candidates.items.begin()) && engine.TakeCommit() == sample.simplified;
        fwprintf(log, L"Prepared %hs candidate=%ls traditional-absent=%d commit=%d\n",
                 sample.code, sample.simplified, noTraditional, committed);
        pass = pass && noTraditional && committed;
        engine.Clear();
    }
    const auto input = [&engine](const char* code) {
        engine.Clear();
        for (; *code; ++code) engine.Key(*code);
        return engine.LoadReadings(true);
    };
    const auto single = input("64");
    const auto longPhrase = input("6442662");
    const auto ambiguous = input("646426");
    const auto has = [](const std::vector<PinyinReading>& readings, const char* spelling) {
        return std::find_if(readings.begin(), readings.end(), [spelling](const PinyinReading& pinyin) {
            return pinyin.spelling == spelling;
        }) != readings.end();
    };
    fwprintf(log, L"Prepared readings 646426:");
    for (const auto& pinyin : ambiguous) fwprintf(log, L" [%ls]", pinyin.label.c_str());
    fwprintf(log, L"\n");
    const bool ordered = !ambiguous.empty() && ambiguous.front().spelling.find(' ') != std::string::npos;
    const bool distinct = std::none_of(ambiguous.begin(), ambiguous.end(), [&](const PinyinReading& pinyin) {
        return std::count_if(ambiguous.begin(), ambiguous.end(), [&](const PinyinReading& entry) {
            return pinyin.spelling == entry.spelling;
        }) != 1;
    });
    const auto prefix = std::find_if(ambiguous.begin(), ambiguous.end(), [](const PinyinReading& pinyin) {
        return pinyin.spelling == "min";
    });
    bool partial = false;
    if (prefix != ambiguous.end() && engine.ConstrainReading(*prefix)) {
        Candidates constrained;
        engine.LoadCandidates(constrained);
        const auto next = engine.LoadReadings(false);
        fwprintf(log, L"Prepared after locking min:");
        for (const auto& reading : next) fwprintf(log, L" [%ls]", reading.label.c_str());
        fwprintf(log, L"\n");
        partial = std::find(constrained.items.begin(), constrained.items.end(), L"敏感") !=
                  constrained.items.end() && !has(next, "nin hao") && has(next, "min gan");
    }
    const auto initials = input("9");
    Candidates firstKey;
    engine.LoadCandidates(firstKey);
    const bool initialCandidates = firstKey.initialLetters == L"wxyz" && firstKey.items.size() == kCandidatePageSize &&
                                   has(initials, "w") && has(initials, "x") && has(initials, "y") && has(initials, "z");
    engine.Clear();
    for (size_t i = 0; i < 9; ++i) engine.Key('9');
    Candidates unresolved;
    engine.LoadCandidates(unresolved);
    // With abbrev enabled, 999999999 yields abbreviation candidates rather than empty.
    const bool incomplete = unresolved.codeCount == 9;
    fwprintf(log, L"Prepared abbrev-999-items=%zu\n", unresolved.items.size());
    engine.Clear();
    for (const char ch : std::string("2946")) engine.Key(ch);
    Candidates abbrevProbe;
    engine.LoadCandidates(abbrevProbe);
    const auto abbrevReadings = engine.LoadReadings(false);
    const bool abbrevOk = abbrevProbe.codeCount == 4 && !abbrevProbe.items.empty() && !abbrevReadings.empty();
    fwprintf(log, L"Prepared abbrev-2946-ok=%d items=%zu readings=%zu\n",
             abbrevOk, abbrevProbe.items.size(), abbrevReadings.size());
    fwprintf(log, L"Prepared first-key-initials-and-candidates=%d\n", initialCandidates);
    const auto jinReadings = input("546486");
    const auto jin = std::find_if(jinReadings.begin(), jinReadings.end(), [](const PinyinReading& pinyin) {
        return pinyin.spelling == "jin";
    });
    bool continuing = false;
    if (jin != jinReadings.end() && engine.ConstrainReading(*jin)) {
        const auto next = engine.LoadReadings(false);
        fwprintf(log, L"Prepared after locking jin:");
        for (const auto& reading : next) fwprintf(log, L" [%ls]", reading.label.c_str());
        fwprintf(log, L"\n");
        for (size_t page = 0; page < 20; ++page) {
            Candidates words;
            engine.LoadCandidates(words);
            const auto match = std::find(words.items.begin(), words.items.end(), L"进");
            if (match != words.items.end() && engine.Select(match - words.items.begin())) {
                const auto committed = engine.TakeCommit();
                const auto remaining = engine.LoadReadings(false);
                fwprintf(log, L"Prepared after selecting 进: committed=%ls remaining-readings=%zu\n",
                         committed.c_str(), remaining.size());
                const auto suffixes = engine.LoadReadings(true);
                const auto huo = std::find_if(suffixes.begin(), suffixes.end(), [](const PinyinReading& reading) {
                    return reading.spelling == "huo" && reading.codeOffset == 3;
                });
                if (committed.empty() && !remaining.empty() && huo != suffixes.end() &&
                    engine.ConstrainReading(*huo) && has(engine.LoadReadings(false), "huo")) {
                    for (size_t suffixPage = 0; suffixPage < 20; ++suffixPage) {
                        Candidates suffix;
                        engine.LoadCandidates(suffix);
                        const auto word = std::find(suffix.items.begin(), suffix.items.end(), L"货");
                        if (word != suffix.items.end()) {
                            continuing = engine.Select(word - suffix.items.begin()) && engine.TakeCommit() == L"进货";
                            break;
                        }
                        if (suffix.lastPage || !engine.GoToPage(suffixPage + 1)) break;
                    }
                }
                break;
            }
            if (words.lastPage || !engine.GoToPage(page + 1)) break;
        }
    }
    const auto locked = input("646426");
    const auto ninHao = std::find_if(locked.begin(), locked.end(), [](const PinyinReading& reading) {
        return reading.spelling == "nin hao";
    });
    bool lockedEdit = ninHao != locked.end() && engine.ConstrainReading(*ninHao) && engine.EditCode(1, 0);
    Candidates edited;
    engine.LoadCandidates(edited);
    lockedEdit = lockedEdit && edited.codeCount == 5 && edited.preedit.find(L"HAO") != std::wstring::npos &&
                 engine.EditCode(1, '4');
    engine.LoadCandidates(edited);
    lockedEdit = lockedEdit && edited.codeCount == 6 && edited.preedit.find(L"HAO") != std::wstring::npos;
    fwprintf(log, L"Prepared edit-first-syllable-keeps-second-lock=%d\n", lockedEdit);
    const bool readings = has(single, "ni") && has(longPhrase, "ni hao ma") &&
                          has(ambiguous, "min gan") && has(ambiguous, "nin hao") &&
                          ordered && distinct && partial && initialCandidates && incomplete &&
                          continuing && lockedEdit && abbrevOk;
    fwprintf(log, L"Prepared pinyin=%d single=%d multi=%d ordered=%d distinct=%d partial=%d incomplete=%d continuous=%d\n",
              readings, has(single, "ni"), has(longPhrase, "ni hao ma"), ordered, distinct, partial, incomplete,
              continuing);
    LARGE_INTEGER frequency;
    if (QueryPerformanceFrequency(&frequency)) {
        std::vector<LONGLONG> previewTicks;
        for (unsigned run = 0; run < 25; ++run) {
            for (const char* code : {"646426", "6442662", "23744983946442662"}) {
                engine.Clear();
                for (const char* key = code; *key; ++key) {
                    engine.Key(*key);
                    Candidates candidates;
                    engine.LoadCandidates(candidates);
                    LARGE_INTEGER begin, end;
                    QueryPerformanceCounter(&begin);
                    engine.LoadReadings(false);
                    QueryPerformanceCounter(&end);
                    previewTicks.push_back(end.QuadPart - begin.QuadPart);
                }
            }
        }
        std::sort(previewTicks.begin(), previewTicks.end());
        const double p95 = previewTicks[(previewTicks.size() - 1) * 95 / 100] * 1e6 / frequency.QuadPart;
        fwprintf(log, L"Prepared first-page pinyin overhead samples=%zu p95=%.1f us\n",
                 previewTicks.size(), p95);
    }
    pass = pass && readings;
    return pass ? 0 : 4;
}

int VerifyLearning(const wchar_t* root, const wchar_t* mode, FILE* log) {
    const auto user = std::wstring(root) + L"\\learning-check";
    if (!CreateDirectoryW(user.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(root, user, true)) return 2;
    if (!wcscmp(mode, L"hold") || !wcscmp(mode, L"contend")) {
        const HANDLE held = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\NineKeyTsf-test-lease-held");
        const HANDLE release = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE,
                                          L"Local\\NineKeyTsf-test-lease-release");
        bool okay = false;
        if (held && release) {
            if (!wcscmp(mode, L"hold")) {
                okay = engine.Key('6') && SetEvent(held) &&
                       WaitForSingleObject(release, 20000) == WAIT_OBJECT_0;
            } else {
                okay = !engine.Key('6');
                SetEvent(release);
            }
        }
        if (held) CloseHandle(held);
        if (release) CloseHandle(release);
        fwprintf(log, L"Learning lease %ls=%d\n", mode, okay);
        return okay ? 0 : 5;
    }
    const auto input = [&](const char* code) {
        engine.Clear();
        for (; *code; ++code) if (!engine.Key(*code)) return false;
        return true;
    };
    const auto locate = [&](const wchar_t* text, bool select) -> int {
        for (size_t n = 0; n < 128; ++n) {
            Candidates options;
            engine.LoadCandidates(options);
            const auto match = std::find(options.items.begin(), options.items.end(), text);
            if (match != options.items.end()) {
                const size_t index = match - options.items.begin();
                if (select && !engine.Select(index)) return -1;
                return static_cast<int>(options.page * kCandidatePageSize + index);
            }
            if (options.lastPage || !engine.GoToPage(options.page + 1)) break;
        }
        return -1;
    };
    constexpr wchar_t word[] = L"拟毫";
    const PinyinReading spelling = {L"ni hao", "ni hao", 0};
    if (!input("64")) return 3;
    const int rank = locate(L"拟", false);
    if (!input("64426") || !engine.ConstrainReading(spelling)) return 3;
    const int newRank = locate(word, false);
    fwprintf(log, L"Learning %ls rank=%d compound-rank=%d (zero-based; -1 absent)\n", mode, rank, newRank);
    if (!wcscmp(mode, L"baseline")) return rank > 0 && newRank < 0 ? 0 : 4;
    if (!wcscmp(mode, L"verify")) return rank == 0 && newRank >= 0 ? 0 : 4;
    if (!wcscmp(mode, L"reject")) {
        for (int n = 0; n < 12; ++n) {
            if (!input("64")) return 3;
            const int position = locate(L"拟", false);
            if (position < 0) return 4;
            bool offered = false;
            const bool accepted = engine.Confirm(position % kCandidatePageSize, true, [&](const std::wstring& text) {
                offered = text == L"拟";
                return false;
            });
            if (accepted || !offered) return 4;
        }
        if (!input("64")) return 3;
        const int unchanged = locate(L"拟", false);
        fwprintf(log, L"Learning failed-document-confirmation: initial=%d after=%d\n", rank, unchanged);
        return unchanged == rank ? 0 : 4;
    }

    for (int repeat = 0; repeat < 12; ++repeat) {
        if (!input("64")) return 3;
        const int position = locate(L"拟", false);
        if (position < 0 || !engine.Confirm(position % kCandidatePageSize, true, [](const std::wstring& text) {
            return text == L"拟";
        })) return 4;
    }
    if (!input("64426") || !engine.ConstrainReading(spelling) || locate(L"拟", true) < 0 ||
        !engine.TakeCommit().empty())
        return 4;
    const int suffix = locate(L"毫", false);
    if (suffix < 0 || !engine.Confirm(suffix % kCandidatePageSize, true, [&](const std::wstring& text) {
        return text == word;
    })) return 4;
    if (!input("64")) return 3;
    const int after = locate(L"拟", false);
    if (!input("64426") || !engine.ConstrainReading(spelling)) return 3;
    const int learned = locate(word, false);
    fwprintf(log, L"Learning after training rank=%d compound-rank=%d\n", after, learned);
    return after < rank && after >= 0 && learned >= 0 ? 0 : 4;
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR arguments, int) {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length == ARRAYSIZE(path)) return 1;
    *wcsrchr(path, L'\\') = L'\0';
    if (!SetCurrentDirectoryW(path)) return 1;

    const bool local = wcsstr(arguments, L"--native-probe") != nullptr;
    const bool deploy = wcsstr(arguments, L"--deploy") != nullptr;
    const bool prepared = wcsstr(arguments, L"--prepared") != nullptr;
    const bool quality = wcsstr(arguments, L"--quality") != nullptr;
    const wchar_t* learning = wcsstr(arguments, L"--learning-baseline") ? L"baseline" :
                              wcsstr(arguments, L"--learning-reject") ? L"reject" :
                              wcsstr(arguments, L"--learning-train") ? L"train" :
                              wcsstr(arguments, L"--learning-verify") ? L"verify" :
                              wcsstr(arguments, L"--learning-hold") ? L"hold" :
                              wcsstr(arguments, L"--learning-contend") ? L"contend" : nullptr;
    const wchar_t* preview = wcsstr(arguments, L"--pinyin-preview") ? L"pinyin" :
                             wcsstr(arguments, L"--caret-preview") ? L"caret" :
                             wcsstr(arguments, L"--long-preview") ? L"long" :
                             wcsstr(arguments, L"--edge-preview") ? L"edge" :
                             wcsstr(arguments, L"--first-key-preview") ? L"first-key" :
                             wcsstr(arguments, L"--ui-preview") ? L"chinese" : nullptr;
    const bool replay = wcsstr(arguments, L"--replay") != nullptr ||
                        GetEnvironmentVariableW(L"NINE_KEY_REPLAY", nullptr, 0) != 0;
    const auto learningLog = learning ? std::wstring(L"learning-") + learning + L".log" : std::wstring();
    const wchar_t* logName = quality ? L"quality.log" : learning ? learningLog.c_str() : preview ? L"pinyin-preview.log" :
                             prepared ? L"prepared.log" : local ? L"native-probe.log" : deploy ? L"deploy.log" :
                             replay ? L"replay.log" : L"keyboard.log";
    FILE* log = _wfsopen(logName,
                        L"w, ccs=UTF-8", _SH_DENYWR);
    if (!log) return 1;
    int result = 1;
    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        if (quality) result = VerifyInputQuality(path, log);
        else if (learning) result = VerifyLearning(path, learning, log);
        else result = prepared ? VerifyPrepared(path, log) : Run(instance, replay, local, deploy, preview, log);
        CoUninitialize();
    }
    fwprintf(log, L"exit=%d\n", result);
    fclose(log);
    if (result && !replay && !local && !deploy && !prepared && !learning && !quality)
        MessageBoxW(nullptr, L"Probe did not start. See keyboard.log.", L"Nine-key TSF probe", MB_OK);
    return result;
}

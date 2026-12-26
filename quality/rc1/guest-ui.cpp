#include <windows.h>
#include <msctf.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include "../../src/tip_identity.h"
using Microsoft::WRL::ComPtr;

namespace {
bool guest(const wchar_t* key, const wchar_t* value) {
    wchar_t buf[128]{};
    const auto n = GetEnvironmentVariableW(key, buf, ARRAYSIZE(buf));
    return n && n < ARRAYSIZE(buf) && !wcscmp(buf, value);
}

void pump(int ms) {
    const auto stop = GetTickCount64() + ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(15);
    } while (GetTickCount64() < stop);
}

struct Target {
    PROCESS_INFORMATION process{};
    HWND main{}, edit{};
    bool browser{};
    ~Target() {
        if (!process.hProcess) return;
        // Only the empty, unsaved test document in our own new process.
        if (WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT) {
            TerminateProcess(process.hProcess, 0);
            WaitForSingleObject(process.hProcess, 2000);
        }
        CloseHandle(process.hProcess);
    }
    bool mine(HWND w) const {
        DWORD pid = 0;
        return w && GetWindowThreadProcessId(w, &pid) && pid == process.dwProcessId &&
               WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT;
    }
    bool focused() const {
        GUITHREADINFO gui{ sizeof(GUITHREADINFO) };
        if (!mine(main) || GetForegroundWindow() != main ||
            !GetGUIThreadInfo(0, &gui) || !gui.hwndFocus || !mine(gui.hwndFocus) ||
            GetAncestor(gui.hwndFocus, GA_ROOT) != main) return false;
        if (!browser) return gui.hwndFocus == edit;
        wchar_t title[128]{};
        GetWindowTextW(main, title, ARRAYSIZE(title));
        return wcsncmp(title, L"NineKeyRC-focused-", 18) == 0;
    }
    bool ready() {
        EnumWindows([](HWND w, LPARAM lp) -> BOOL {
            auto& self = *reinterpret_cast<Target*>(lp);
            if (!IsWindowVisible(w) || !self.mine(w) || GetWindow(w, GW_OWNER)) return TRUE;
            self.main = w;
            return FALSE;
        }, reinterpret_cast<LPARAM>(this));
        if (!mine(main)) return false;
        if (GetForegroundWindow() != main) SetForegroundWindow(main);
        if (!browser) {
            GUITHREADINFO gui{ sizeof(GUITHREADINFO) };
            if (!GetGUIThreadInfo(0, &gui) || !gui.hwndFocus || !mine(gui.hwndFocus)) return false;
            wchar_t cls[64]{};
            GetClassNameW(gui.hwndFocus, cls, ARRAYSIZE(cls));
            if (_wcsicmp(cls, L"Edit") && _wcsicmp(cls, L"RICHEDIT50W") && _wcsicmp(cls, L"RichEdit20W"))
                return false;
            edit = gui.hwndFocus;
        }
        return focused();
    }
    bool matches(const wchar_t* expected, const wchar_t* marker) const {
        if (!focused()) return false;
        wchar_t output[128]{};
        if (browser) {
            GetWindowTextW(main, output, ARRAYSIZE(output));
            return wcsstr(output, marker) != nullptr;
        }
        DWORD_PTR chars = 0;
        return SendMessageTimeoutW(edit, WM_GETTEXT, ARRAYSIZE(output), reinterpret_cast<LPARAM>(output),
                SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &chars) && expected == std::wstring(output);
    }
    bool key(WORD scan, bool extended = false) const {
        INPUT pair[2]{};
        for (int i = 0; i < 2; ++i) {
            pair[i].type = INPUT_KEYBOARD;
            // Use the explicit virtual key for NumLock. E0 45 by itself
            // does not reliably toggle the keyboard on hosted desktops.
            const bool lock = extended && scan == 0x45;
            pair[i].ki.wVk = lock ? VK_NUMLOCK : 0;
            pair[i].ki.wScan = scan;
            pair[i].ki.dwFlags = (lock ? 0 : KEYEVENTF_SCANCODE) | (extended ? KEYEVENTF_EXTENDEDKEY : 0) |
                                  (i ? KEYEVENTF_KEYUP : 0);
        }
        if (!focused() || SendInput(2, pair, sizeof(INPUT)) != 2) return false;
        pump(130);
        return focused();
    }
    bool typed(const wchar_t* text, const wchar_t* marker) const {
        for (int i = 0; i < 20 && focused(); ++i) {
            if (matches(text, marker)) return true;
            pump(100);
        }
        return false;
    }
};

// Restore the guest's original profile before closing the editor. Keep the
// keyboard service from remaining active in other processes during uninstall.
struct RestoreProfile {
    ITfInputProcessorProfileMgr* profiles;
    TF_INPUTPROCESSORPROFILE prior{};
    ~RestoreProfile() {
        const auto hr = profiles->ActivateProfile(prior.dwProfileType, prior.langid,
            prior.clsid, prior.guidProfile, prior.hkl,
            TF_IPPMF_FORSESSION | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
        pump(800);
        printf("RC_UI restore=%08lx\n", hr);
    }
};

int openTarget(Target& test, const std::wstring& app) {
    wchar_t base[MAX_PATH]{};
    if (!GetSystemDirectoryW(base, MAX_PATH)) return 2;
    std::wstring path = std::wstring(base) + L"\\notepad.exe";
    std::wstring args;
    if (app == L"wordpad" || app == L"chrome") {
        if (!GetEnvironmentVariableW(L"ProgramFiles", base, MAX_PATH)) return 2;
        path = std::wstring(base) + L"\\Windows NT\\Accessories\\wordpad.exe";
        if (app == L"chrome") {
            test.browser = true;
            path = std::wstring(base) + L"\\Google\\Chrome\\Application\\chrome.exe";
            if (!GetCurrentDirectoryW(MAX_PATH, base)) return 2;
            const std::wstring root(base);
            FILE* file = nullptr;
            if (_wfopen_s(&file, L"blank.html", L"wbx")) return 2;
            fputs(R"HTML(<!doctype html><meta charset=utf-8><input id=box autofocus>
<script>const box1=document.getElementById('box');
function mark(){document.title=(document.hasFocus() && document.activeElement===box1)
?'NineKeyRC-focused-'+({'':'blank','你好':'text','你好a':'latin','你好a6':'digit','你好a60':'mixed','你好a60你好':'again'}[box1.value]||'other'):'inactive'}
setInterval(mark,40);box1.focus()</script>)HTML", file);
            fclose(file);
            args = L" --no-first-run --disable-sync --disable-background-networking --disable-extensions"
                   L" --no-default-browser-check --user-data-dir=\"" + root +
                   L"\\fresh\" --app=\"file:///" + root + L"\\blank.html\"";
        }
    } else if (app != L"notepad") return 2;
    STARTUPINFOW si{ sizeof(STARTUPINFOW) };
    auto cmd = L"\"" + path + L"\"" + args;
    if (!CreateProcessW(path.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &test.process)) {
        printf("RC_UI reason=launch error=%lu\n", GetLastError());
        return 2;
    }
    CloseHandle(test.process.hThread);
    test.process.hThread = nullptr;
    // A browser with a new profile can take longer than either native editor.
    // Wait for both the foreground control and the local page's blank marker.
    const auto started = GetTickCount64();
    const auto timeout = test.browser ? 20000u : 6000u;
    do {
        if (test.ready() && test.matches(L"", L"blank")) {
            printf("RC_UI ready_ms=%llu\n", GetTickCount64() - started);
            return 0;
        }
        if (WaitForSingleObject(test.process.hProcess, 0) != WAIT_TIMEOUT) break;
        pump(100);
    } while (GetTickCount64() - started < timeout);
    printf("RC_UI reason=no-focused-empty-control owned=%d foreground=%d elapsed_ms=%llu\n",
           test.mine(test.main), test.main && test.main == GetForegroundWindow(), GetTickCount64() - started);
    return 2;
}

bool menuVisible(const Target& test) {
    // Same owner, window class and extended styles as CandidatePanel::Attach.
    HWND w = nullptr;
    while ((w = FindWindowExW(nullptr, w, L"STATIC", nullptr)) != nullptr) {
        constexpr LONG flags = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        if (test.mine(w) && GetWindow(w, GW_OWNER) == test.main && IsWindowVisible(w) &&
            (GetWindowLongW(w, GWL_EXSTYLE) & flags) == flags) return true;
    }
    return false;
}

int switchEditors(Target& note, Target& pad) {
    Target* editors[]{&note, &pad};
    std::wstring expected[2];
    for (int i = 0; i < 8; ++i) {
        auto& here = *editors[i % 2];
        auto& next = *editors[1 - i % 2];
        auto& text = expected[i % 2];
        if (!here.focused() || !next.mine(next.main)) return 2;
        if (!here.matches(text.c_str(), L"") || menuVisible(here) || menuVisible(next)) {
            printf("RC_SWITCH step=%d reason=stale-state\n", i);
            return 1;
        }
        // A stale composition would commit before this letter. Reclaim the
        // learning lease for a fresh full word, then leave "64" unfinished.
        if (!here.key(0x1e)) return 2;
        text += L"a";
        if (!here.typed(text.c_str(), L"")) return here.focused() ? 1 : 2;
        if (i < 6) {
            constexpr WORD scans[]{0x4d,0x4b,0x4b,0x48,0x4d,0x52};
            for (WORD key : scans) if (!here.key(key)) return 2;
            text += L"你好";
            if (!here.typed(text.c_str(), L"")) return here.focused() ? 1 : 2;
            if (!here.key(0x4d) || !here.key(0x4b)) return 2;
            for (int j = 0; j < 20 && !menuVisible(here); ++j) pump(50);
            if (!menuVisible(here) || !here.matches(text.c_str(), L"")) {
                printf("RC_SWITCH step=%d reason=missing-preedit-or-early-write\n", i);
                return 1;
            }
        }
        if (i == 7) break;
        if (!here.focused() || !next.mine(next.main)) return 2;
        SetForegroundWindow(next.main);
        for (int j = 0; j < 30 && !next.focused(); ++j) pump(50);
        if (!next.focused()) {
            printf("RC_SWITCH step=%d reason=foreground-denied\n", i);
            return 2;
        }
        for (int j = 0; j < 20 && menuVisible(here); ++j) pump(50);
        printf("RC_SWITCH step=%d pending=%d hidden=%d\n", i, i < 6, !menuVisible(here));
    }
    puts("RC_SWITCH held=6 commits=6 checked_returns=6");
    return 0;
}

int probe(const std::wstring& app) {
    const bool switching = app == L"focus";
    Target test, pad;
    if (switching && openTarget(pad, L"wordpad")) return 2;
    if (openTarget(test, switching ? L"notepad" : app)) return 2;

    ComPtr<ITfInputProcessorProfiles> langs;
    ComPtr<ITfInputProcessorProfileMgr> profiles;
    if (FAILED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&langs))) || FAILED(langs.As(&profiles))) return 2;
    RestoreProfile restore{ profiles.Get() };
    if (profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &restore.prior) != S_OK ||
        restore.prior.clsid == kNineKeyClass) {
        restore.prior.dwProfileType = TF_PROFILETYPE_KEYBOARDLAYOUT;
        restore.prior.langid = 0x0409;
        restore.prior.clsid = GUID_NULL;
        restore.prior.guidProfile = GUID_NULL;
        restore.prior.hkl = LoadKeyboardLayoutW(L"00000409", 0);
    }
    const auto layout = LoadKeyboardLayoutW(L"00000804", KLF_ACTIVATE);
    if (layout && test.focused())
        PostMessageW(test.main, WM_INPUTLANGCHANGEREQUEST, 0, reinterpret_cast<LPARAM>(layout));
    pump(250);
    const auto change = langs->ChangeCurrentLanguage(kNineKeyLanguage);
    const auto activate = profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, kNineKeyLanguage,
        kNineKeyClass, kNineKeyProfile, nullptr, TF_IPPMF_FORSESSION | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
    pump(850);
    const auto language = LOWORD(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(GetWindowThreadProcessId(test.main, nullptr))));
    TF_INPUTPROCESSORPROFILE active{};
    const auto lookup = profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &active);
    const bool matched = lookup == S_OK && active.clsid == kNineKeyClass && active.guidProfile == kNineKeyProfile;
    printf("RC_UI lang=%04x change=%08lx activate=%08lx driverProfile=%d\n", language, change, activate, matched);
    if (activate != S_OK || !matched || !test.focused() ||
        ((GetKeyState(VK_NUMLOCK) & 1) && !test.key(0x45, true))) {
        puts("RC_UI reason=activation-or-keyboard");
        return 2;
    }
    if (switching) return switchEditors(test, pad);
    // Physical numpad 6,4,4,8,6,0 then main 'a' and NumLock-on 6,0.
    constexpr WORD scans[]{0x4d,0x4b,0x4b,0x48,0x4d,0x52};
    for (WORD scan : scans) if (!test.key(scan)) return 2;
    if (!test.typed(L"你好", L"text")) {
        puts("RC_UI chinese=0");
        return test.focused() && matched && language == kNineKeyLanguage ? 1 : 2;
    }
    puts("RC_UI chinese=1");
    if (!test.key(0x4d) || !test.key(0x01) || !test.key(0x1e)) {
        puts("RC_UI reason=escape-or-focus");
        return 2;
    }
    if (!test.typed(L"你好a", L"latin")) {
        puts("RC_UI cancel_english=0");
        return test.focused() ? 1 : 2;
    }
    puts("RC_UI cancel_english=1");
    // GetKeyState reflects the driver's queue, not the foreground app's.
    // Observe the actual field after a toggled pair instead.
    if (!test.key(0x45, true) || !test.key(0x4d)) return 2;
    const bool firstDigit = test.typed(L"你好a6", L"digit");
    printf("RC_UI numeric_first=%d\n", firstDigit);
    if (!firstDigit) return test.focused() ? 1 : 2;
    if (!test.key(0x52) ||
        !test.key(0x45, true)) { puts("RC_UI reason=numeric-or-focus"); return 2; }
    if (!test.typed(L"你好a60", L"mixed")) {
        puts("RC_UI numeric=0");
        return test.focused() ? 1 : 2;
    }
    puts("RC_UI numeric=1");
    // Encode again, erase and replace the last digit, confirm with keypad Enter.
    constexpr WORD retry[]{0x4d, 0x4b, 0x4b, 0x48, 0x4d, 0x4a, 0x4d};
    for (WORD scan : retry)
        if (!test.key(scan)) return 2;
    if (!test.key(0x1c, true)) return 2;
    const bool ok = test.typed(L"你好a60你好", L"again");
    printf("RC_UI resumed_backspace_enter=%d\n", ok);
    return ok ? 0 : test.focused() ? 1 : 2;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || !guest(L"GITHUB_ACTIONS", L"true") || !guest(L"RUNNER_ENVIRONMENT", L"github-hosted") ||
        !guest(L"GITHUB_REPOSITORY", L"strNull/NineKeyTsf") ||
        (!guest(L"GITHUB_REF", L"refs/heads/qa/rc1-acceptance") &&
         !guest(L"GITHUB_REF", L"refs/heads/qa/rc2-acceptance")))
        return 2;
    const auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) { puts("RC_UI reason=no-input-desktop"); return 2; }
    CloseDesktop(desktop);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    const int result = probe(argv[1]);
    CoUninitialize();
    return result;
}

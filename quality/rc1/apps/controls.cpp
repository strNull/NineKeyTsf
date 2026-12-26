#include <windows.h>
#include <imm.h>
#include <cstdio>
#include "native_session.h"
#include "nine_key_tip.h"
#include "TSFWnd.h"
#include "globals.h"

using Microsoft::WRL::ComPtr;
using Result = NativeSession::EditResult;

// A separate, non-input desktop. The tests call the adapter directly without
// registering a TIP, generating system keystrokes or using the clipboard.
namespace {
unsigned checks = 0, failures = 0;
void check(bool passed, const char* name) {
    ++checks;
    if (!passed) {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

bool equals(HWND edit, const wchar_t* expected) {
    wchar_t actual[128]{};
    GetWindowTextW(edit, actual, ARRAYSIZE(actual));
    return wcscmp(actual, expected) == 0;
}

void controls(HWND owner, const wchar_t* type, bool classic) {
    const DWORD style = WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL;
    HWND edit = CreateWindowExW(0, type, L"", style, 0, 0, 400, 32, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    std::printf("class=%ls\n", type);
    check(edit != nullptr, "create");
    if (!edit) return;
    SetFocus(edit);
    check(GetFocus() == edit, "local focus");
    SetWindowTextW(edit, L"abc");
    SendMessageW(edit, EM_SETSEL, 1, 1);
    check(NativeSession::EditCaret(edit) == 1, "caret");
    SendMessageW(edit, EM_SETSEL, 1, 2);
    check(NativeSession::EditCaret(edit) == -1, "selection invalidates anchor");
    const auto result = NativeSession::TryStandardEdit(edit, L"你好", true);
    if (classic) {
        check(result == Result::Inserted && equals(edit, L"a你好c"), "selection replacement");
        check(NativeSession::EditCaret(edit) == 3, "caret after replacement");
        SendMessageW(edit, WM_CHAR, L'x', 1);
        check(equals(edit, L"a你好xc"), "native Latin handoff");
        SendMessageW(edit, EM_SETSEL, 1, 4);
        check(NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"ac"), "delete range");
        check(SendMessageW(edit, EM_UNDO, 0, 0) && equals(edit, L"a你好xc"), "undo");
        SetWindowTextW(edit, L"abc");
        SendMessageW(edit, EM_LIMITTEXT, 3, 0);
        SendMessageW(edit, EM_SETSEL, 1, 2);
        check(NativeSession::TryStandardEdit(edit, L"\U0001f600", true) == Result::Rejected &&
              equals(edit, L"abc"), "reject partial surrogate");
        check(NativeSession::TryStandardEdit(edit, L"中", true) == Result::Inserted &&
              equals(edit, L"a中c"), "rejected write preserved selection");
    } else {
        check(result == Result::UseTsf && !NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"abc"),
              "no classic fallback on RichEdit");
    }
    SetWindowTextW(edit, L"abc");
    SendMessageW(edit, EM_SETSEL, 2, 2);
    SendMessageW(edit, EM_SETREADONLY, TRUE, 0);
    check(NativeSession::EditCaret(edit) == -1 &&
          NativeSession::TryStandardEdit(edit, L"试", true) != Result::Inserted &&
          !NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"abc"), "read-only");
    SendMessageW(edit, EM_SETREADONLY, FALSE, 0);
    SendMessageW(edit, EM_SETPASSWORDCHAR, L'*', 0);
    check(SendMessageW(edit, EM_GETPASSWORDCHAR, 0, 0) == L'*' &&
          NativeSession::EditCaret(edit) == -1 &&
          NativeSession::TryStandardEdit(edit, L"试", true) != Result::Inserted &&
          !NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"abc"), "password");
    SendMessageW(edit, EM_SETPASSWORDCHAR, 0, 0);
    SetFocus(owner);
    check(GetFocus() == owner && NativeSession::EditCaret(edit) == -1 &&
          NativeSession::TryStandardEdit(edit, L"试", true) == Result::Rejected &&
          !NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"abc"), "stale target");
    DestroyWindow(edit);
}

void classicChecks(HWND owner) {
    HWND edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOHSCROLL,
                                0, 0, 400, 96, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    check(edit != nullptr, "create multiline");
    if (!edit) return;
    SetFocus(edit);
    SetWindowTextW(edit, L"甲\U0001f600\r\n");
    SendMessageW(edit, EM_SETSEL, 5, 5);
    check(NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"甲\U0001f600"), "CRLF");
    check(NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"甲"), "UTF-16 pair");
    SendMessageW(edit, EM_SETSEL, 0, 0);
    check(!NativeSession::BackspaceStandardEdit(edit) && equals(edit, L"甲"), "start of document");
    for (const unsigned limit : {3u, 4u, 5u}) {
        SetWindowTextW(edit, L"abc");
        SendMessageW(edit, EM_SETSEL, 3, 3);
        SendMessageW(edit, EM_LIMITTEXT, limit, 0);
        const auto result = NativeSession::TryStandardEdit(edit, L"你好", true);
        std::printf("limit=%u accepted=%d final_length=%d\n", limit, result == Result::Inserted, GetWindowTextLengthW(edit));
        if (limit == 5) check(result == Result::Inserted && equals(edit, L"abc你好"), "exact fit");
        else check(result == Result::Rejected && equals(edit, L"abc"), "insufficient room must preserve input");
    }
    SendMessageW(edit, EM_LIMITTEXT, 3, 0);
    SetWindowTextW(edit, L"abc");
    SendMessageW(edit, EM_SETSEL, 1, 3);
    check(NativeSession::TryStandardEdit(edit, L"你好", true) == Result::Inserted && equals(edit, L"a你好"),
          "selection frees space");
    DestroyWindow(edit);
}

bool sample(const wchar_t* root, TfClientId client) {
    wchar_t directory[MAX_PATH]{};
    const auto size = GetFullPathNameW(L"profile", ARRAYSIZE(directory), directory, nullptr);
    if (!size || size >= ARRAYSIZE(directory) || !CreateDirectoryW(directory, nullptr)) return false;
    RimeEngine engine;
    if (!engine.StartPrepared(root, directory, true)) return false;
    CTSFMainWnd app(GetModuleHandleW(nullptr));
    if (!app.Initialize(SW_HIDE) || !app.ProbeDocument()) return false;
    const HWND main = FindWindowExW(nullptr, nullptr, L"TSFMainWndClass", L"TSF Test Application");
    if (!main || GetWindowThreadProcessId(main, nullptr) != GetCurrentThreadId()) return false;
    SetFocus(main);
    const HWND edit = GetFocus();
    if (!edit || !IsChild(main, edit)) return false;
    ComPtr<ITfContext> context;
    if (FAILED(g_pThreadMgr->SetFocus(app.ProbeDocument())) ||
        FAILED(app.ProbeDocument()->GetTop(&context)) || !context) return false;
    ComPtr<NineKeyTip> tip;
    tip.Attach(new NineKeyTip(engine, nullptr));
    tip->Activate(g_pThreadMgr, client);
    tip->UseHostClient(client);
    const auto key = [&](WPARAM vk, unsigned scan) {
        MSG m{};
        m.hwnd = edit;
        m.message = WM_KEYDOWN;
        m.wParam = vk;
        m.lParam = (scan << 16) | 1;
        tip->Observe(m, false, false);
        BOOL eaten = FALSE;
        tip->OnTestKeyDown(context.Get(), vk, m.lParam, &eaten);
        if (eaten) tip->OnKeyDown(context.Get(), vk, m.lParam, &eaten);
        BOOL up = FALSE;
        tip->OnKeyUp(context.Get(), vk, m.lParam | 0xc0000000, &up);
        return eaten != FALSE;
    };
    const auto prepare = [&](unsigned limit) {
        tip->Clear();
        SetWindowTextW(edit, L"abc");
        SendMessageW(edit, EM_SETSEL, 3, 3);
        SendMessageW(edit, EM_LIMITTEXT, limit, 0);
        // Physical keypad 6 4 4 8 6.
        bool handled = key(VK_RIGHT, 0x4d);
        for (int i = 0; i < 2; ++i) handled = key(VK_LEFT, 0x4b) && handled;
        check(handled && key(VK_UP, 0x48) && key(VK_RIGHT, 0x4d) && !tip->Options().items.empty() &&
              tip->Options().items.front() == L"你好", "prepare candidate");
    };
    for (const bool latin : {false, true}) {
        for (const unsigned limit : {3u, 4u, 5u}) {
            prepare(limit);
            const bool consumed = latin ? key('X', 0x2d) : key(VK_INSERT, 0x52);
            std::printf("TSF latin=%d limit=%u final_length=%d pending=%zu consumed=%d\n",
                        latin, limit, GetWindowTextLengthW(edit), tip->Options().codeCount, consumed);
            if (limit < 5) {
                check(consumed && equals(edit, L"abc") && tip->Options().codeCount == 5 &&
                      !tip->Options().notice.empty(), "reject short field without losing preedit");
                SendMessageW(edit, EM_LIMITTEXT, 16, 0);
                check(key(VK_INSERT, 0x52) && equals(edit, L"abc你好") && !tip->Options().codeCount,
                      "single retry");
            } else check(consumed == !latin && equals(edit, L"abc你好") && !tip->Options().codeCount,
                         "TSF exact fit");
        }
    }
    prepare(5);
    check(key(VK_HOME, 0x47) && key(VK_INSERT, 0x52) && equals(edit, L"abc") &&
          tip->Options().codeCount == 5, "punctuation cannot be truncated");
    SendMessageW(edit, EM_LIMITTEXT, 6, 0);
    check(key(VK_INSERT, 0x52) && equals(edit, L"abc你好？") && !tip->Options().codeCount,
          "retry with exactly one punctuation mark");
    prepare(4);
    check(key(VK_RETURN, 0x11c) && equals(edit, L"abc") && tip->Options().codeCount == 5,
          "rejected Enter stays consumed");
    check(key(VK_ESCAPE, 0x01) && equals(edit, L"abc") && !tip->Options().codeCount,
          "cancel after refusal");
    tip->Deactivate();
    return true;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    GUID id{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, ARRAYSIZE(name))) return 2;
    HDESK desktop = CreateDesktopW(name, nullptr, nullptr, 0,
        DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS, nullptr);
    BOOL active = TRUE;
    if (!desktop || !SetThreadDesktop(desktop) ||
        !GetUserObjectInformationW(desktop, UOI_IO, &active, sizeof(active), nullptr) ||
        active || !ImmDisableIME(0)) {
        std::printf("No isolated test desktop, error=%lu\n", GetLastError());
        return 2;
    }
    const bool replay = !wcscmp(argv[1], L"--replay");
    if (!replay) {
        HWND owner = CreateWindowExW(0, L"STATIC", L"RC controls", WS_POPUP, 0, 0, 480, 200,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!owner) return 2;
        HMODULE rich2 = LoadLibraryExW(L"riched20.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        HMODULE rich4 = LoadLibraryExW(L"msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        controls(owner, L"EDIT", true);
        controls(owner, L"RichEdit20W", false);
        controls(owner, L"RICHEDIT50W", false);
        classicChecks(owner);
        DestroyWindow(owner);
        if (rich4) FreeLibrary(rich4);
        if (rich2) FreeLibrary(rich2);
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    ComPtr<ITfThreadMgrEx> manager;
    TfClientId client = TF_CLIENTID_NULL;
    if (FAILED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager))) ||
        FAILED(manager->ActivateEx(&client, TF_TMAE_SECUREMODE | TF_TMAE_NOACTIVATETIP |
                                  TF_TMAE_NOACTIVATEKEYBOARDLAYOUT))) {
        manager.Reset();
        CoUninitialize();
        return 2;
    }
    if (replay) {
        // Reuse the real host entry point in a second process. Keep its own
        // synthetic keyboard trace and freshly deployed profile in scratch.
        wchar_t args[] = L"--replay";
        check(wWinMain(GetModuleHandleW(nullptr), nullptr, args, SW_SHOWNORMAL) == 0, "host replay");
    } else check(sample(argv[1], client), "TSF sample");
    manager->Deactivate();
    manager.Reset();
    CoUninitialize();
    // The process exits on the same private desktop. Windows releases the
    // desktop handle when the last attached thread exits.
    std::printf("checks=%u failures=%u\n", checks, failures);
    return failures ? 1 : 0;
}

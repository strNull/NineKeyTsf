#include <windows.h>
#include <initguid.h>
#include <inputscope.h>
#include <share.h>
#include <shlobj.h>
#include <uiautomation.h>
#include <limits>
#include <new>
#include <wrl/client.h>
#include "native_session.h"

using Microsoft::WRL::ComPtr;

namespace {
bool IsStandardEdit(HWND window) {
    wchar_t name[32] = {};
    return window && GetClassNameW(window, name, ARRAYSIZE(name)) &&
           _wcsicmp(name, L"Edit") == 0;
}

bool IsRichEdit(HWND window) {
    wchar_t name[32] = {};
    if (!GetClassNameW(window, name, ARRAYSIZE(name))) return false;
    return _wcsicmp(name, L"RichEdit20W") == 0 ||
           _wcsicmp(name, L"RICHEDIT50W") == 0 ||
           _wcsicmp(name, L"RichEditD2DPT") == 0;
}

bool IsUnprotectedEdit(HWND window) {
    return !(GetWindowLongPtrW(window, GWL_STYLE) & (ES_PASSWORD | ES_READONLY)) &&
           !SendMessageW(window, EM_GETPASSWORDCHAR, 0, 0);
}

bool IsWritableStandardEdit(HWND window) {
    return IsStandardEdit(window) && IsUnprotectedEdit(window);
}

bool IsOpenCodeDesktop() {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return false;
    const auto name = wcsrchr(path, L'\\');
    return name && _wcsicmp(name + 1, L"opencode-desktop.exe") == 0;
}

bool ReadFocusedAccessibleEdit(DWORD process) {
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationValuePattern> value;
    int owner = 0;
    CONTROLTYPEID type = 0;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))) ||
        FAILED(automation->GetFocusedElement(&element)) || !element ||
        FAILED(element->get_CurrentProcessId(&owner)) || static_cast<DWORD>(owner) != process ||
        FAILED(element->get_CurrentControlType(&type)) || type != UIA_EditControlTypeId)
        return false;

    // Require an explicit non-password result; do not infer it from a missing
    // property. The value pattern is queried only for its read-only flag.
    VARIANT password;
    VariantInit(&password);
    const bool ordinary = SUCCEEDED(element->GetCurrentPropertyValueEx(UIA_IsPasswordPropertyId, TRUE, &password)) &&
                          password.vt == VT_BOOL && password.boolVal == VARIANT_FALSE;
    VariantClear(&password);
    BOOL readOnly = TRUE;
    return ordinary && SUCCEEDED(element->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value))) &&
           value && SUCCEEDED(value->get_CurrentIsReadOnly(&readOnly)) && !readOnly;
}

struct AccessibleEditProbe {
    HANDLE completed = nullptr;
    HMODULE module = nullptr;
    DWORD process = 0;
    LONG refs = 1;
    bool editable = false;

    void Release() {
        if (InterlockedDecrement(&refs) != 0) return;
        if (completed) CloseHandle(completed);
        delete this;
    }
};

LONG accessibilityWorker = 0;

DWORD WINAPI CheckAccessibleEdit(void* parameter) {
    auto* probe = static_cast<AccessibleEditProbe*>(parameter);
    HMODULE module = probe->module;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(init)) {
        probe->editable = ReadFocusedAccessibleEdit(probe->process);
        CoUninitialize();
    }
    SetEvent(probe->completed);
    probe->Release();
    InterlockedExchange(&accessibilityWorker, 0);
    FreeLibraryAndExitThread(module, 0);
}

bool CheckOpenCodeEdit(HWND focus) {
    if (!IsOpenCodeDesktop() || InterlockedCompareExchange(&accessibilityWorker, 1, 0) != 0)
        return false;
    auto* probe = new (std::nothrow) AccessibleEditProbe;
    if (!probe) {
        InterlockedExchange(&accessibilityWorker, 0);
        return false;
    }
    probe->completed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    GetWindowThreadProcessId(focus, &probe->process);
    if (!probe->completed || !probe->process ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<LPCWSTR>(&CheckAccessibleEdit), &probe->module)) {
        probe->Release();
        InterlockedExchange(&accessibilityWorker, 0);
        return false;
    }
    // UI Automation can call back into WebView2. Keep it off this TSF UI
    // thread, and hold the DLL reference if the provider outlives the wait.
    probe->refs = 2;
    HANDLE worker = CreateThread(nullptr, 0, CheckAccessibleEdit, probe, 0, nullptr);
    if (!worker) {
        FreeLibrary(probe->module);
        probe->refs = 1;
        probe->Release();
        InterlockedExchange(&accessibilityWorker, 0);
        return false;
    }
    CloseHandle(worker);
    DWORD resolved = 0;
    const HRESULT wait = CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS | COWAIT_DISPATCH_WINDOW_MESSAGES,
                                                 100, 1, &probe->completed, &resolved);
    const bool editable = wait == S_OK && probe->editable && GetFocus() == focus;
    probe->Release();
    return editable;
}

bool CompartmentFlag(IUnknown* object, REFGUID id) {
    ComPtr<ITfCompartmentMgr> manager;
    ComPtr<ITfCompartment> compartment;
    VARIANT value;
    VariantInit(&value);
    const bool flag = SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&manager))) &&
        SUCCEEDED(manager->GetCompartment(id, &compartment)) &&
        SUCCEEDED(compartment->GetValue(&value)) && value.vt == VT_I4 && value.lVal;
    VariantClear(&value);
    return flag;
}

class ScopeRead final : public ITfEditSession {
public:
    explicit ScopeRead(ITfContext* context) : context_(context) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_ITfEditSession) return E_NOINTERFACE;
        *out = static_cast<ITfEditSession*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG refs = --refs_;
        if (!refs) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE DoEditSession(TfEditCookie cookie) override {
        TF_SELECTION selection = {};
        ULONG fetched = 0;
        if (FAILED(context_->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched))
            || fetched != 1) return E_FAIL;
        ComPtr<ITfRange> range;
        range.Attach(selection.range);
        ComPtr<ITfReadOnlyProperty> property;
        VARIANT value;
        VariantInit(&value);
        if (SUCCEEDED(context_->GetAppProperty(GUID_PROP_INPUTSCOPE, &property)) && property &&
            SUCCEEDED(property->GetValue(cookie, range.Get(), &value)) &&
            value.vt == VT_UNKNOWN && value.punkVal) {
            ComPtr<ITfInputScope> scope;
            if (SUCCEEDED(value.punkVal->QueryInterface(IID_PPV_ARGS(&scope)))) {
                InputScope* items = nullptr;
                UINT count = 0;
                if (SUCCEEDED(scope->GetInputScopes(&items, &count)) && count) {
                    declared = true;
                    for (UINT i = 0; i < count; ++i) {
                        // Password, numeric-only and explicit private scopes should not start T9.
                        switch (items[i]) {
                        case IS_PASSWORD: case IS_NUMERIC_PASSWORD: case IS_NUMERIC_PIN:
                        case IS_DIGITS: case IS_NUMBER: case IS_PRIVATE:
                            blocked = true;
                            break;
                        default:
                            break;
                        }
                    }
                }
                CoTaskMemFree(items);
            }
        }
        VariantClear(&value);
        return S_OK;
    }
    bool declared = false;
    bool blocked = false;
private:
    ULONG refs_ = 1;
    ComPtr<ITfContext> context_;
};

class CaretRead final : public ITfEditSession {
public:
    explicit CaretRead(ITfContext* context) : context_(context) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_ITfEditSession) return E_NOINTERFACE;
        *out = static_cast<ITfEditSession*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto refs = --refs_;
        if (!refs) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE DoEditSession(TfEditCookie cookie) override {
        TF_SELECTION selection = {};
        ULONG fetched = 0;
        const HRESULT hr = context_->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
        if (FAILED(hr) || fetched != 1 || !selection.range) return S_FALSE;
        ComPtr<ITfRange> range;
        range.Attach(selection.range);
        const auto anchor = selection.style.ase == TF_AE_START ? TF_ANCHOR_START : TF_ANCHOR_END;
        if (FAILED(range->Collapse(cookie, anchor))) return S_FALSE;
        ComPtr<ITfContextView> view;
        if (FAILED(context_->GetActiveView(&view)) || !view) return S_FALSE;
        BOOL clipped = FALSE;
        if (FAILED(view->GetTextExt(cookie, range.Get(), &rect, &clipped)) ||
            clipped || rect.bottom <= rect.top || rect.left > rect.right) return S_FALSE;
        return S_OK;
    }
    RECT rect = {};
private:
    ULONG refs_ = 1;
    ComPtr<ITfContext> context_;
};
}

NativeSession::NativeSession(HMODULE module) {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return;
    directory_.assign(path, length);
    directory_.resize(directory_.find_last_of(L'\\'));
    nativeDirectory_ = directory_ + L"\\native";
    wchar_t local[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, nullptr,
                                SHGFP_TYPE_CURRENT, local))) return;
    auto base = std::wstring(local) + L"\\NineKeyTsf";
    if (!CreateDirectoryW(base.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return;
    profileDirectory_ = base + L"\\profile";
    if (GetFileAttributesW((directory_ + L"\\installed-runtime.ini").c_str()) != INVALID_FILE_ATTRIBUTES) {
        nativeDirectory_ = base + L"\\native";
    }
    const auto name = std::to_wstring(GetCurrentProcessId()) + L"-" +
                      std::to_wstring(GetCurrentThreadId()) + L"-" + std::to_wstring(GetTickCount64());
    CreateDirectoryW(nativeDirectory_.c_str(), nullptr);
    log = _wfsopen((nativeDirectory_ + L"\\tip-" + name + L".log").c_str(), L"w, ccs=UTF-8", _SH_DENYWR);
    if (log) setvbuf(log, nullptr, _IONBF, 0);
}

NativeSession::~NativeSession() {
    if (log) fclose(log);
}

bool NativeSession::CaretRect(ITfContext* context, TfClientId client, RECT& rect) {
    if (!context || client == TF_CLIENTID_NULL) return false;
    ComPtr<CaretRead> read;
    read.Attach(new CaretRead(context));
    HRESULT result = E_FAIL;
    if (context->RequestEditSession(client, read.Get(), TF_ES_SYNC | TF_ES_READ, &result) != S_OK ||
        result != S_OK) return false;
    rect = read->rect;
    return true;
}

bool NativeSession::Start() {
    if (!log) return false;
    if (!CreateDirectoryW(profileDirectory_.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    const bool ready = engine.StartPrepared(directory_, profileDirectory_, true);
    fwprintf(log, L"TIP prepared librime=%d\n", ready);
    return ready;
}

bool NativeSession::Editable(ITfContext* context, TfClientId client) const {
    allowsLearning_ = false;
    const auto deny = [this](const wchar_t* reason) {
        if (log) fwprintf(log, L"TIP input unavailable: %ls\n", reason);
        return false;
    };
    TF_STATUS status = {};
    if (!context || FAILED(context->GetStatus(&status))) return deny(L"context-status");
    if ((status.dwDynamicFlags & TF_SD_READONLY) ||
        CompartmentFlag(context, GUID_COMPARTMENT_KEYBOARD_DISABLED) ||
        CompartmentFlag(context, GUID_COMPARTMENT_EMPTYCONTEXT)) return deny(L"context-disabled");

    const HWND focus = GetFocus();
    if (!focus) return deny(L"no-focus");
    const bool windowsEdit = IsStandardEdit(focus) || IsRichEdit(focus);
    if (windowsEdit && !IsUnprotectedEdit(focus)) return deny(L"protected-edit");
    ComPtr<ScopeRead> read;
    read.Attach(new ScopeRead(context));
    HRESULT outcome = E_FAIL;
    const HRESULT request = context->RequestEditSession(client, read.Get(), TF_ES_SYNC | TF_ES_READ, &outcome);
    if (FAILED(request) || FAILED(outcome)) return deny(L"selection-unavailable");
    if (read->blocked) return deny(L"protected-input-scope");
    if (windowsEdit || read->declared) {
        allowsLearning_ = true;
        return true;
    }
    return CheckOpenCodeEdit(focus) || deny(L"unknown-input-scope");
}

bool NativeSession::InsertStandardEdit(HWND window, const std::wstring& text) {
    if (!window || GetFocus() != window || !IsWindowUnicode(window) ||
        GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        !IsWritableStandardEdit(window)) return false;
    SendMessageW(window, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
    return true;
}

bool NativeSession::SendNavigationKey(WORD vk) {
    if (vk != VK_LEFT && vk != VK_RIGHT && vk != VK_UP && vk != VK_DOWN) return false;
    const WORD scan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = vk;
    inputs[0].ki.wScan = scan;
    inputs[0].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = vk;
    inputs[1].ki.wScan = scan;
    inputs[1].ki.dwFlags = KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP;
    return SendInput(2, inputs, sizeof(INPUT)) == 2;
}

bool NativeSession::BackspaceStandardEdit(HWND window) {
    // A classic Edit can expose only an IMM transitory buffer to TSF.
    // Use its own undoable text command, restricted to the focused control.
    if (!window || GetFocus() != window || !IsWindowUnicode(window) ||
        GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        !IsWritableStandardEdit(window)) return false;

    DWORD start = 0, end = 0;
    SendMessageW(window, EM_GETSEL, reinterpret_cast<WPARAM>(&start),
                 reinterpret_cast<LPARAM>(&end));
    if (start == end) {
        if (!start) return false;
        const LRESULT line = SendMessageW(window, EM_LINEFROMCHAR, start - 1, 0);
        if (line < 0) return false;
        const LRESULT offset = SendMessageW(window, EM_LINEINDEX, line, 0);
        if (offset < 0 || offset >= start) return false;
        const auto prefix = static_cast<DWORD>(start - offset);
        const LRESULT length = SendMessageW(window, EM_LINELENGTH, offset, 0);
        if (length < 0) return false;
        if (prefix > static_cast<DWORD>(length)) {
            // The preceding position is a hard line break, not a word wrap.
            const DWORD breakLength = prefix - static_cast<DWORD>(length);
            if (breakLength > 2) return false;
            start -= breakLength;
        } else {
            if (prefix > (std::numeric_limits<WORD>::max)()) return false;
            // EM_GETLINE has no offset parameter. Read only through the caret,
            // inspect the suffix for a surrogate pair, and erase the scratch buffer.
            std::vector<wchar_t> chars(prefix);
            chars[0] = static_cast<wchar_t>(prefix);
            const LRESULT copied = SendMessageW(window, EM_GETLINE, line,
                                                  reinterpret_cast<LPARAM>(chars.data()));
            const bool pair = copied == prefix && prefix >= 2 &&
                chars[prefix - 2] >= 0xd800 && chars[prefix - 2] <= 0xdbff &&
                chars[prefix - 1] >= 0xdc00 && chars[prefix - 1] <= 0xdfff;
            SecureZeroMemory(chars.data(), chars.size() * sizeof(wchar_t));
            if (copied != prefix) return false;
            start -= pair ? 2 : 1;
        }
        SendMessageW(window, EM_SETSEL, start, end);
    }
    const int before = GetWindowTextLengthW(window);
    SendMessageW(window, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""));
    return GetWindowTextLengthW(window) < before;
}

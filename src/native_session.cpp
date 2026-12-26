#include <windows.h>
#include <initguid.h>
#include <inputscope.h>
#include <shlobj.h>
#include <uiautomation.h>
#include <limits>
#include <new>
#include <wrl/client.h>
#include "native_session.h"
#include "input_stats.h"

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
    ScopeRead(ITfContext* context, ITfRange* previous) : context_(context), previous_(previous) {}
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
        if (!range) return E_FAIL;
        if (previous_ && !selection.style.fInterimChar) {
            BOOL empty = FALSE, equal = FALSE;
            continuous = range->IsEmpty(cookie, &empty) == S_OK && empty &&
                range->IsEqualStart(cookie, previous_.Get(), TF_ANCHOR_START, &equal) == S_OK && equal;
        }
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
    bool continuous = false;
private:
    ULONG refs_ = 1;
    ComPtr<ITfContext> context_;
    ComPtr<ITfRange> previous_;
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
    const auto separator = wcsrchr(path, L'\\');
    if (separator) directory_.assign(path, separator - path);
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

bool NativeSession::Start(InputStats& stats) {
    if (directory_.empty()) return false;
    wchar_t local[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, nullptr,
                                SHGFP_TYPE_CURRENT, local))) return false;
    const auto base = std::wstring(local) + L"\\NineKeyTsfBeta";
    if (!CreateDirectoryW(base.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    const auto profile = base + L"\\profile";
    if (!CreateDirectoryW(profile.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    stats.Attach(base.c_str());
    return engine.StartPrepared(directory_, profile, true);
}

LONG NativeSession::EditCaret(HWND window) {
    if (!window || GetFocus() != window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        (!IsStandardEdit(window) && !IsRichEdit(window)) || !IsUnprotectedEdit(window)) return -1;
    DWORD start = MAXDWORD, end = MAXDWORD;
    SendMessageW(window, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    return start == end && start <= LONG_MAX ? static_cast<LONG>(start) : -1;
}

bool NativeSession::Editable(ITfContext* context, TfClientId client, ITfRange* previous, bool* continuous) const {
    allowsLearning_ = false;
    if (continuous) *continuous = false;
    TF_STATUS status = {};
    if (!context || FAILED(context->GetStatus(&status))) return false;
    if ((status.dwDynamicFlags & TF_SD_READONLY) ||
        CompartmentFlag(context, GUID_COMPARTMENT_KEYBOARD_DISABLED) ||
        CompartmentFlag(context, GUID_COMPARTMENT_EMPTYCONTEXT)) return false;

    const HWND focus = GetFocus();
    if (!focus) return false;
    const bool windowsEdit = IsStandardEdit(focus) || IsRichEdit(focus);
    if (windowsEdit && !IsUnprotectedEdit(focus)) return false;
    ComPtr<ScopeRead> read;
    read.Attach(new ScopeRead(context, previous));
    HRESULT outcome = E_FAIL;
    const HRESULT request = context->RequestEditSession(client, read.Get(), TF_ES_SYNC | TF_ES_READ, &outcome);
    if (FAILED(request) || FAILED(outcome) || read->blocked) return false;
    if (windowsEdit || read->declared) {
        allowsLearning_ = true;
        if (continuous) *continuous = !windowsEdit && read->continuous;
        return true;
    }
    return CheckOpenCodeEdit(focus);
}

NativeSession::EditResult NativeSession::TryStandardEdit(HWND window, const std::wstring& text, bool direct) {
    if (!window || GetFocus() != window) return EditResult::Rejected;
    if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        !IsWindowUnicode(window) || !IsStandardEdit(window)) return EditResult::UseTsf;
    if (!IsUnprotectedEdit(window)) return EditResult::Rejected;

    // EM_REPLACESEL can silently truncate a commit. A TSF text store backed
    // by this Edit may still return S_OK. Preflight both routes using lengths
    // only, counting the space freed by the current selection.
    DWORD start = MAXDWORD, end = MAXDWORD;
    SendMessageW(window, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    const auto limit = static_cast<DWORD>(SendMessageW(window, EM_GETLIMITTEXT, 0, 0));
    const auto length = static_cast<DWORD>(GetWindowTextLengthW(window));
    if (start > end || end > length || GetFocus() != window) return EditResult::Rejected;
    const DWORD retained = length - (end - start);
    if (retained > limit || text.size() > limit - retained) return EditResult::Rejected;
    if (!direct) return EditResult::UseTsf;
    SendMessageW(window, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
    return EditResult::Inserted;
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

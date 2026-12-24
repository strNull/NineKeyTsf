#include "local_profile.h"
#include "tip_identity.h"
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {
class ActivationContext {
public:
    ~ActivationContext() {
        if (cookie_) DeactivateActCtx(0, cookie_);
        if (handle_ != INVALID_HANDLE_VALUE) ReleaseActCtx(handle_);
    }
    bool Start() {
        ACTCTXW data = {sizeof(data)};
        data.lpSource = L"local-com.manifest";
        handle_ = CreateActCtxW(&data);
        return handle_ != INVALID_HANDLE_VALUE && ActivateActCtx(handle_, &cookie_);
    }
private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    ULONG_PTR cookie_ = 0;
};
}

int ProbeLocalProfile(ITfKeystrokeMgr* keys, FILE* log) {
    ActivationContext activation;
    if (!activation.Start()) {
        fwprintf(log, L"Local COM manifest activation failed: %lu\n", GetLastError());
        return 2;
    }
    ComPtr<ITfTextInputProcessorEx> tip;
    HRESULT hr = CoCreateInstance(kNineKeyClass, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&tip));
    fwprintf(log, L"Registration-free COM CoCreateInstance=0x%08lx\n", hr);
    if (FAILED(hr)) return 3;
    tip.Reset();

    ComPtr<ITfInputProcessorProfileMgr> profiles;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&profiles));
    if (FAILED(hr)) return 4;
    const auto language = LOWORD(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(0)));
    constexpr DWORD localFlags = TF_RP_LOCALPROCESS | TF_RP_HIDDENINSETTINGUI;
    hr = profiles->RegisterProfile(kNineKeyClass, language, kNineKeyProfile, kNineKeyName,
                                   ARRAYSIZE(kNineKeyName) - 1, nullptr, 0, 0, nullptr, 0, TRUE, localFlags);
    fwprintf(log, L"TSF RegisterProfile(LOCALPROCESS)=0x%08lx\n", hr);
    if (FAILED(hr)) return 5;
    hr = profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, language, kNineKeyClass,
                                   kNineKeyProfile, nullptr, TF_IPPMF_FORPROCESS);
    fwprintf(log, L"TSF ActivateProfile(FORPROCESS)=0x%08lx\n", hr);
    TF_INPUTPROCESSORPROFILE info = {};
    const HRESULT lookup = profiles->GetProfile(TF_PROFILETYPE_INPUTPROCESSOR, language,
        kNineKeyClass, kNineKeyProfile, nullptr, &info);
    fwprintf(log, L"TSF GetProfile=0x%08lx flags=0x%08lx keyboard-category=%d\n",
             lookup, info.dwFlags, info.catid == GUID_TFCAT_TIP_KEYBOARD);
    CLSID foreground = {};
    const HRESULT foregroundResult = keys->GetForeground(&foreground);
    const bool matched = foregroundResult == S_OK && foreground == kNineKeyClass;
    fwprintf(log, L"TSF GetForeground=0x%08lx own CLSID=%d\n", foregroundResult, matched);
    if (matched) {
        BOOL eaten = FALSE;
        const HRESULT test = keys->TestKeyDown(VK_NUMLOCK, 0x01450001, &eaten);
        fwprintf(log, L"Synthetic TSF probe TestKeyDown=0x%08lx eaten=%d (no hardware event)\n",
                 test, eaten);
    }
    if (hr == S_OK)
        profiles->DeactivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, language, kNineKeyClass,
                                    kNineKeyProfile, nullptr, TF_IPPMF_FORPROCESS);
    const HRESULT cleanup = profiles->UnregisterProfile(kNineKeyClass, language, kNineKeyProfile,
                                                         TF_URP_LOCALPROCESS);
    fwprintf(log, L"TSF UnregisterProfile(LOCALPROCESS)=0x%08lx\n", cleanup);
    return matched ? 0 : 6;
}

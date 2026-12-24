#include <windows.h>
#include <msctf.h>
#include <new>
#include "native_session.h"
#include "nine_key_tip.h"
#include "tip_identity.h"

using Microsoft::WRL::ComPtr;

namespace {
HMODULE module;
LONG liveObjects;

class TipFactory final : public IClassFactory {
public:
    TipFactory() { InterlockedIncrement(&liveObjects); }
    ~TipFactory() { InterlockedDecrement(&liveObjects); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        auto refs = InterlockedDecrement(&refs_);
        if (!refs) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&liveObjects);
        else InterlockedDecrement(&liveObjects);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        try {
            auto* session = new NativeSession(module);
            InterlockedIncrement(&liveObjects);
            std::shared_ptr<NativeSession> owner(session, [](NativeSession* state) {
                delete state;
                InterlockedDecrement(&liveObjects);
            });
            if (!session->log) return E_ACCESSDENIED;
            ComPtr<ITfTextInputProcessorEx> tip;
            tip.Attach(new NineKeyTip(std::move(owner)));
            return tip->QueryInterface(iid, out);
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        }
    }
private:
    LONG refs_ = 1;
};

std::wstring ClassKey() {
    wchar_t id[39];
    StringFromGUID2(kNineKeyClass, id, ARRAYSIZE(id));
    return std::wstring(L"Software\\Classes\\CLSID\\") + id;
}

HRESULT SetComServer(const wchar_t* path, DWORD length) {
    HKEY key;
    const auto name = ClassKey() + L"\\InprocServer32";
    LONG error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, name.c_str(), 0, nullptr, 0,
                                 KEY_SET_VALUE, nullptr, &key, nullptr);
    if (error != ERROR_SUCCESS) return HRESULT_FROM_WIN32(error);
    error = RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(path),
                            (length + 1) * sizeof(wchar_t));
    if (error == ERROR_SUCCESS) {
        const wchar_t model[] = L"Apartment";
        error = RegSetValueExW(key, L"ThreadingModel", 0, REG_SZ,
                               reinterpret_cast<const BYTE*>(model), sizeof(model));
    }
    RegCloseKey(key);
    return HRESULT_FROM_WIN32(error);
}

HRESULT RemoveComServer() {
    const LONG error = RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClassKey().c_str());
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ?
        S_OK : HRESULT_FROM_WIN32(error);
}

HRESULT ProfileApi(ITfInputProcessorProfileMgr** profiles) {
    return CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                            IID_PPV_ARGS(profiles));
}

HRESULT CategoryApi(ITfCategoryMgr** categories) {
    return CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                            IID_PPV_ARGS(categories));
}

HRESULT Register() {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return E_FAIL;
    ComPtr<ITfCategoryMgr> categories;
    ComPtr<ITfInputProcessorProfileMgr> profiles;
    HRESULT hr = ProfileApi(&profiles);
    if (SUCCEEDED(hr)) hr = CategoryApi(&categories);
    if (FAILED(hr)) return hr;

    hr = SetComServer(path, length);
    if (FAILED(hr)) return hr;
    hr = categories->RegisterCategory(kNineKeyClass, GUID_TFCAT_TIP_KEYBOARD, kNineKeyClass);
    if (SUCCEEDED(hr)) {
        hr = profiles->RegisterProfile(kNineKeyClass, kNineKeyLanguage, kNineKeyProfile,
            kNineKeyName, ARRAYSIZE(kNineKeyName) - 1, nullptr, 0, 0, nullptr, 0, FALSE, 0);
        if (FAILED(hr))
            categories->UnregisterCategory(kNineKeyClass, GUID_TFCAT_TIP_KEYBOARD, kNineKeyClass);
    }
    if (FAILED(hr)) RemoveComServer();
    return hr;
}

HRESULT Unregister() {
    ComPtr<ITfInputProcessorProfileMgr> profiles;
    ComPtr<ITfCategoryMgr> categories;
    HRESULT status = ProfileApi(&profiles);
    if (SUCCEEDED(status))
        status = profiles->UnregisterProfile(kNineKeyClass, kNineKeyLanguage, kNineKeyProfile, 0);
    HRESULT category = CategoryApi(&categories);
    if (SUCCEEDED(category))
        category = categories->UnregisterCategory(kNineKeyClass, GUID_TFCAT_TIP_KEYBOARD, kNineKeyClass);
    const HRESULT server = RemoveComServer();
    if (FAILED(status)) return status;
    return FAILED(category) ? category : server;
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != kNineKeyClass) return CLASS_E_CLASSNOTAVAILABLE;
    ComPtr<IClassFactory> factory;
    factory.Attach(new (std::nothrow) TipFactory());
    return factory ? factory->QueryInterface(iid, out) : E_OUTOFMEMORY;
}

STDAPI DllCanUnloadNow() {
    return InterlockedCompareExchange(&liveObjects, 0, 0) == 0 ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init)) return init;
    const HRESULT result = Register();
    CoUninitialize();
    return result;
}

STDAPI DllUnregisterServer() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init)) return init;
    const HRESULT result = Unregister();
    CoUninitialize();
    return result;
}

STDAPI DllInstall(BOOL install, PCWSTR argument) {
    if (!argument || wcscmp(argument, L"current-user") != 0) return E_INVALIDARG;
    wchar_t clsid[39], profile[39];
    StringFromGUID2(kNineKeyClass, clsid, ARRAYSIZE(clsid));
    StringFromGUID2(kNineKeyProfile, profile, ARRAYSIZE(profile));
    wchar_t id[100];
    swprintf_s(id, L"0x%04X:%ls%ls", kNineKeyLanguage, clsid, profile);
    HMODULE input = LoadLibraryExW(L"input.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!input) return HRESULT_FROM_WIN32(GetLastError());
    using InstallLayoutOrTip = BOOL(WINAPI*)(LPCWSTR, DWORD);
    const auto configure = reinterpret_cast<InstallLayoutOrTip>(GetProcAddress(input, "InstallLayoutOrTip"));
    const HRESULT hr = configure && configure(id, install ? 0 : 0x00000001) ? S_OK : E_FAIL;
    FreeLibrary(input);
    return hr;
}

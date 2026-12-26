#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <cstdio>
#include <cwchar>
#include <string>
#include "../src/tip_identity.h"

namespace {
using Registration = HRESULT (WINAPI*)();
using UserConfiguration = HRESULT (WINAPI*)(BOOL, PCWSTR);

int Report(const wchar_t* action, HRESULT error) {
    wchar_t text[256];
    swprintf_s(text, L"%ls失败：0x%08lX。\n没有完成此步骤。", action, static_cast<DWORD>(error));
    MessageBoxW(nullptr, text, L"九键拼音 Beta 安装程序", MB_OK | MB_ICONERROR);
    return 1;
}

struct VerifiedDataFile {
    const wchar_t* relative;
    unsigned long long size;
    const char* sha256;
};

const VerifiedDataFile kBaseDataFiles[] = {
    {L"shared\\wanxiang-lts-zh-hans.gram", 383997996ULL,
     "f524299e34277883f36068ec2cd036bac91d16656c39f66279c91408aa0a742b"},
    {L"shared\\wx_dicts\\zi.dict.yaml", 565556ULL,
     "d1da06abf1319d043073649b900726c5e76cf80fd1ce1aa0ca14b7d0b3bf7c34"},
    {L"shared\\wx_dicts\\jichu.dict.yaml", 46526015ULL,
     "5fad5aa0ac107f397df2cc3631d01c7d3c1270b91867651924bfaf8597edfc44"},
    {L"shared\\wx_dicts\\duoyin.dict.yaml", 116825ULL,
     "aed94f3eaf0dbe1952c39925f9ec8c811114e3c3cb080d066432c79977c9253f"},
    {L"shared\\wx_dicts\\diming.dict.yaml", 2954882ULL,
     "c2309c48be37a581c9b653ab5b00d91cac550262a4720cdde31ec08a2e8d4105"},
    {L"shared\\wx_dicts\\mingren.dict.yaml", 600979ULL,
     "3d83628d51b8c80a4345e42d82fe7467fcf895316b499d207e25e7adc11f7353"},
    {L"shared\\wx_dicts\\yiren.dict.yaml", 380104ULL,
     "eaf74c4630b3402a145d992d803da2e892226a962fbe78e678a7bd2a262be998"},
};

bool NotReparsePoint(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}

bool VerifyFileSha256(const std::wstring& path, unsigned long long expectedSize, const char* expectedHex) {
    if (!NotReparsePoint(path)) return false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fileSize = {};
    bool ok = GetFileSizeEx(file, &fileSize) &&
              fileSize.QuadPart >= 0 &&
              static_cast<unsigned long long>(fileSize.QuadPart) == expectedSize;
    HCRYPTPROV provider = 0;
    HCRYPTHASH hash = 0;
    if (ok) ok = CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) != FALSE;
    if (ok) ok = CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) != FALSE;
    BYTE buffer[65536];
    DWORD read = 0;
    bool readOk = true;
    while (ok) {
        readOk = ReadFile(file, buffer, sizeof(buffer), &read, nullptr) != FALSE;
        if (!readOk || read == 0) break;
        ok = CryptHashData(hash, buffer, read, 0) != FALSE;
    }
    if (ok) ok = readOk && read == 0;
    BYTE digest[32] = {};
    DWORD digestLen = sizeof(digest);
    if (ok) ok = CryptGetHashParam(hash, HP_HASHVAL, digest, &digestLen, 0) != FALSE && digestLen == 32;
    if (hash) CryptDestroyHash(hash);
    if (provider) CryptReleaseContext(provider, 0);
    CloseHandle(file);
    if (!ok) return false;
    char actualHex[65] = {};
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; ++i) {
        actualHex[i * 2] = kHex[digest[i] >> 4];
        actualHex[i * 2 + 1] = kHex[digest[i] & 0xf];
    }
    return _stricmp(actualHex, expectedHex) == 0;
}

bool CheckPayload(const std::wstring& root) {
    for (const auto& entry : kBaseDataFiles) {
        if (!VerifyFileSha256(root + entry.relative, entry.size, entry.sha256)) return false;
    }
    // Check build-specific resources and locally compiled Rime tables for nonempty regular files.
    const wchar_t* required[] = {
        L"rime.dll", L"shared\\default.yaml", L"shared\\nine_key_probe.schema.yaml",
        L"shared\\luna_pinyin.dict.yaml", L"shared\\opencc\\t2s.json",
        L"shared\\lua\\nine_key.lua", L"shared\\nine_key_terms.tsv",
        L"shared\\opencc\\TSCharacters.ocd2", L"shared\\opencc\\TSPhrases.ocd2",
        L"user\\build\\default.yaml", L"user\\build\\luna_pinyin.reverse.bin",
        L"user\\build\\luna_pinyin.table.bin", L"user\\build\\nine_key_probe.prism.bin",
        L"user\\build\\nine_key_probe.schema.yaml",
    };
    for (const auto file : required) {
        WIN32_FILE_ATTRIBUTE_DATA data = {};
        if (!GetFileAttributesExW((root + file).c_str(), GetFileExInfoStandard, &data) ||
            (data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            (data.nFileSizeLow == 0 && data.nFileSizeHigh == 0)) return false;
    }
    return true;
}

HRESULT Execute(HMODULE dll, const wchar_t* action) {
    const auto registration = reinterpret_cast<Registration>(GetProcAddress(dll, "DllRegisterServer"));
    const auto removal = reinterpret_cast<Registration>(GetProcAddress(dll, "DllUnregisterServer"));
    const auto configuration = reinterpret_cast<UserConfiguration>(GetProcAddress(dll, "DllInstall"));
    if (!registration || !removal || !configuration) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    // A leftover stable DLL must never be registered or removed by the Beta helper.
    using GetClassObject = HRESULT (WINAPI*)(REFCLSID, REFIID, void**);
    const auto getClass = reinterpret_cast<GetClassObject>(GetProcAddress(dll, "DllGetClassObject"));
    if (!getClass) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    IClassFactory* factory = nullptr;
    const auto hr = getClass(kNineKeyClass, __uuidof(IClassFactory), reinterpret_cast<void**>(&factory));
    if (FAILED(hr)) return hr;
    if (!factory) return E_UNEXPECTED;
    factory->Release();
    if (wcscmp(action, L"/check") == 0) return S_OK;
    if (wcscmp(action, L"/register") == 0) return registration();
    if (wcscmp(action, L"/unregister") == 0) return removal();
    if (wcscmp(action, L"/enable") == 0) return configuration(TRUE, L"current-user");
    if (wcscmp(action, L"/disable") == 0) return configuration(FALSE, L"current-user");
    return E_INVALIDARG;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    auto arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments) return 1;
    const std::wstring action = count >= 2 ? arguments[1] : L"";
    LocalFree(arguments);
    if (count != 2) return 1;
    if (action != L"/check" && action != L"/register" && action != L"/unregister" &&
        action != L"/enable" && action != L"/disable") return 1;

    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length == ARRAYSIZE(path)) return Report(L"定位安装组件", E_FAIL);
    std::wstring dllPath(path, length);
    dllPath.resize(dllPath.find_last_of(L'\\') + 1);
    const bool check = action == L"/check";
    if (check && !CheckPayload(dllPath)) return 1;
    dllPath += L"NineKeyTip-ui.dll";
    HMODULE dll = LoadLibraryExW(dllPath.c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return check ? 1 : Report(L"加载输入法 DLL", HRESULT_FROM_WIN32(GetLastError()));
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const HRESULT result = SUCCEEDED(init) ? Execute(dll, action.c_str()) : init;
    if (SUCCEEDED(init)) CoUninitialize();
    FreeLibrary(dll);
    if (SUCCEEDED(result)) return 0;
    if (check) return 1;
    if (action == L"/register") return Report(L"注册 TSF 输入法", result);
    if (action == L"/unregister") return Report(L"注销 TSF 输入法", result);
    return Report(L"更改当前用户的输入法设置", result);
}

#include <windows.h>
#include <objbase.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <cstdio>
#include <cwchar>
#include <string>

namespace {
using Registration = HRESULT (WINAPI*)();
using UserConfiguration = HRESULT (WINAPI*)(BOOL, PCWSTR);

bool IsPackagedPath(const std::wstring& relative, bool directory) {
    const wchar_t* directories[] = {L"", L"\\LICENSES", L"\\shared", L"\\shared\\opencc", L"\\shared\\wx_dicts",
                                    L"\\user", L"\\user\\build"};
    const wchar_t* files[] = {
        L"\\NineKeyTip-ui.dll", L"\\rime.dll", L"\\TipSetupActions.exe", L"\\installed-runtime.ini",
        L"\\ResetUserDictionary.ps1",
        L"\\LICENSES\\THIRD_PARTY_NOTICES.md", L"\\LICENSES\\boost.txt", L"\\LICENSES\\cc-by-4.0.txt",
        L"\\LICENSES\\essay.txt", L"\\LICENSES\\gpl-3.0.txt", L"\\LICENSES\\leveldb.txt",
        L"\\LICENSES\\librime-lua.txt", L"\\LICENSES\\librime-octagram.txt", L"\\LICENSES\\librime-predict.txt",
        L"\\LICENSES\\librime.txt", L"\\LICENSES\\lua.txt", L"\\LICENSES\\luna-pinyin.txt",
        L"\\LICENSES\\marisa-trie.txt", L"\\LICENSES\\nsis.txt", L"\\LICENSES\\opencc-darts.txt",
        L"\\LICENSES\\opencc-marisa.txt", L"\\LICENSES\\opencc-rapidjson.txt", L"\\LICENSES\\opencc-wheel.txt",
        L"\\LICENSES\\opencc.txt", L"\\LICENSES\\windows-classic-samples.txt", L"\\LICENSES\\yaml-cpp.txt",
        L"\\shared\\default.yaml", L"\\shared\\nine_key_probe.schema.yaml", L"\\shared\\luna_pinyin.dict.yaml",
        L"\\shared\\essay.txt", L"\\shared\\wanxiang-lts-zh-hans.gram",
        L"\\shared\\wx_dicts\\zi.dict.yaml", L"\\shared\\wx_dicts\\jichu.dict.yaml",
        L"\\shared\\wx_dicts\\duoyin.dict.yaml", L"\\shared\\wx_dicts\\diming.dict.yaml",
        L"\\shared\\wx_dicts\\mingren.dict.yaml", L"\\shared\\wx_dicts\\yiren.dict.yaml",
        L"\\shared\\opencc\\t2s.json", L"\\shared\\opencc\\LICENSE",
        L"\\shared\\opencc\\TSCharacters.ocd2", L"\\shared\\opencc\\TSPhrases.ocd2",
        L"\\user\\build\\default.yaml", L"\\user\\build\\luna_pinyin.reverse.bin",
        L"\\user\\build\\luna_pinyin.table.bin", L"\\user\\build\\nine_key_probe.prism.bin",
        L"\\user\\build\\nine_key_probe.schema.yaml",
    };
    const wchar_t* const* entries = directory ? directories : files;
    const size_t count = directory ? ARRAYSIZE(directories) : ARRAYSIZE(files);
    for (size_t i = 0; i < count; ++i) {
        if (_wcsicmp(relative.c_str(), entries[i]) == 0) return true;
    }
    return false;
}

bool IsSafeRuntimeTree(const std::wstring& root, const std::wstring& relative = {}) {
    const auto path = root + relative;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    const bool directory = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (!IsPackagedPath(relative, directory)) return false;
    if (!directory) return true;
    WIN32_FIND_DATAW item = {};
    HANDLE scan = FindFirstFileW((path + L"\\*").c_str(), &item);
    if (scan == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool safe = true;
    do {
        if (wcscmp(item.cFileName, L".") && wcscmp(item.cFileName, L"..") &&
            !IsSafeRuntimeTree(root, relative + L"\\" + item.cFileName)) {
            safe = false;
            break;
        }
    } while (FindNextFileW(scan, &item));
    if (safe) safe = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(scan);
    return safe;
}

bool RuntimeIsUnused(const std::wstring& dll, const std::wstring& rime) {
    DWORD session = 0;
    wchar_t key[CCH_RM_SESSION_KEY + 1] = {};
    if (RmStartSession(&session, 0, key) != ERROR_SUCCESS) return false;
    PCWSTR files[] = {dll.c_str(), rime.c_str()};
    const UINT count = GetFileAttributesW(rime.c_str()) == INVALID_FILE_ATTRIBUTES ? 1 : 2;
    bool unused = false;
    if (RmRegisterResources(session, count, files, 0, nullptr, 0, nullptr) == ERROR_SUCCESS) {
        UINT needed = 0, returned = 0;
        DWORD restart = 0;
        unused = RmGetList(session, &needed, &returned, nullptr, &restart) == ERROR_SUCCESS &&
                 needed == 0 && returned == 0 && restart == RmRebootReasonNone;
    }
    RmEndSession(session);
    return unused;
}

int CleanupOldRuntimes(const std::wstring& activeDll) {
    if (!IsUserAnAdmin()) return 1;
    wchar_t programFiles[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, SHGFP_TYPE_CURRENT, programFiles)))
        return 1;
    const auto root = std::wstring(programFiles) + L"\\NineKeyTsf";
    const auto name = L"\\NineKeyTip-ui.dll";
    const size_t separator = activeDll.find_last_of(L'\\');
    if (separator == std::wstring::npos) return 1;
    const auto activeDirectory = activeDll.substr(0, separator);
    if (_wcsicmp(activeDirectory.substr(0, activeDirectory.find_last_of(L'\\')).c_str(), root.c_str()) != 0)
        return 1;
    const DWORD rootAttrs = GetFileAttributesW(root.c_str());
    if (rootAttrs == INVALID_FILE_ATTRIBUTES || (rootAttrs & FILE_ATTRIBUTE_REPARSE_POINT)) return 1;

    wchar_t registered[MAX_PATH] = {};
    DWORD bytes = sizeof(registered);
    const auto key = L"Software\\Classes\\CLSID\\{3E448018-288F-48B4-8D5F-5548F3C3EE1D}\\InprocServer32";
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, nullptr, RRF_RT_REG_SZ, nullptr, registered, &bytes) != ERROR_SUCCESS ||
        _wcsicmp(activeDll.c_str(), registered) != 0) return 1;

    const wchar_t* versions[] = {L"ui-1", L"ui-2", L"ui-3", L"ui-4", L"v2", L"v2-1", L"v2-2", L"v2-3", L"v2-4", L"v2-5", L"v2-6"};
    int result = 0;
    for (const auto version : versions) {
        const auto path = root + L"\\" + version;
        if (_wcsicmp(path.c_str(), activeDirectory.c_str()) == 0) continue;
        const DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) continue;
        const auto dll = path + name;
        if (!(attrs & FILE_ATTRIBUTE_DIRECTORY) || !IsSafeRuntimeTree(path) ||
            GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES ||
            GetFileAttributesW((path + L"\\installed-runtime.ini").c_str()) == INVALID_FILE_ATTRIBUTES ||
            !RuntimeIsUnused(dll, path + L"\\rime.dll")) {
            result = 2;
            continue;
        }
        // The guarded tree is under Program Files. Do not schedule deletion
        // of loaded runtimes or alter the active registration/profile.
        auto target = path;
        target.append(2, L'\0');
        SHFILEOPSTRUCTW operation = {};
        operation.wFunc = FO_DELETE;
        operation.pFrom = target.c_str();
        operation.fFlags = FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI;
        if (SHFileOperationW(&operation) || operation.fAnyOperationsAborted) result = 2;
    }
    return result;
}

int Report(const wchar_t* action, HRESULT error) {
    wchar_t text[256];
    swprintf_s(text, L"%ls失败：0x%08lX。\n没有完成此步骤。", action, static_cast<DWORD>(error));
    MessageBoxW(nullptr, text, L"九键拼音安装程序", MB_OK | MB_ICONERROR);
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
    {L"user\\build\\luna_pinyin.table.bin", 52819008ULL,
     "d056aceb5ae23e691388ad39489fee84cccc9caf91996e7da3267beb48378a37"},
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

bool EnsureDirectoryClean(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
    }
    return CreateDirectoryW(path.c_str(), nullptr) != FALSE || GetLastError() == ERROR_ALREADY_EXISTS;
}

int CloneBaseData(const std::wstring& srcRoot, const std::wstring& dstRoot) {
    if (!NotReparsePoint(srcRoot) || !NotReparsePoint(dstRoot)) return 11;
    if (!NotReparsePoint(srcRoot + L"\\installed-runtime.ini")) return 12;
    const wchar_t* srcSubdirs[] = {L"\\shared", L"\\shared\\wx_dicts", L"\\user", L"\\user\\build"};
    for (const auto sub : srcSubdirs) {
        if (!NotReparsePoint(srcRoot + sub)) return 13;
    }
    for (size_t i = 0; i < ARRAYSIZE(kBaseDataFiles); ++i) {
        const auto& entry = kBaseDataFiles[i];
        if (!VerifyFileSha256(srcRoot + L"\\" + entry.relative, entry.size, entry.sha256))
            return static_cast<int>(20 + i);
    }
    if (!EnsureDirectoryClean(dstRoot + L"\\shared") ||
        !EnsureDirectoryClean(dstRoot + L"\\shared\\wx_dicts") ||
        !EnsureDirectoryClean(dstRoot + L"\\user") ||
        !EnsureDirectoryClean(dstRoot + L"\\user\\build")) {
        return 3;
    }
    for (const auto& entry : kBaseDataFiles) {
        const auto src = srcRoot + L"\\" + entry.relative;
        const auto dst = dstRoot + L"\\" + entry.relative;
        if (GetFileAttributesW(dst.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyFileSha256(dst, entry.size, entry.sha256)) continue;
            if (!DeleteFileW(dst.c_str())) return 3;
        }
        if (!CreateHardLinkW(dst.c_str(), src.c_str(), nullptr)) {
            if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) return 3;
        }
    }
    return 0;
}

HRESULT Execute(HMODULE dll, const wchar_t* action) {
    const auto registration = reinterpret_cast<Registration>(GetProcAddress(dll, "DllRegisterServer"));
    const auto removal = reinterpret_cast<Registration>(GetProcAddress(dll, "DllUnregisterServer"));
    const auto configuration = reinterpret_cast<UserConfiguration>(GetProcAddress(dll, "DllInstall"));
    if (!registration || !removal || !configuration) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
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
    const std::wstring arg2 = count >= 3 ? arguments[2] : L"";
    const std::wstring arg3 = count >= 4 ? arguments[3] : L"";
    LocalFree(arguments);
    if (action == L"/clone-data" && count == 4) return CloneBaseData(arg2, arg3);
    if (count != 2) return 1;
    if (action != L"/check" && action != L"/register" && action != L"/unregister" &&
        action != L"/enable" && action != L"/disable" && action != L"/cleanup") return 1;

    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length == ARRAYSIZE(path)) return Report(L"定位安装组件", E_FAIL);
    std::wstring dllPath(path, length);
    dllPath.resize(dllPath.find_last_of(L'\\') + 1);
    dllPath += L"NineKeyTip-ui.dll";
    if (action == L"/cleanup") return CleanupOldRuntimes(dllPath);
    const bool check = action == L"/check";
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

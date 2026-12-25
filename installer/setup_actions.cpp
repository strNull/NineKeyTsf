#include <windows.h>
#include <objbase.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <shlobj.h>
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

    const wchar_t* versions[] = {L"ui-1", L"ui-2", L"ui-3", L"ui-4", L"v2", L"v2-1", L"v2-2", L"v2-3", L"v2-4", L"v2-5"};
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
    const std::wstring action = count == 2 ? arguments[1] : L"";
    LocalFree(arguments);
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

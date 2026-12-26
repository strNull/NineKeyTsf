// Diagnostic only. sentence-probe.py stages a fresh isolated runtime.
// stdin is UTF-8 method<TAB>code<TAB>expected. No selection or learning.
#include <windows.h>
#include <rime_api.h>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

namespace {
bool type(RimeApi* api, RimeSessionId id, const std::string& code, bool replace) {
    // Mirror RimeEngine::Key's initial group and conversion back to digits.
    if (code.size() < 2 || code.find_first_not_of("23456789") != std::string::npos) return false;
    const char first[] = {"!@#$%^&*"[code[0] - '2'], 0};
    if (!api->set_input(id, first) || !api->set_input(id, code.substr(0, 2).c_str())) return false;
    for (size_t i = 2; i < code.size(); ++i) {
        if (replace) {
            if (!api->set_input(id, code.substr(0, i + 1).c_str())) return false;
        } else if (!api->process_key(id, code[i], 0)) return false;
    }
    return true;
}

bool query(RimeApi* api, RimeSessionId id, const std::string& row) {
    const auto a = row.find('\t'), b = row.rfind('\t');
    if (a == b || b == a + 1 || b + 1 >= row.size()) return false;
    const auto code = row.substr(a + 1, b - a - 1), target = row.substr(b + 1);
    const auto method = row.substr(0, a);
    const bool incremental = method == "keys" || method == "prefix";
    api->clear_composition(id);
    const auto begin = std::chrono::steady_clock::now();
    if (!(incremental ? type(api, id, code, method == "prefix") : api->set_input(id, code.c_str()))) return false;
    RIME_STRUCT(RimeContext, ctx);
    if (!api->get_context(id, &ctx)) return false;
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - begin).count();
    api->free_context(&ctx);
    const auto typed = api->get_input(id);
    if (!typed || code != typed) return false;
    RimeCandidateListIterator it = {};
    const bool pool = method == "pool";
    std::string candidates;
    size_t rank = 0, count = 0, equalLength = 0;
    std::string first, comment;
    if (api->candidate_list_begin(id, &it)) {
        while (count < (pool ? 64u : 256u) && api->candidate_list_next(&it)) {
            ++count;
            const std::string text = it.candidate.text ? it.candidate.text : "";
            if (pool) {
                candidates += '\t' + text + '\t';
                if (it.candidate.comment) candidates += it.candidate.comment;
                continue;
            }
            if (count == 1) {
                first = text;
                comment = it.candidate.comment ? it.candidate.comment : "";
            }
            if (!rank && text == target) rank = count;
            // The probe corpora and expected Chinese words use 3-byte Hanzi.
            if (count <= 64 && text.size() == target.size()) ++equalLength;
        }
        api->candidate_list_end(&it);
    }
    if (pool) {
        const auto total = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - begin).count();
        std::cout << us << '\t' << total << candidates << '\n';
    } else {
        std::cout << rank << '\t' << count << '\t' << equalLength << '\t'
                  << us << '\t' << first << '\t' << comment << '\n';
    }
    return true;
}
}

int main() {
    wchar_t full[MAX_PATH] = {};
    const auto n = GetFullPathNameW(L"rime.dll", MAX_PATH, full, nullptr);
    if (!n || n >= MAX_PATH || !CreateDirectoryW(L"profile", nullptr)) return 2;
    HMODULE dll = LoadLibraryExW(full, nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return 2;
    auto get = reinterpret_cast<decltype(&rime_get_api)>(GetProcAddress(dll, "rime_get_api"));
    if (!get) return 2;
    auto api = get();
    if (!api) return 2;
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = "shared";
    traits.prebuilt_data_dir = "compiled";
    traits.user_data_dir = "profile";
    traits.log_dir = "";
    traits.min_log_level = 2;
    api->setup(&traits);
    api->initialize(&traits);
    auto id = api->create_session();
    char schema[128] = {};
    if (!id || !api->get_current_schema(id, schema, sizeof(schema))
        || std::strcmp(schema, "nine_key_probe")) return 3;
    api->set_option(id, "private_mode", True);
    std::string row;
    bool ok = true;
    while (std::getline(std::cin, row)) {
        if (!query(api, id, row)) { ok = false; break; }
    }
    api->destroy_session(id);
    api->finalize();
    FreeLibrary(dll);
    return ok && std::cin.eof() ? 0 : 4;
}

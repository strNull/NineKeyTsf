// One foreground engine for the lifetime of a simulated application.
// Commands and expected words come only from run.py's frozen public examples.
#include "rime_engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <psapi.h>

namespace {
using Clock = std::chrono::steady_clock;
long long elapsed(Clock::time_point t) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count();
}

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "multi failure at line %d\n", __LINE__); return false; } } while (false)

struct App {
    RimeEngine engine;
    Candidates page;
    std::wstring word;

    bool empty() {
        Candidates now;
        engine.LoadCandidates(now);
        return !now.codeCount && now.items.empty() && now.preedit.empty() && !engine.HasReadingPreview();
    }

    bool begin(const std::string& code, const std::string& utf8) {
        CHECK(!code.empty() && code.find_first_not_of("23456789") == std::string::npos && empty());
        wchar_t buffer[128]{};
        CHECK(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(), -1, buffer, ARRAYSIZE(buffer)));
        word = buffer;
        long long first = 0;
        for (size_t i = 0; i < code.size(); ++i) {
            const auto t = Clock::now();
            CHECK(engine.Key(code[i]));
            engine.LoadCandidates(page);
            if (!page.items.empty() || !page.initialLetters.empty()) engine.LoadReadings(false);
            if (!i) first = elapsed(t);
            CHECK(page.codeCount == i + 1 && !page.page && !page.highlighted);
        }
        const auto it = std::find(page.items.begin(), page.items.end(), word);
        const size_t rank = it == page.items.end() ? 0 : (it - page.items.begin()) + 1;
        if (rank > 1) {
            engine.Highlight(rank - 1);
            engine.LoadCandidates(page);
            CHECK(page.highlighted == rank - 1 && page.items.size() >= rank && page.items[rank - 1] == word);
        }
        printf("begin %zu %lld\n", rank, first);
        return true;
    }

    bool confirm(bool accept, bool learn) {
        CHECK(page.highlighted < page.items.size() && page.items[page.highlighted] == word);
        int writes = 0;
        std::wstring next;
        const bool committed = engine.Confirm(page.highlighted, learn, [&](const std::wstring& text) {
            writes += text == word ? 1 : 2;
            return accept;
        }, &next);
        CHECK(writes == 1 && committed == accept);
        if (!accept) {
            Candidates restored;
            engine.LoadCandidates(restored);
            CHECK(next.empty() && restored.codeCount == page.codeCount && restored.preedit == page.preedit &&
                  restored.items == page.items && restored.highlighted == page.highlighted && !restored.page);
        } else {
            // For this all-Han probe the context is set only after verified learning.
            if (learn) CHECK(next == word.substr(word.size() > 4 ? word.size() - 4 : 0));
            else CHECK(next.empty());
            CHECK(empty());
        }
        return true;
    }

    bool run(const wchar_t* root, const std::wstring& profile) {
        CHECK(engine.StartPrepared(root, profile, true));
        puts("ready");
        fflush(stdout);
        std::string line;
        while (std::getline(std::cin, line)) {
            const auto t = Clock::now();
            if (line == "quit") return empty();
            if (line == "crash") {
                CHECK(!empty());
                std::_Exit(42); // Deliberately omit session cleanup in this child only.
            }
            if (line == "sample") {
                PROCESS_MEMORY_COUNTERS_EX mem{};
                DWORD handles = 0;
                CHECK(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),
                                           sizeof(mem)) && GetProcessHandleCount(GetCurrentProcess(), &handles));
                printf("sample %zu %zu %zu %lu\n", mem.WorkingSetSize, mem.PrivateUsage, mem.PeakWorkingSetSize, handles);
            } else if (line.compare(0, 6, "begin ") == 0) {
                const auto sep = line.find('\t');
                CHECK(sep != std::string::npos && begin(line.substr(6, sep - 6), line.substr(sep + 1)));
            } else {
                if (line == "blocked") CHECK(empty() && !engine.Key('6') && empty());
                else if (line == "cancel") { engine.Clear(); CHECK(empty()); }
                else if (line == "reject" || line == "learn" || line == "private")
                    CHECK(confirm(line != "reject", line != "private"));
                else return false;
                printf("%s %lld\n", line.c_str(), elapsed(t));
            }
            CHECK(!fflush(stdout));
        }
        return false;
    }
};
}

int wmain(int argc, wchar_t** argv) {
    wchar_t cwd[MAX_PATH]{};
    const DWORD n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (argc != 2 || !n || n >= ARRAYSIZE(cwd) || !GetEnvironmentVariableW(L"NINEKEY_TEST_MULTI", nullptr, 0))
        return 2;
    const auto profile = std::wstring(cwd) + L"\\multi-profile";
    const auto attrs = GetFileAttributesW(profile.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return 2;
    App app;
    return app.run(argv[1], profile) ? 0 : 1;
}

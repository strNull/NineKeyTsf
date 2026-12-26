// A synthetic hold and erase at the RimeEngine boundary, without OS input.
#include "rime_engine.h"
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    wchar_t path[MAX_PATH]{};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(path), path);
    if (argc != 2 || !n || n >= ARRAYSIZE(path)) return 2;
    const auto profile = std::wstring(path) + L"\\repeat-profile";
    if (!CreateDirectoryW(profile.c_str(), nullptr)) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(argv[1], profile, true)) return 3;
    using Clock = std::chrono::steady_clock;
    std::vector<Candidates> history(81);
    puts("length\tencode_us\terase_us\tprivate_bytes\tpeak_commit_bytes\tpeak_ws_bytes");
    long long encode[81]{};
    for (int step = 1; step <= 160; ++step) {
        const int length = step <= 80 ? step : 160 - step;
        const auto start = Clock::now();
        if (step <= 80) {
            if (!engine.Key('4')) return 4;
        } else {
            engine.EraseLastCode();
        }
        Candidates page;
        engine.LoadCandidates(page);
        if (length) page.readings = engine.LoadReadings(false);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        if (page.codeCount != static_cast<size_t>(length) || page.page || page.highlighted) return 5;
        auto& prior = history[length];
        if (step <= 80) {
            encode[length] = us;
            prior = std::move(page);
            if (length != 80) continue;
        } else if (page.preedit != prior.preedit || page.items != prior.items ||
                   page.initialLetters != prior.initialLetters || page.lastPage != prior.lastPage ||
                   !std::equal(page.readings.begin(), page.readings.end(), prior.readings.begin(),
                               prior.readings.end(), [](const PinyinReading& a, const PinyinReading& b) {
                return a.label == b.label && a.spelling == b.spelling && a.codeOffset == b.codeOffset;
            })) {
            fprintf(stderr, "Prefix mismatch at %d\n", length);
            return 6;
        }
        PROCESS_MEMORY_COUNTERS_EX m{};
        if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),
                                  sizeof(m))) return 7;
        printf("%d\t%lld\t%lld\t%zu\t%zu\t%zu\n", length, encode[length], length < 80 ? us : 0,
               m.PrivateUsage, m.PeakPagefileUsage, m.PeakWorkingSetSize);
    }
    engine.Clear();
    return 0;
}

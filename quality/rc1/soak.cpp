// Single foreground thread. The driver supplies frozen public cases and a new scratch profile.
#include "rime_engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <psapi.h>
#include <tlhelp32.h>

namespace {
using Clock = std::chrono::steady_clock;
using Micros = std::chrono::microseconds;
long long us(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration_cast<Micros>(b - a).count();
}
struct Case { std::wstring digits, target; };
struct Replay {
    RimeEngine engine;
    Clock::time_point start;
    size_t iteration = 0, row = 0;
    bool learnVisible = false;
    bool sample() const;
    bool run(const Case& item);
};

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "soak failure at line %d\n", __LINE__); return false; } } while (false)

bool Replay::sample() const {
    DWORD handles = 0, threads = 0;
    PROCESS_MEMORY_COUNTERS_EX mem{};
    CHECK(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem), sizeof(mem)));
    CHECK(GetProcessHandleCount(GetCurrentProcess(), &handles));
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    CHECK(snapshot != INVALID_HANDLE_VALUE);
    THREADENTRY32 info{};
    info.dwSize = sizeof(info);
    if (Thread32First(snapshot, &info)) {
        do { if (info.th32OwnerProcessID == GetCurrentProcessId()) ++threads; }
        while (Thread32Next(snapshot, &info));
    }
    CloseHandle(snapshot);
    CHECK(threads);
    printf("sample\t%zu\t%lld\t%zu\t%zu\t%zu\t%lu\t%lu\n", iteration, us(start, Clock::now()),
           mem.WorkingSetSize, mem.PrivateUsage, mem.PeakWorkingSetSize, handles, threads);
    return fflush(stdout) == 0;
}

// Use only for the dedicated learning workload. Thread accounting is coarse
// on Windows, so interpret differences only over many slow keys.
bool threadTime(ULONGLONG& ticks) {
    FILETIME created{}, exited{}, kernel{}, user{};
    CHECK(GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user));
    const auto value = [](FILETIME t) {
        return (static_cast<ULONGLONG>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
    };
    ticks = value(kernel) + value(user);
    return true;
}

bool Replay::run(const Case& item) {
    Candidates page;
    // Separate workload for users who normally confirm with learning enabled.
    // Do not train the wrong word on a menu miss or invent a successful choice.
    const auto mode = learnVisible ? 0 : iteration % 13;
    for (size_t i = 0; i < item.digits.size(); ++i) {
        ULONGLONG cpuStart{}, cpuEnd{};
        if (!i && learnVisible) CHECK(threadTime(cpuStart));
        const auto before = Clock::now();
        CHECK(engine.Key(item.digits[i]));
        const auto keyed = Clock::now();
        engine.LoadCandidates(page);
        const auto listed = Clock::now();
        if (!page.items.empty() || !page.initialLetters.empty()) engine.LoadReadings(false);
        const auto done = Clock::now();
        if (!i && learnVisible && us(before, done) >= 100000) {
            CHECK(threadTime(cpuEnd) && cpuEnd >= cpuStart);
            fprintf(stderr, "soak_slow_first\t%zu\t%lld\t%llu\n", iteration,
                    us(before, done), (cpuEnd - cpuStart) / 10);
        }
        CHECK(page.codeCount == i + 1 && !page.page && !page.highlighted);
        printf("digit\t%zu\t%zu\t%zu\t%lld\t%lld\t%lld\n", iteration, row, i + 1,
               us(before, keyed), us(keyed, listed), us(listed, done));
    }
    if (mode == 1) {
        const auto before = Clock::now();
        engine.EraseLastCode();
        engine.LoadCandidates(page);
        CHECK(page.codeCount + 1 == item.digits.size());
        CHECK(engine.Key(item.digits.back()));
        engine.LoadCandidates(page);
        CHECK(page.codeCount == item.digits.size());
        printf("edit\t%zu\t%zu\t%lld\n", iteration, row, us(before, Clock::now()));
    }
    const auto it = std::find(page.items.begin(), page.items.end(), item.target);
    if (it == page.items.end() || mode == 2) {
        const auto before = Clock::now();
        engine.Clear();
        printf("cancel\t%zu\t%zu\t%lld\n", iteration, row, us(before, Clock::now()));
    } else {
        const auto selected = static_cast<size_t>(it - page.items.begin());
        if (selected) {
            engine.Highlight(selected);
            engine.LoadCandidates(page); // A different reading may change the displayed preedit.
            CHECK(page.highlighted == selected && selected < page.items.size() && page.items[selected] == item.target);
        }
        if (mode == 3) {
            int calls = 0;
            const auto before = Clock::now();
            CHECK(!engine.Confirm(selected, true, [&](const std::wstring& output) {
                calls += output == item.target ? 1 : 2;
                return false;
            }));
            Candidates restored;
            engine.LoadCandidates(restored);
            CHECK(calls == 1 && restored.codeCount == page.codeCount && restored.highlighted == selected &&
                  !restored.page && selected < restored.items.size() && restored.items[selected] == item.target);
            if (restored.items != page.items || restored.preedit != page.preedit)
                printf("changed\t%zu\t%zu\t%d\t%d\n", iteration, row, restored.items != page.items,
                       restored.preedit != page.preedit);
            printf("reject\t%zu\t%zu\t%lld\n", iteration, row, us(before, Clock::now()));
        }
        const bool learn = mode % 2 == 0;
        int calls = 0;
        const auto before = Clock::now();
        const bool accepted = engine.Confirm(selected, learn, [&](const std::wstring& output) {
            ++calls;
            if (mode == 4) engine.Clear(); // Simulate a synchronous focus change.
            return output == item.target;
        });
        CHECK(calls == 1 && accepted);
        printf("%s\t%zu\t%zu\t%lld\n", mode == 4 ? "reenter" : learn ? "learn" : "private",
               iteration, row, us(before, Clock::now()));
    }
    engine.LoadCandidates(page);
    CHECK(!page.codeCount && page.preedit.empty() && page.items.empty() && !engine.HasReadingPreview());
    return true;
}

// Use a separate, disposable profile. The owner exits with an unfinished
// composition (no C++ unwinding). A second process must then regain the lease.
bool recovery(const wchar_t* root, const std::wstring& work, const wchar_t* action) {
    const auto profile = work + L"\\restart-profile";
    const bool owner = !wcscmp(action, L"hold");
    if (owner) CHECK(CreateDirectoryW(profile.c_str(), nullptr));
    else CHECK(GetFileAttributesW((profile + L"\\composition.lock").c_str()) != INVALID_FILE_ATTRIBUTES);
    RimeEngine engine;
    CHECK(engine.StartPrepared(root, profile, true));
    if (!wcscmp(action, L"blocked")) {
        CHECK(!engine.Key('6'));
        Candidates empty;
        engine.LoadCandidates(empty);
        CHECK(!empty.codeCount && empty.items.empty());
        return true;
    }
    const auto practice = owner ? 12 : 0;
    for (int i = 0; i <= practice; ++i) {
        CHECK(engine.Key('6') && engine.Key('4'));
        Candidates page;
        engine.LoadCandidates(page);
        const auto it = std::find(page.items.begin(), page.items.end(), L"拟");
        CHECK(it != page.items.end());
        if (owner && !i) CHECK(it != page.items.begin());
        if (i == practice) CHECK(it == page.items.begin());
        int writes = 0;
        CHECK(engine.Confirm(it - page.items.begin(), i < practice, [&](const std::wstring& text) {
            return ++writes == 1 && text == L"拟";
        }));
        CHECK(writes == 1);
    }
    if (owner) {
        CHECK(engine.Key('9') && engine.Key('8'));
        puts("held");
        fflush(stdout);
        CHECK(getchar() == 'x');
        std::_Exit(42);
    }
    return true;
}

bool exercise(const wchar_t* root, const std::wstring& profile, int seconds, bool learnVisible) {
    CHECK(CreateDirectoryW(profile.c_str(), nullptr));
    std::vector<Case> cases;
    wchar_t line[256]{};
    FILE* input = nullptr;
    CHECK(!_wfopen_s(&input, L"queries.tsv", L"r, ccs=UTF-8") && input);
    while (fgetws(line, ARRAYSIZE(line), input)) {
        const std::wstring fields(line, wcscspn(line, L"\r\n"));
        const auto split = fields.find(L'\t');
        CHECK(split && split != std::wstring::npos && fields.find_first_not_of(L"23456789") == split);
        cases.push_back({fields.substr(0, split), fields.substr(split + 1)});
    }
    CHECK(!ferror(input) && cases.size() == 224);
    fclose(input);
    Replay replay;
    replay.learnVisible = learnVisible;
    CHECK(replay.engine.StartPrepared(root, profile, true));
    replay.start = Clock::now();
    CHECK(replay.sample());
    const auto deadline = replay.start + std::chrono::seconds(seconds);
    do {
        replay.row = (replay.iteration * 89) % cases.size();
        if (!replay.run(cases[replay.row])) {
            fprintf(stderr, "iteration=%zu row=%zu\n", replay.iteration, replay.row);
            return false;
        }
        ++replay.iteration;
        if (replay.iteration % 64 == 0) CHECK(replay.sample());
    } while (Clock::now() < deadline);
    CHECK(replay.sample());
    return !ferror(stdout);
}
}

int wmain(int argc, wchar_t** argv) {
    const bool learnVisible = argc == 4 && !wcscmp(argv[3], L"--learn-visible");
    if (argc != 3 && !learnVisible) return 2;
    wchar_t cwd[MAX_PATH]{};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    if (!wcscmp(argv[2], L"hold") || !wcscmp(argv[2], L"blocked") || !wcscmp(argv[2], L"restart"))
        return recovery(argv[1], cwd, argv[2]) ? 0 : 1;
    const int seconds = _wtoi(argv[2]);
    if (seconds < 1 || seconds > 86400) return 2;
    return exercise(argv[1], std::wstring(cwd) + L"\\profile", seconds, learnVisible) ? 0 : 1;
}

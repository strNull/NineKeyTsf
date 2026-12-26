// Run in a fresh scratch directory. Does not use an installed keyboard or profile.
#include "input_stats.h"
#include <array>
#include <cstdio>
#include <algorithm>
#include <numeric>
#include <vector>

namespace {
constexpr wchar_t file[] = L"efficiency-v1.bin";
using Summary = std::array<ULONGLONG, 16>;
constexpr ULONGLONG magic = 0x31464B4E;
constexpr DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
bool store(const Summary& data, DWORD size = sizeof(Summary)) {
    HANDLE h = CreateFileW(file, GENERIC_WRITE, share, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD bytes{};
    const bool ok = WriteFile(h, data.data(), size, &bytes, nullptr) && bytes == size;
    CloseHandle(h);
    return ok;
}
Summary load() {
    Summary data{};
    HANDLE h = CreateFileW(file, GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    DWORD bytes{};
    const bool ok = GetFileSize(h, nullptr) == sizeof(data) &&
        ReadFile(h, data.data(), sizeof(data), &bytes, nullptr) && bytes == sizeof(data);
    CloseHandle(h);
    return ok ? data : Summary{};
}
#define CHECK(test) do { if (!(test)) { printf("FAIL line %d\n", __LINE__); return 1; } } while (false)
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || !CreateDirectoryW(argv[1], nullptr) || !SetCurrentDirectoryW(argv[1])) return 2;
    InputStats a, b;
    a.Attach(L".");
    a.Begin();
    CHECK(!a.StartKey());
    a.Commit(true, true);
    CHECK(GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES);
    const Summary zero{ magic, 1 };
    CHECK(store(zero));
    a.Attach(L".");
    b.Attach(L".");
    a.Begin();
    const auto started = a.StartKey();
    CHECK(started);
    a.EndKey(started);
    b.Begin();
    a.Commit(true, true);
    a.Commit(true, true); // no double counting
    b.Navigate();
    b.Commit(false, true);
    a.Begin(); a.Page(); a.Commit(true, false);
    b.Begin(); b.Reading(); b.Commit(true, true);
    a.Begin(); a.Edit(); a.Commit(true, true);
    a.Begin(); a.Assisted(); a.Commit(true, true);
    a.Begin(); a.Cancel();
    a.Begin(); a.Discard(); a.Cancel();
    const auto data = load();
    const Summary expected{magic, 1, 6, 1, 2, 1, 1, 1, 1, 1};
    CHECK(std::equal(expected.begin(), expected.begin() + 10, data.begin()));
    CHECK(std::accumulate(data.begin() + 10, data.end(), 0ULL) == 1);
    a.Begin();
    const Summary reset{magic, 2};
    CHECK(store(reset));
    a.Commit(true, true);
    CHECK(load() == reset);
    a.Begin();
    HANDLE held = CreateFileW(file, GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(LockFile(held, 0, 0, 128, 0));
    a.Commit(true, true);
    CHECK(UnlockFile(held, 0, 0, 128, 0));
    CloseHandle(held);
    CHECK(load() == reset);
    b.ReleaseFile();
    // The control tool replaces the entire file during a reset.
    a.Begin();
    CHECK(CopyFileW(file, L"clean.bin", TRUE));
    CHECK(ReplaceFileW(file, L"clean.bin", nullptr, 0, nullptr, nullptr));
    a.Commit(true, true);
    CHECK(load() == reset);
    a.Begin(); a.Commit(true, true);
    CHECK(load()[2] == 1);
    a.Begin();
    CHECK(DeleteFileW(file));
    a.Cancel();
    CHECK(GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES);
    const Summary invalid{magic + 1, 1};
    CHECK(store(invalid));
    a.Attach(L".");
    a.Begin(); a.Commit(true, true);
    CHECK(load() == invalid);
    CHECK(store(zero, 16));
    a.Begin();
    CHECK(!a.StartKey());
    CHECK(store(zero));
    CHECK(CreateHardLinkW(L"duplicate.bin", file, nullptr));
    a.Begin(); a.Commit(true, true);
    CHECK(load() == zero);
    CHECK(DeleteFileW(L"duplicate.bin"));

    // Includes the first open, counter reads/updates and synchronous writes.
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    for (int enabled = 0; enabled <= 1; ++enabled) {
        a.Attach(enabled ? L"." : nullptr);
        std::vector<double> times;
        for (int n = 0; n < 500; ++n) {
            LARGE_INTEGER begin{}, end{};
            QueryPerformanceCounter(&begin);
            a.Begin();
            for (int k = 0; k < 12; ++k) a.EndKey(a.StartKey());
            a.Commit(true, true);
            QueryPerformanceCounter(&end);
            times.push_back((end.QuadPart - begin.QuadPart) * 1e6 / hz.QuadPart);
        }
        std::sort(times.begin(), times.end());
        printf("enabled=%d n=500 us median=%.2f p95=%.2f max=%.2f\n", enabled,
               times[249], times[474], times.back());
        const auto result = load();
        CHECK(result[2] == (enabled ? 500ULL : 0ULL));
        CHECK(std::accumulate(result.begin()+10, result.end(), 0ULL) == 12 * result[2]);
    }
    puts("PASS");
    return 0;
}

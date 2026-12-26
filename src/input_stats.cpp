#include "input_stats.h"
#include <cwchar>

void InputStats::ReleaseFile() noexcept {
    Discard();
    if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
    file_ = INVALID_HANDLE_VALUE;
}

void InputStats::Attach(const wchar_t* directory) noexcept {
    ReleaseFile();
    path_[0] = 0;
    constexpr wchar_t suffix[] = L"\\efficiency-v1.bin";
    if (!directory || !*directory) return;
    wchar_t base[MAX_PATH]{};
    const DWORD length = GetFullPathNameW(directory, ARRAYSIZE(base), base, nullptr);
    if (length < 3 || length > ARRAYSIZE(base) - ARRAYSIZE(suffix) ||
        base[1] != L':' || base[2] != L'\\') return;
    const wchar_t drive[] = { base[0], L':', L'\\', 0 };
    if (GetDriveTypeW(drive) != DRIVE_FIXED ||
        (GetFileAttributesW(base) & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    wcscpy_s(path_, base);
    auto parent = wcsrchr(base, L'\\');
    if (parent && parent > base + 2) {
        *parent = 0;
        if (GetFileAttributesW(base) & FILE_ATTRIBUTE_REPARSE_POINT) {
            path_[0] = 0;
            return;
        }
    }
    wcscat_s(path_, suffix);
    // Absent by default. No per-key filesystem or timing work when off.
    if (GetFileAttributesW(path_) == INVALID_FILE_ATTRIBUTES) {
        path_[0] = 0;
        return;
    }
    LARGE_INTEGER hz{};
    if (QueryPerformanceFrequency(&hz)) frequency_ = hz.QuadPart;
}

bool InputStats::Access(Counts& counts, bool publish) noexcept {
    // Short, non-waiting exclusive update across processes. Contention,
    // incompatible files and read-only hosts may lose a sample, never a key.
    // Opening and closing a writable file on every commit can block the
    // foreground thread. Keep the handle for this focus only, never the lock.
    if (file_ == INVALID_HANDLE_VALUE) {
        file_ = CreateFileW(path_, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) path_[0] = 0;
            return false;
        }
    }
    const auto file = file_;
    OVERLAPPED lock{};
    if (!LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                    0, sizeof(counts), 0, &lock)) return false;
    FILE_STANDARD_INFO info{};
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    DWORD bytes = 0;
    bool valid = GetFileType(file) == FILE_TYPE_DISK &&
        GetFileInformationByHandleEx(file, FileAttributeTagInfo, &attributes, sizeof(attributes)) &&
        !(attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        GetFileInformationByHandleEx(file, FileStandardInfo, &info, sizeof(info)) &&
        !info.Directory && !info.DeletePending && info.NumberOfLinks == 1 &&
        info.EndOfFile.QuadPart == sizeof(counts) &&
        SetFilePointer(file, 0, nullptr, FILE_BEGIN) == 0 &&
        ReadFile(file, &counts, sizeof(counts), &bytes, nullptr) && bytes == sizeof(counts) &&
        counts.magic == 0x31464B4E && counts.generation != 0;
    if (valid && publish) {
        // Reset/disable may have happened while the user was typing.
        valid = counts.generation == pending_.generation;
        if (valid) {
            counts.confirmed += pending_.confirmed;
            counts.direct += pending_.direct;
            counts.firstScreen += pending_.firstScreen;
            counts.moves += pending_.moves;
            counts.pages += pending_.pages;
            counts.readings += pending_.readings;
            counts.cancelled += pending_.cancelled;
            counts.edited += pending_.edited;
            for (size_t i = 0; i < ARRAYSIZE(counts.latency); ++i)
                counts.latency[i] += pending_.latency[i];
            valid = SetFilePointer(file, 0, nullptr, FILE_BEGIN) == 0 &&
                WriteFile(file, &counts, sizeof(counts), &bytes, nullptr) && bytes == sizeof(counts);
        }
    }
    if (!UnlockFileEx(file, 0, sizeof(counts), 0, &lock) || !valid) ReleaseFile();
    return valid;
}

void InputStats::Begin() noexcept {
    Discard();
    Counts current{};
    if (*path_ && Access(current, false)) pending_.generation = current.generation;
}

void InputStats::Commit(bool first, bool firstPage) noexcept {
    if (!Active()) return;
    pending_.confirmed = 1;
    pending_.firstScreen = firstPage && !assisted_ && !pending_.pages && !pending_.readings && !pending_.edited;
    pending_.direct = first && pending_.firstScreen && !pending_.moves;
    Counts counts{};
    Access(counts, true);
    Discard();
}

void InputStats::Cancel() noexcept {
    if (!Active()) return;
    pending_.cancelled = 1;
    pending_.edited = 0;
    Counts counts{};
    Access(counts, true);
    Discard();
}

LONGLONG InputStats::StartKey() const noexcept {
    LARGE_INTEGER now{};
    return Active() && frequency_ && QueryPerformanceCounter(&now) ? now.QuadPart : 0;
}

void InputStats::EndKey(LONGLONG start) noexcept {
    LARGE_INTEGER now{};
    if (!start || !Active() || !QueryPerformanceCounter(&now) || now.QuadPart < start) return;
    const double ms = 1000.0 * (now.QuadPart - start) / frequency_;
    const size_t bucket = ms <= 2 ? 0 : ms <= 5 ? 1 : ms <= 10 ? 2 : ms <= 20 ? 3 : ms <= 50 ? 4 : 5;
    ++pending_.latency[bucket];
}

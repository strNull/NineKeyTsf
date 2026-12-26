#pragma once

#include <windows.h>

// One TIP, one pending composition. No text, key codes, application names
// or wall-clock times cross this interface. Only the control tool opts in.
class InputStats {
public:
    InputStats() = default;
    InputStats(const InputStats&) = delete;
    InputStats& operator=(const InputStats&) = delete;
    ~InputStats() { ReleaseFile(); }
    void ReleaseFile() noexcept;
    void Attach(const wchar_t* directory) noexcept;
    void Begin() noexcept;
    void Discard() noexcept { pending_ = {}; assisted_ = false; ++serial_; }
    ULONGLONG Serial() const noexcept { return serial_; }
    void Assisted() noexcept { if (Active()) assisted_ = true; }
    void Navigate() noexcept { if (Active()) ++pending_.moves; }
    void Page() noexcept { if (Active()) ++pending_.pages; }
    void Reading() noexcept { if (Active()) ++pending_.readings; }
    void Edit() noexcept { if (Active()) pending_.edited = 1; }
    void Cancel() noexcept;
    void Commit(bool first, bool firstPage) noexcept;
    LONGLONG StartKey() const noexcept;
    void EndKey(LONGLONG start) noexcept;

private:
    // Serialized as 16 little-endian UInt64 fields by installer/InputStats.ps1.
    struct Counts {
        ULONGLONG magic, generation;
        ULONGLONG confirmed, direct, firstScreen, moves, pages, readings, cancelled, edited;
        ULONGLONG latency[6];
    } pending_{};
    static_assert(sizeof(Counts) == 128, "Unexpected statistics format");
    bool Active() const noexcept { return pending_.generation != 0; }
    bool Access(Counts& counts, bool publish) noexcept;
    wchar_t path_[MAX_PATH]{};
    HANDLE file_ = INVALID_HANDLE_VALUE;
    LONGLONG frequency_ = 0;
    bool assisted_ = false;
    ULONGLONG serial_ = 0;
};
